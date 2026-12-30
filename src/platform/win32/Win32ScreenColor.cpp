// Eyedropper (win32::PickScreenColor): a topmost window over every monitor shows a frozen screenshot,
// so what the user sees is exactly what is picked, with a magnifier and the color under the cursor.
#include "ideX/platform/win32/Win32Platform.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

namespace ideX::win32 {

namespace {

constexpr int kLoupeCells = 15;  // screen pixels across the magnifier (odd: one center pixel)
constexpr int kCellPx = 10;      // magnified size of one pixel at 96 dpi
constexpr int kLabelPx = 28;     // color label below the magnifier at 96 dpi
constexpr int kOffsetPx = 24;    // distance from the cursor at 96 dpi
const LPCWSTR kCrossCursor = MAKEINTRESOURCEW(32515);  // IDC_CROSS (wide, with or without UNICODE)

struct EyedropperState {
    HWND hwnd = nullptr;
    int vx = 0, vy = 0, vw = 0, vh = 0;  // virtual screen (all monitors), device px
    HDC shotDC = nullptr;
    HBITMAP shot = nullptr;
    HGDIOBJ oldShot = nullptr;
    const u32* bits = nullptr;            // BGRA, top-down, vw x vh
    POINT cursor{};                       // screen coordinates
    RECT drawn{};                         // client rect of the magnifier last painted
    float scale = 1.0f;                   // DPI scale of the overlay
    std::function<void(std::optional<Color>)> done;
    bool finished = false;

    ~EyedropperState() {
        if (shotDC) {
            SelectObject(shotDC, oldShot);
            DeleteDC(shotDC);
        }
        if (shot) DeleteObject(shot);
    }

    int Px(int dip) const { return int(std::lround(float(dip) * scale)); }

    Color PixelAt(POINT screen) const {
        const int x = std::clamp(int(screen.x) - vx, 0, vw - 1);
        const int y = std::clamp(int(screen.y) - vy, 0, vh - 1);
        const u32 v = bits[size_t(y) * size_t(vw) + size_t(x)];
        return Color::FromBytes(int((v >> 16) & 0xFF), int((v >> 8) & 0xFF), int(v & 0xFF));
    }

    // Magnifier + label in client coordinates: below-right of the cursor, flipped at the monitor's edges.
    RECT LoupeRect() const {
        const int size = kLoupeCells * Px(kCellPx);
        const int w = size, h = size + Px(kLabelPx);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &mi);
        int x = cursor.x + Px(kOffsetPx), y = cursor.y + Px(kOffsetPx);
        if (x + w > mi.rcMonitor.right) x = cursor.x - Px(kOffsetPx) - w;
        if (y + h > mi.rcMonitor.bottom) y = cursor.y - Px(kOffsetPx) - h;
        return RECT{x - vx, y - vy, x - vx + w, y - vy + h};
    }

    void DrawLoupe(HDC dc) const {
        const RECT r = LoupeRect();
        const int cell = Px(kCellPx);
        const int size = kLoupeCells * cell;
        const int half = kLoupeCells / 2;
        SetStretchBltMode(dc, COLORONCOLOR);
        StretchBlt(dc, r.left, r.top, size, size, shotDC, cursor.x - vx - half, cursor.y - vy - half, kLoupeCells,
                   kLoupeCells, SRCCOPY);

        // Center pixel: white frame inside a black one, readable on any color.
        const int cx = r.left + half * cell, cy = r.top + half * cell;
        HBRUSH black = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        HBRUSH white = static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
        RECT center{cx - 1, cy - 1, cx + cell + 1, cy + cell + 1};
        FrameRect(dc, &center, black);
        RECT inner{cx, cy, cx + cell, cy + cell};
        FrameRect(dc, &inner, white);

        // Label: swatch + hex.
        const Color c = PixelAt(cursor);
        const RGBA8 b = c.ToRGBA8();
        RECT label{r.left, r.top + size, r.right, r.bottom};
        HBRUSH bg = CreateSolidBrush(RGB(28, 28, 32));
        FillRect(dc, &label, bg);
        DeleteObject(bg);
        const int pad = Px(6);
        RECT swatch{label.left + pad, label.top + pad, label.left + (label.bottom - label.top) - pad, label.bottom - pad};
        HBRUSH sw = CreateSolidBrush(RGB(b.r, b.g, b.b));
        FillRect(dc, &swatch, sw);
        DeleteObject(sw);
        FrameRect(dc, &swatch, white);
        wchar_t text[32];
        std::swprintf(text, 32, L"#%02X%02X%02X", b.r, b.g, b.b);
        HFONT font = CreateFontW(-Px(14), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ oldFont = SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(240, 240, 245));
        RECT textRect{swatch.right + pad, label.top, label.right - pad, label.bottom};
        DrawTextW(dc, text, -1, &textRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, oldFont);
        DeleteObject(font);

        RECT outline = r;
        FrameRect(dc, &outline, black);
    }

    void Paint() {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        const RECT& r = ps.rcPaint;
        const int w = r.right - r.left, h = r.bottom - r.top;
        if (w > 0 && h > 0) {
            // Double-buffered: the screenshot of the dirty area, the magnifier on top.
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
            HGDIOBJ old = SelectObject(mem, bmp);
            BitBlt(mem, 0, 0, w, h, shotDC, r.left, r.top, SRCCOPY);
            SetViewportOrgEx(mem, -r.left, -r.top, nullptr);
            DrawLoupe(mem);
            SetViewportOrgEx(mem, 0, 0, nullptr);
            BitBlt(dc, r.left, r.top, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteObject(bmp);
            DeleteDC(mem);
        }
        EndPaint(hwnd, &ps);
    }

    void MoveTo(POINT screen) {
        cursor = screen;
        InvalidateRect(hwnd, &drawn, FALSE);
        drawn = LoupeRect();
        InvalidateRect(hwnd, &drawn, FALSE);
    }

    // Closes the overlay, then reports. `this` is deleted by DestroyWindow (WM_NCDESTROY).
    void Finish(std::optional<Color> color) {
        if (finished) return;
        finished = true;
        auto callback = std::move(done);
        DestroyWindow(hwnd);
        if (callback) callback(color);
    }
};

EyedropperState* g_eyedropper = nullptr;

LRESULT CALLBACK EyedropperProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* s = reinterpret_cast<EyedropperState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        s = static_cast<EyedropperState*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        s->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
    }
    if (!s) return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
    case WM_PAINT: s->Paint(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr, kCrossCursor)); return TRUE;
    case WM_MOUSEMOVE: {
        POINT p;
        GetCursorPos(&p);
        s->MoveTo(p);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT p;
        GetCursorPos(&p);
        s->Finish(s->PixelAt(p));
        return 0;
    }
    case WM_RBUTTONDOWN: s->Finish(std::nullopt); return 0;
    case WM_KEYDOWN:
        switch (wp) {
        case VK_ESCAPE: s->Finish(std::nullopt); return 0;
        case VK_RETURN:
        case VK_SPACE: s->Finish(s->PixelAt(s->cursor)); return 0;
        case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: {
            // One pixel per press (ten with Shift); SetCursorPos sends the WM_MOUSEMOVE.
            const int step = (GetKeyState(VK_SHIFT) & 0x8000) ? 10 : 1;
            POINT p = s->cursor;
            p.x += wp == VK_LEFT ? -step : wp == VK_RIGHT ? step : 0;
            p.y += wp == VK_UP ? -step : wp == VK_DOWN ? step : 0;
            SetCursorPos(p.x, p.y);
            return 0;
        }
        default: break;
        }
        break;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) s->Finish(std::nullopt);  // switched away (Alt+Tab, Win key)
        return 0;
    case WM_DPICHANGED: return 0;  // the overlay keeps covering every monitor
    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        if (g_eyedropper == s) {  // else creation failed and PickScreenColor still owns it
            g_eyedropper = nullptr;
            delete s;
        }
        return 0;
    default: break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

bool PickScreenColor(std::function<void(std::optional<Color>)> done) {
    if (g_eyedropper || !done) return false;
    // Device pixels on every monitor, whatever the host's own DPI awareness is.
    const DPI_AWARENESS_CONTEXT previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto s = std::make_unique<EyedropperState>();
    s->vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    s->vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    s->vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    s->vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    s->done = std::move(done);

    bool ok = s->vw > 0 && s->vh > 0;
    if (ok) {
        HDC screen = GetDC(nullptr);
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = s->vw;
        bi.bmiHeader.biHeight = -s->vh;  // top-down
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        s->shot = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        s->shotDC = CreateCompatibleDC(screen);
        ok = s->shot && s->shotDC;
        if (ok) {
            s->oldShot = SelectObject(s->shotDC, s->shot);
            ok = BitBlt(s->shotDC, 0, 0, s->vw, s->vh, screen, s->vx, s->vy, SRCCOPY | CAPTUREBLT) != FALSE;
            GdiFlush();
            s->bits = static_cast<const u32*>(bits);
        }
        ReleaseDC(nullptr, screen);
    }
    if (ok) {
        static const ATOM cls = [] {
            WNDCLASSEXW wc{sizeof(wc)};
            wc.lpfnWndProc = &EyedropperProc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.hCursor = LoadCursorW(nullptr, kCrossCursor);
            wc.lpszClassName = L"ideX.Eyedropper";
            return RegisterClassExW(&wc);
        }();
        (void)cls;
        GetCursorPos(&s->cursor);
        HWND created = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"ideX.Eyedropper", L"Pick a color", WS_POPUP,
                                       s->vx, s->vy, s->vw, s->vh, nullptr, nullptr, GetModuleHandleW(nullptr), s.get());
        ok = created != nullptr;
    }
    if (previous) SetThreadDpiAwarenessContext(previous);
    if (!ok) return false;

    EyedropperState* state = s.release();  // owned by the window from here on (WM_NCDESTROY)
    g_eyedropper = state;
    state->scale = float(GetDpiForWindow(state->hwnd)) / 96.0f;
    state->drawn = state->LoupeRect();
    ShowWindow(state->hwnd, SW_SHOW);
    SetForegroundWindow(state->hwnd);
    SetFocus(state->hwnd);
    return true;
}

} // namespace ideX::win32
