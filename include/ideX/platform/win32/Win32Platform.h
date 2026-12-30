#pragma once

#include "ideX/core/Input.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>

struct HWND__;  // HWND without <windows.h>

namespace ideX::ui {
class Context;  // only for IInputSink::UiContext (no dependency on the UI library)
}

namespace ideX::win32 {

// Same types as WPARAM / LPARAM / LRESULT, so Win32 values pass through without casts.
using WParam = std::uintptr_t;
using LParam = std::intptr_t;
using LResult = std::intptr_t;

// Opts the process into Per-Monitor DPI awareness v2. Call once before creating windows
// (Window does it automatically). Harmless when a manifest already set it.
void EnableDpiAwareness();
// DIP -> device px scale of a window (GetDpiForWindow / 96).
float DpiScale(HWND__* hwnd);
// Monotonic time in seconds (QueryPerformanceCounter).
double TimeSeconds();

std::wstring Utf8ToWide(std::string_view text);
std::string WideToUtf8(std::wstring_view text);

// Virtual key (+ lParam for left/right modifiers) -> ideX::Key. Key::None when unmapped.
Key TranslateKey(WParam vk, LParam lp);
// Modifier state at the time of the message being processed.
KeyMods CurrentMods();

// ---------------------------------------------------------------------------
// Input sink: the subset of ui::Context (include/ideX/ui/Context.h) that Win32 input drives.
// HandleMessage() works with any type providing these methods (see the template below), so the
// platform layer does not depend on the UI library.
// ---------------------------------------------------------------------------
class IInputSink {
public:
    virtual ~IInputSink() = default;
    virtual void SetViewport(Vec2 sizeDip, float pixelScale) = 0;
    virtual void OnMouseMove(Vec2 pos) = 0;
    virtual void OnMouseLeave() = 0;
    virtual void OnMouseButton(MouseButton b, bool down, Vec2 pos, KeyMods mods, int clickCount) = 0;
    virtual void OnMouseWheel(Vec2 delta, Vec2 pos) = 0;
    virtual void OnKey(Key key, bool down, bool repeat, KeyMods mods) = 0;
    virtual void OnTextInput(u32 codepoint) = 0;
    virtual void OnFocusLost() = 0;
    // IME composition (HandleImeMessage). Optional: the defaults ignore the IME.
    virtual void OnComposition(const CompositionEvent& /*e*/) {}
    // Caret of the focused text field in client DIPs, where the IME windows are placed.
    virtual bool TextInputCaret(Rect& /*clientDip*/) { return false; }
    // The UI context behind the sink, if any (win32::Window exposes it to UI Automation).
    virtual ui::Context* UiContext() { return nullptr; }
    // Files / text dragged from other applications (RegisterDropTarget). Positions in client DIPs; each
    // returns the effect accepted at that point. Optional: the defaults accept nothing.
    virtual DropEffect OnDragEnter(const ExternalDragData& /*data*/, Vec2 /*pos*/, KeyMods /*mods*/) { return DropEffect::None; }
    virtual DropEffect OnDragOver(Vec2 /*pos*/, KeyMods /*mods*/) { return DropEffect::None; }
    virtual void OnDragLeave() {}
    virtual DropEffect OnDrop(Vec2 /*pos*/, KeyMods /*mods*/) { return DropEffect::None; }
};

// Adapts any object with the Context methods (e.g. ui::Context) to IInputSink.
template <class Ctx>
class ContextInputSink final : public IInputSink {
public:
    explicit ContextInputSink(Ctx& ctx) : ctx_(ctx) {}
    void SetViewport(Vec2 sizeDip, float pixelScale) override { ctx_.SetViewport(sizeDip, pixelScale); }
    void OnMouseMove(Vec2 pos) override { ctx_.OnMouseMove(pos); }
    void OnMouseLeave() override { ctx_.OnMouseLeave(); }
    void OnMouseButton(MouseButton b, bool down, Vec2 pos, KeyMods mods, int clickCount) override {
        ctx_.OnMouseButton(b, down, pos, mods, clickCount);
    }
    void OnMouseWheel(Vec2 delta, Vec2 pos) override { ctx_.OnMouseWheel(delta, pos); }
    void OnKey(Key key, bool down, bool repeat, KeyMods mods) override { ctx_.OnKey(key, down, repeat, mods); }
    void OnTextInput(u32 codepoint) override { ctx_.OnTextInput(codepoint); }
    void OnFocusLost() override { ctx_.OnFocusLost(); }
    void OnComposition(const CompositionEvent& e) override {
        if constexpr (requires { ctx_.OnComposition(e); }) ctx_.OnComposition(e);
    }
    bool TextInputCaret(Rect& r) override {
        if constexpr (requires { ctx_.TextInputCaret(r); }) return ctx_.TextInputCaret(r);
        else return false;
    }
    ui::Context* UiContext() override {
        if constexpr (std::is_same_v<Ctx, ui::Context>) return &ctx_;
        else return nullptr;
    }
    DropEffect OnDragEnter(const ExternalDragData& data, Vec2 pos, KeyMods mods) override {
        if constexpr (requires { ctx_.OnExternalDragEnter(data, pos, mods); }) return ctx_.OnExternalDragEnter(data, pos, mods);
        else return DropEffect::None;
    }
    DropEffect OnDragOver(Vec2 pos, KeyMods mods) override {
        if constexpr (requires { ctx_.OnExternalDragOver(pos, mods); }) return ctx_.OnExternalDragOver(pos, mods);
        else return DropEffect::None;
    }
    void OnDragLeave() override {
        if constexpr (requires { ctx_.OnExternalDragLeave(); }) ctx_.OnExternalDragLeave();
    }
    DropEffect OnDrop(Vec2 pos, KeyMods mods) override {
        if constexpr (requires { ctx_.OnExternalDrop(pos, mods); }) return ctx_.OnExternalDrop(pos, mods);
        else return DropEffect::None;
    }

private:
    Ctx& ctx_;
};

// Translates one window message into sink calls. Use it from your own WndProc when embedding ideX
// into an existing window (overlay):
//
//     LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
//         if (ideX::win32::HandleMessage(uiContext, hwnd, msg, wp, lp)) {
//             if (msg == WM_SETCURSOR) return TRUE;   // the UI cursor was applied
//         }
//         ...
//     }
//
// Positions are converted to DIPs with the window's DPI. Mouse capture is taken while a button is
// held, click counts (double / triple click) are computed here, UTF-16 surrogates are joined,
// WM_SIZE / WM_DPICHANGED update the viewport. Returns true when the message was translated into
// input (WM_SYSKEY* return false so DefWindowProc still handles Alt+F4 and the system menu).
// WM_SETCURSOR over the client area applies the cursor last set through PlatformServices.
// WM_IME_STARTCOMPOSITION / WM_IME_COMPOSITION move the system IME windows to the text caret
// (sink.TextInputCaret); call HandleImeMessage first for an inline composition drawn by the UI.
bool HandleMessage(IInputSink& sink, HWND__* hwnd, unsigned msg, WParam wp, LParam lp);

template <class Ctx>
    requires(!std::is_base_of_v<IInputSink, Ctx>)
bool HandleMessage(Ctx& ctx, HWND__* hwnd, unsigned msg, WParam wp, LParam lp) {
    ContextInputSink<Ctx> sink(ctx);
    return HandleMessage(static_cast<IInputSink&>(sink), hwnd, msg, wp, lp);
}

// IME with an inline composition: call before HandleMessage (Window does). The composition string goes
// to the sink (OnComposition) to be drawn at the caret, the committed text arrives as OnTextInput, the
// system composition window is hidden and the candidate list is placed under the caret. Returns true when
// the message is fully handled: return `result` from the WndProc without calling DefWindowProc.
// Without it HandleMessage still moves the system composition / candidate windows to the caret.
bool HandleImeMessage(IInputSink& sink, HWND__* hwnd, unsigned msg, WParam wp, LParam lp, LResult& result);

template <class Ctx>
    requires(!std::is_base_of_v<IInputSink, Ctx>)
bool HandleImeMessage(Ctx& ctx, HWND__* hwnd, unsigned msg, WParam wp, LParam lp, LResult& result) {
    ContextInputSink<Ctx> sink(ctx);
    return HandleImeMessage(static_cast<IInputSink&>(sink), hwnd, msg, wp, lp, result);
}

// Forgets the per-window input state kept by HandleMessage (done automatically on WM_NCDESTROY).
void ResetInputState(HWND__* hwnd);

// ---------------------------------------------------------------------------
// Eyedropper: freezes all monitors in a fullscreen overlay with a magnifier under the cursor. Click picks
// the pixel, Escape / right click cancel, arrow keys move by one pixel and Enter picks. Returns at once
// (false when the overlay could not be created); `done` runs later from the message loop, with the color
// or nullopt. One pick at a time: a second call while one is open returns false.
// ---------------------------------------------------------------------------
bool PickScreenColor(std::function<void(std::optional<Color>)> done);

// ---------------------------------------------------------------------------
// Drag and drop from other applications (OLE): files from Explorer, text from browsers and editors.
// Registers `hwnd` as a drop target that forwards to the sink returned by `sink` (looked up on every
// event, nullptr = refuse): IInputSink::OnDragEnter / OnDragOver / OnDragLeave / OnDrop. The Windows
// drag image (Explorer's thumbnail) is shown over the window. Initialises OLE on the calling thread,
// which must be the window's thread and single-threaded (STA). Returns false when the window cannot
// be registered (for example it already has a drop target of its own). win32::Window does this itself
// (WindowDesc::acceptDrops), as does ImplWin32_Init. Revoke before the window is destroyed.
// ---------------------------------------------------------------------------
bool RegisterDropTarget(HWND__* hwnd, std::function<IInputSink*()> sink);
void RevokeDropTarget(HWND__* hwnd);

// ---------------------------------------------------------------------------
// IPlatformServices for Win32: cursors, UTF-8 clipboard, QPC time, eyedropper.
// ---------------------------------------------------------------------------
class PlatformServices final : public IPlatformServices {
public:
    explicit PlatformServices(HWND__* hwnd = nullptr) : hwnd_(hwnd) {}
    void SetWindow(HWND__* hwnd) { hwnd_ = hwnd; }

    void SetCursor(Cursor cursor) override;
    std::string GetClipboardText() override;
    void SetClipboardText(std::string_view text) override;
    double TimeSeconds() override { return win32::TimeSeconds(); }
    bool CanPickScreenColor() const override { return true; }
    bool PickScreenColor(std::function<void(std::optional<Color>)> done) override {
        return win32::PickScreenColor(std::move(done));
    }

private:
    HWND__* hwnd_ = nullptr;
};

// ---------------------------------------------------------------------------
// Window: a top-level window with DPI handling and live rendering during modal resize / move.
// ---------------------------------------------------------------------------
struct WindowDesc {
    std::string title = "ideX";
    Vec2 size{1280.0f, 800.0f};    // client size, DIPs
    Vec2 minSize{320.0f, 200.0f};  // client size, DIPs
    bool resizable = true;
    bool darkTitleBar = true;
    bool visible = true;           // show right away (otherwise call Show())
    bool quitOnClose = true;       // PostQuitMessage when the window is destroyed
    bool acceptDrops = true;       // files / text dragged from other applications (RegisterDropTarget)
};

class Window : NonCopyable {
public:
    explicit Window(const WindowDesc& desc);
    ~Window();

    HWND__* Handle() const;
    bool IsOpen() const;
    bool IsMinimized() const;
    int PixelWidth() const;   // client size, device px
    int PixelHeight() const;
    float DpiScale() const;
    Vec2 SizeDip() const;

    void Show();
    void Close();
    void SetTitle(std::string_view utf8);

    // Input is translated with HandleMessage() and forwarded here (nullptr = none). Not owned.
    void SetInputSink(IInputSink* sink);
    // Convenience: route input to any Context-like object (kept alive by the caller).
    template <class Ctx> void SetInputTarget(Ctx& ctx) {
        ownedSink_ = std::make_unique<ContextInputSink<Ctx>>(ctx);
        SetInputSink(ownedSink_.get());
    }

    // Client size (device px) or DPI changed. Not called while minimized.
    std::function<void(int pixelWidth, int pixelHeight, float dpiScale)> onResize;
    // Render now: WM_PAINT and, while the user drags the border or moves the window (Windows runs a
    // modal loop then), after every WM_SIZE and on a ~60 Hz timer.
    std::function<void()> onPaint;
    // WM_CLOSE: return false to keep the window open.
    std::function<bool()> onClose;
    // Runs before the default handling of every message; return true to stop it (and set `result`).
    std::function<bool(unsigned msg, WParam wp, LParam lp, LResult& result)> onMessage;

    struct Impl;

private:
    std::unique_ptr<Impl> impl_;
    std::unique_ptr<IInputSink> ownedSink_;
};

} // namespace ideX::win32
