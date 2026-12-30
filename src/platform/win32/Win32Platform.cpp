#include "ideX/platform/win32/Win32Platform.h"
#include "ideX/platform/win32/Win32Accessibility.h"

#ifndef UNICODE
#define UNICODE  // IDC_* / IDI_* as wide resource ids
#endif
#include <windows.h>
#include <dwmapi.h>
#include <imm.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace ideX::win32 {

namespace {

constexpr UINT_PTR kModalTimerId = 0x1DE5;
Cursor g_cursor = Cursor::Arrow;  // last cursor requested through PlatformServices

int XFromLParam(LPARAM lp) { return (int)(short)LOWORD(lp); }
int YFromLParam(LPARAM lp) { return (int)(short)HIWORD(lp); }

LPCWSTR CursorId(Cursor c) {
    switch (c) {
    case Cursor::IBeam: return IDC_IBEAM;
    case Cursor::Hand: return IDC_HAND;
    case Cursor::ResizeEW: return IDC_SIZEWE;
    case Cursor::ResizeNS: return IDC_SIZENS;
    case Cursor::ResizeNWSE: return IDC_SIZENWSE;
    case Cursor::ResizeNESW: return IDC_SIZENESW;
    case Cursor::ResizeAll: return IDC_SIZEALL;
    case Cursor::NotAllowed: return IDC_NO;
    case Cursor::Wait: return IDC_WAIT;
    default: return IDC_ARROW;
    }
}

// Per-window state HandleMessage needs between messages.
struct InputState {
    bool tracking = false;  // TrackMouseEvent(TME_LEAVE) armed
    u32 buttonsDown = 0;
    wchar_t highSurrogate = 0;
    MouseButton lastButton = MouseButton::Count;
    DWORD lastClickTime = 0;
    POINT lastClickPos{};
    int clickCount = 0;
};

std::unordered_map<HWND, InputState>& InputStates() {
    static std::unordered_map<HWND, InputState> states;
    return states;
}

Vec2 ClientSizeDip(HWND hwnd, float scale) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    return Vec2((float)(rc.right - rc.left), (float)(rc.bottom - rc.top)) / scale;
}

// Moves the IME composition and candidate windows to the caret of the focused text field.
void PlaceImeWindows(IInputSink& sink, HWND hwnd, float scale) {
    Rect caret;
    if (!sink.TextInputCaret(caret)) return;
    HIMC imc = ImmGetContext(hwnd);
    if (!imc) return;
    const LONG x = std::lround(caret.x * scale), top = std::lround(caret.y * scale);
    const LONG bottom = std::lround(caret.Bottom() * scale), right = std::lround(caret.Right() * scale);
    COMPOSITIONFORM cf{};
    cf.dwStyle = CFS_POINT;
    cf.ptCurrentPos = POINT{x, top};
    ImmSetCompositionWindow(imc, &cf);
    CANDIDATEFORM cand{};
    cand.dwIndex = 0;
    cand.dwStyle = CFS_EXCLUDE;  // below the caret line, never covering it
    cand.ptCurrentPos = POINT{x, bottom};
    cand.rcArea = RECT{x, top, right, bottom};
    ImmSetCandidateWindow(imc, &cand);
    ImmReleaseContext(hwnd, imc);
}

// GCS_COMPSTR / GCS_RESULTSTR as UTF-8.
std::string ImeString(HIMC imc, DWORD which) {
    const LONG bytes = ImmGetCompositionStringW(imc, which, nullptr, 0);
    if (bytes <= 0) return {};
    std::wstring w((size_t)bytes / sizeof(wchar_t), L'\0');
    ImmGetCompositionStringW(imc, which, w.data(), (DWORD)bytes);
    return WideToUtf8(w);
}

} // namespace

// ===========================================================================
// Free helpers
// ===========================================================================
void EnableDpiAwareness() {
    static bool done = false;
    if (done) return;
    done = true;
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE);
}

float DpiScale(HWND__* hwnd) {
    UINT dpi = hwnd ? GetDpiForWindow(hwnd) : GetDpiForSystem();
    return dpi ? (float)dpi / 96.0f : 1.0f;
}

double TimeSeconds() {
    static const double invFreq = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return 1.0 / (double)f.QuadPart;
    }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * invFreq;
}

std::wstring Utf8ToWide(std::string_view text) {
    if (text.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
    std::wstring out((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), out.data(), n);
    return out;
}

std::string WideToUtf8(std::wstring_view text) {
    if (text.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string out((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), out.data(), n, nullptr, nullptr);
    return out;
}

Key TranslateKey(WParam vk, LParam lp) {
    const bool extended = (lp & (1 << 24)) != 0;
    if (vk >= 'A' && vk <= 'Z') return Key((u16)Key::A + (u16)(vk - 'A'));
    if (vk >= '0' && vk <= '9') return Key((u16)Key::Num0 + (u16)(vk - '0'));
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return Key((u16)Key::Num0 + (u16)(vk - VK_NUMPAD0));
    if (vk >= VK_F1 && vk <= VK_F12) return Key((u16)Key::F1 + (u16)(vk - VK_F1));
    switch (vk) {
    case VK_TAB: return Key::Tab;
    case VK_LEFT: return Key::Left;
    case VK_RIGHT: return Key::Right;
    case VK_UP: return Key::Up;
    case VK_DOWN: return Key::Down;
    case VK_PRIOR: return Key::PageUp;
    case VK_NEXT: return Key::PageDown;
    case VK_HOME: return Key::Home;
    case VK_END: return Key::End;
    case VK_INSERT: return Key::Insert;
    case VK_DELETE: return Key::Delete;
    case VK_BACK: return Key::Backspace;
    case VK_SPACE: return Key::Space;
    case VK_RETURN: return Key::Enter;
    case VK_ESCAPE: return Key::Escape;
    case VK_SHIFT: {
        UINT scancode = (UINT)((lp >> 16) & 0xFF);
        return MapVirtualKeyW(scancode, MAPVK_VSC_TO_VK_EX) == VK_RSHIFT ? Key::RightShift : Key::LeftShift;
    }
    case VK_LSHIFT: return Key::LeftShift;
    case VK_RSHIFT: return Key::RightShift;
    case VK_CONTROL: return extended ? Key::RightCtrl : Key::LeftCtrl;
    case VK_LCONTROL: return Key::LeftCtrl;
    case VK_RCONTROL: return Key::RightCtrl;
    case VK_MENU: return extended ? Key::RightAlt : Key::LeftAlt;
    case VK_LMENU: return Key::LeftAlt;
    case VK_RMENU: return Key::RightAlt;
    case VK_LWIN: return Key::LeftSuper;
    case VK_RWIN: return Key::RightSuper;
    default: return Key::None;
    }
}

KeyMods CurrentMods() {
    KeyMods m;
    m.ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    m.shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    m.alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    m.super = ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) != 0;
    return m;
}

void ResetInputState(HWND__* hwnd) { InputStates().erase(hwnd); }

// ===========================================================================
// Message translation
// ===========================================================================
bool HandleMessage(IInputSink& sink, HWND__* hwnd, unsigned msg, WParam wp, LParam lp) {
    if (msg == WM_NCDESTROY) {
        ResetInputState(hwnd);
        return false;
    }
    const float scale = DpiScale(hwnd);
    auto clientPos = [&](LPARAM l) { return Vec2((float)XFromLParam(l), (float)YFromLParam(l)) / scale; };

    auto button = [&](MouseButton b, bool down) {
        InputState& st = InputStates()[hwnd];
        const u32 bit = 1u << (u32)b;
        int count = 1;
        if (down) {
            const DWORD t = (DWORD)GetMessageTime();
            const POINT p{XFromLParam(lp), YFromLParam(lp)};
            const bool repeat = b == st.lastButton && (t - st.lastClickTime) <= GetDoubleClickTime() &&
                                std::abs(p.x - st.lastClickPos.x) <= GetSystemMetrics(SM_CXDOUBLECLK) / 2 &&
                                std::abs(p.y - st.lastClickPos.y) <= GetSystemMetrics(SM_CYDOUBLECLK) / 2;
            count = repeat ? st.clickCount + 1 : 1;
            st.clickCount = count;
            st.lastButton = b;
            st.lastClickTime = t;
            st.lastClickPos = p;
            if (st.buttonsDown == 0 && GetCapture() == nullptr) SetCapture(hwnd);
            st.buttonsDown |= bit;
        } else {
            count = b == st.lastButton ? std::max(st.clickCount, 1) : 1;
            st.buttonsDown &= ~bit;
            if (st.buttonsDown == 0 && GetCapture() == hwnd) ReleaseCapture();
        }
        sink.OnMouseButton(b, down, clientPos(lp), CurrentMods(), count);
        return true;
    };

    switch (msg) {
    case WM_MOUSEMOVE: {
        InputState& st = InputStates()[hwnd];
        if (!st.tracking) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            st.tracking = TrackMouseEvent(&tme) != FALSE;
        }
        sink.OnMouseMove(clientPos(lp));
        return true;
    }
    case WM_MOUSELEAVE:
        InputStates()[hwnd].tracking = false;
        sink.OnMouseLeave();
        return true;

    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: return button(MouseButton::Left, true);
    case WM_LBUTTONUP: return button(MouseButton::Left, false);
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: return button(MouseButton::Right, true);
    case WM_RBUTTONUP: return button(MouseButton::Right, false);
    case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: return button(MouseButton::Middle, true);
    case WM_MBUTTONUP: return button(MouseButton::Middle, false);
    case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK:
        return button(GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? MouseButton::X1 : MouseButton::X2, true);
    case WM_XBUTTONUP:
        return button(GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? MouseButton::X1 : MouseButton::X2, false);

    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        POINT p{XFromLParam(lp), YFromLParam(lp)};  // screen coordinates
        ScreenToClient(hwnd, &p);
        const float lines = (float)GET_WHEEL_DELTA_WPARAM(wp) / (float)WHEEL_DELTA;
        // Vertical: + = away from the user (up). Horizontal: + = right (tilt / touchpad).
        Vec2 delta = msg == WM_MOUSEWHEEL ? Vec2(0.0f, lines) : Vec2(lines, 0.0f);
        sink.OnMouseWheel(delta, Vec2((float)p.x, (float)p.y) / scale);
        return true;
    }

    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP: {
        const bool down = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
        const Key key = TranslateKey(wp, lp);
        if (key != Key::None) {
            const bool repeat = down && (lp & (1 << 30)) != 0;
            sink.OnKey(key, down, repeat, CurrentMods());
        }
        return key != Key::None && (msg == WM_KEYDOWN || msg == WM_KEYUP);
    }

    case WM_CHAR: {
        InputState& st = InputStates()[hwnd];
        const wchar_t c = (wchar_t)wp;
        if (c >= 0xD800 && c < 0xDC00) {
            st.highSurrogate = c;
            return true;
        }
        u32 cp = c;
        if (c >= 0xDC00 && c < 0xE000) {
            cp = st.highSurrogate ? 0x10000u + (((u32)st.highSurrogate - 0xD800u) << 10) + ((u32)c - 0xDC00u) : 0xFFFDu;
            st.highSurrogate = 0;
        }
        if (cp >= 32 && cp != 127) sink.OnTextInput(cp);  // control characters arrive through OnKey
        return true;
    }
    case WM_UNICHAR:
        if (wp != UNICODE_NOCHAR && wp >= 32) sink.OnTextInput((u32)wp);
        return true;

    case WM_KILLFOCUS:
    case WM_CANCELMODE: {
        InputState& st = InputStates()[hwnd];
        st.buttonsDown = 0;
        st.highSurrogate = 0;
        if (GetCapture() == hwnd) ReleaseCapture();
        sink.OnFocusLost();
        return false;
    }

    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) sink.SetViewport(ClientSizeDip(hwnd, scale), scale);
        return false;
    case WM_DPICHANGED: {
        const float newScale = (float)HIWORD(wp) / 96.0f;
        sink.SetViewport(ClientSizeDip(hwnd, newScale), newScale);
        return false;
    }

    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            ::SetCursor(LoadCursorW(nullptr, CursorId(g_cursor)));
            return true;
        }
        return false;

    case WM_IME_STARTCOMPOSITION:
    case WM_IME_COMPOSITION:
        // The system draws the composition (HandleImeMessage draws it inline instead): keep it at the caret.
        PlaceImeWindows(sink, hwnd, scale);
        return false;

    default:
        return false;
    }
}

bool HandleImeMessage(IInputSink& sink, HWND__* hwnd, unsigned msg, WParam wp, LParam lp, LResult& result) {
    result = 0;
    switch (msg) {
    case WM_IME_SETCONTEXT:
        // We draw the composition string ourselves: hide the system composition window.
        result = DefWindowProcW(hwnd, msg, wp, lp & ~(LParam)ISC_SHOWUICOMPOSITIONWINDOW);
        return true;
    case WM_IME_STARTCOMPOSITION: {
        CompositionEvent e;
        e.type = CompositionEvent::Type::Start;
        sink.OnComposition(e);
        PlaceImeWindows(sink, hwnd, DpiScale(hwnd));
        return true;
    }
    case WM_IME_COMPOSITION: {
        HIMC imc = ImmGetContext(hwnd);
        if (!imc) return false;
        if (lp & GCS_RESULTSTR) {
            // Committed text: clear the shown composition, then deliver it as ordinary text input.
            CompositionEvent clear;
            sink.OnComposition(clear);
            const std::string text = ImeString(imc, GCS_RESULTSTR);
            for (size_t i = 0; i < text.size();) {
                const u32 cp = utf8::Decode(text, i);
                if (cp >= 32 && cp != 127) sink.OnTextInput(cp);
            }
        }
        if (lp & GCS_COMPSTR) {
            CompositionEvent e;
            e.type = CompositionEvent::Type::Update;
            const LONG bytes = ImmGetCompositionStringW(imc, GCS_COMPSTR, nullptr, 0);
            std::wstring w(bytes > 0 ? (size_t)bytes / sizeof(wchar_t) : 0, wchar_t(0));
            if (!w.empty()) ImmGetCompositionStringW(imc, GCS_COMPSTR, w.data(), (DWORD)bytes);
            e.text = WideToUtf8(w);
            const LONG cursor = (lp & GCS_CURSORPOS) ? ImmGetCompositionStringW(imc, GCS_CURSORPOS, nullptr, 0) : (LONG)w.size();
            const size_t units = std::min(w.size(), (size_t)std::max<LONG>(0, cursor));
            e.caret = WideToUtf8(std::wstring_view(w).substr(0, units)).size();
            sink.OnComposition(e);
        }
        ImmReleaseContext(hwnd, imc);
        PlaceImeWindows(sink, hwnd, DpiScale(hwnd));
        return true;
    }
    case WM_IME_ENDCOMPOSITION: {
        CompositionEvent e;
        e.type = CompositionEvent::Type::End;
        sink.OnComposition(e);
        return true;
    }
    default:
        return false;
    }
}

// ===========================================================================
// PlatformServices
// ===========================================================================
void PlatformServices::SetCursor(Cursor cursor) {
    g_cursor = cursor;
    // Apply right away when the pointer is over our client area (WM_SETCURSOR keeps it there).
    POINT p;
    if (!hwnd_ || !GetCursorPos(&p) || WindowFromPoint(p) != hwnd_) return;
    ScreenToClient(hwnd_, &p);
    RECT rc;
    GetClientRect(hwnd_, &rc);
    if (PtInRect(&rc, p)) ::SetCursor(LoadCursorW(nullptr, CursorId(cursor)));
}

std::string PlatformServices::GetClipboardText() {
    std::string out;
    if (!OpenClipboard(hwnd_)) return out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (auto* text = (const wchar_t*)GlobalLock(h)) {
            out = WideToUtf8(text);
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}

void PlatformServices::SetClipboardText(std::string_view text) {
    const std::wstring wide = Utf8ToWide(text);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (wide.size() + 1) * sizeof(wchar_t));
    if (!mem) return;
    if (auto* dst = (wchar_t*)GlobalLock(mem)) {
        std::memcpy(dst, wide.c_str(), (wide.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(mem);
    }
    if (!OpenClipboard(hwnd_)) {
        GlobalFree(mem);
        return;
    }
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, mem)) GlobalFree(mem);  // on success the system owns it
    CloseClipboard();
}

// ===========================================================================
// Window
// ===========================================================================
struct Window::Impl {
    Window* owner = nullptr;
    HWND hwnd = nullptr;
    WindowDesc desc;
    IInputSink* sink = nullptr;
    float scale = 1.0f;
    int width = 0, height = 0;
    bool open = false;
    bool minimized = false;
    bool inModalLoop = false;

    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);

    void UpdateClientSize() {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        width = rc.right - rc.left;
        height = rc.bottom - rc.top;
    }
    DWORD Style() const { return desc.resizable ? WS_OVERLAPPEDWINDOW : (WS_OVERLAPPEDWINDOW & ~(WS_THICKFRAME | WS_MAXIMIZEBOX)); }
    // Outer window size for a client size in device px at the current DPI.
    SIZE OuterSize(int cw, int ch) const {
        RECT r{0, 0, cw, ch};
        AdjustWindowRectExForDpi(&r, Style(), FALSE, 0, (UINT)std::lround(scale * 96.0f));
        return SIZE{r.right - r.left, r.bottom - r.top};
    }
    void Paint() {
        if (owner->onPaint && !minimized) owner->onPaint();
    }
};

LRESULT CALLBACK Window::Impl::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        self = static_cast<Impl*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        self->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self) return self->Handle(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT Window::Impl::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    if (owner->onMessage) {
        LResult result = 0;
        if (owner->onMessage(msg, wp, lp, result)) return result;
    }

    if (sink && msg == WM_GETOBJECT) {
        if (ui::Context* ctx = sink->UiContext()) {
            LResult r = 0;
            if (HandleAccessibilityMessage(*ctx, hwnd, msg, wp, lp, r)) return r;
        }
    }
    if (sink) {
        LResult imeResult = 0;
        if (HandleImeMessage(*sink, hwnd, msg, wp, lp, imeResult)) return imeResult;
    }
    bool consumed = false;
    if (sink) consumed = HandleMessage(*sink, hwnd, msg, wp, lp);

    switch (msg) {
    case WM_CLOSE:
        if (owner->onClose && !owner->onClose()) return 0;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        open = false;
        RevokeDropTarget(hwnd);
        if (desc.quitOnClose) PostQuitMessage(0);
        return 0;
    case WM_NCDESTROY:
        ShutdownAccessibility(hwnd);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        hwnd = nullptr;
        return DefWindowProcW(nullptr, msg, wp, lp);

    case WM_DPICHANGED: {
        scale = (float)HIWORD(wp) / 96.0f;
        const RECT* r = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        UpdateClientSize();
        if (owner->onResize) owner->onResize(width, height, scale);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(lp);
        SIZE s = OuterSize((int)std::lround(desc.minSize.x * scale), (int)std::lround(desc.minSize.y * scale));
        info->ptMinTrackSize = POINT{s.cx, s.cy};
        return 0;
    }
    case WM_SIZE:
        minimized = wp == SIZE_MINIMIZED;
        if (!minimized) {
            UpdateClientSize();
            if (owner->onResize) owner->onResize(width, height, scale);
            if (inModalLoop) Paint();  // live resize: draw the new size immediately
        }
        return 0;
    case WM_ENTERSIZEMOVE:
    case WM_ENTERMENULOOP:
        inModalLoop = true;
        SetTimer(hwnd, kModalTimerId, USER_TIMER_MINIMUM < 16 ? 16 : USER_TIMER_MINIMUM, nullptr);
        return 0;
    case WM_EXITSIZEMOVE:
    case WM_EXITMENULOOP:
        inModalLoop = false;
        KillTimer(hwnd, kModalTimerId);
        return 0;
    case WM_TIMER:
        if (wp == kModalTimerId) {
            Paint();  // keep animations running while Windows owns the message loop
            return 0;
        }
        break;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        Paint();
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;  // the swap chain covers the client area; erasing would flicker
    case WM_SETCURSOR:
        if (consumed) return TRUE;
        break;
    case WM_XBUTTONDOWN: case WM_XBUTTONUP: case WM_XBUTTONDBLCLK:
        if (consumed) return TRUE;
        break;
    default:
        if (consumed && msg != WM_KILLFOCUS) return 0;
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

Window::Window(const WindowDesc& desc) : impl_(std::make_unique<Impl>()) {
    EnableDpiAwareness();
    Impl& m = *impl_;
    m.owner = this;
    m.desc = desc;

    static const ATOM cls = [] {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = &Impl::Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        wc.lpszClassName = L"ideX.Window";
        return RegisterClassExW(&wc);
    }();
    (void)cls;

    // Create hidden, then size the client area for the DPI of the monitor the window landed on.
    m.scale = win32::DpiScale(nullptr);
    SIZE outer = m.OuterSize((int)std::lround(desc.size.x * m.scale), (int)std::lround(desc.size.y * m.scale));
    const std::wstring title = Utf8ToWide(desc.title);
    CreateWindowExW(0, L"ideX.Window", title.c_str(), m.Style(), CW_USEDEFAULT, CW_USEDEFAULT, outer.cx, outer.cy,
                    nullptr, nullptr, GetModuleHandleW(nullptr), &m);
    if (!m.hwnd) return;
    m.open = true;

    const float actual = win32::DpiScale(m.hwnd);
    if (actual != m.scale) {
        m.scale = actual;
        outer = m.OuterSize((int)std::lround(desc.size.x * m.scale), (int)std::lround(desc.size.y * m.scale));
        SetWindowPos(m.hwnd, nullptr, 0, 0, outer.cx, outer.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (desc.darkTitleBar) {
        BOOL dark = TRUE;
        DwmSetWindowAttribute(m.hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    }
    m.UpdateClientSize();
    if (desc.acceptDrops) RegisterDropTarget(m.hwnd, [impl = &m] { return impl->sink; });
    if (desc.visible) Show();
}

Window::~Window() {
    if (impl_->hwnd) {
        impl_->desc.quitOnClose = false;  // destroyed by the owner, not by the user
        DestroyWindow(impl_->hwnd);
    }
}

HWND__* Window::Handle() const { return impl_->hwnd; }
bool Window::IsOpen() const { return impl_->open; }
bool Window::IsMinimized() const { return impl_->minimized; }
int Window::PixelWidth() const { return impl_->width; }
int Window::PixelHeight() const { return impl_->height; }
float Window::DpiScale() const { return impl_->scale; }
Vec2 Window::SizeDip() const { return Vec2((float)impl_->width, (float)impl_->height) / impl_->scale; }

void Window::Show() {
    if (!impl_->hwnd) return;
    ShowWindow(impl_->hwnd, SW_SHOW);
    UpdateWindow(impl_->hwnd);
}

void Window::Close() {
    if (impl_->hwnd) PostMessageW(impl_->hwnd, WM_CLOSE, 0, 0);
}

void Window::SetTitle(std::string_view utf8) {
    if (impl_->hwnd) SetWindowTextW(impl_->hwnd, Utf8ToWide(utf8).c_str());
}

void Window::SetInputSink(IInputSink* sink) {
    impl_->sink = sink;
    if (sink && impl_->hwnd) sink->SetViewport(SizeDip(), impl_->scale);
}

} // namespace ideX::win32
