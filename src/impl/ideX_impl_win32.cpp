#include "ideX/impl/ideX_impl_win32.h"

#include "ideX/Integration.h"
#include "ideX/platform/win32/Win32Fonts.h"
#include "ideX/platform/win32/Win32Platform.h"
#include "ideX/render/Font.h"
#include "ideX/ui/Context.h"

#include <windows.h>

#include <algorithm>
#include <memory>

namespace ideX {

namespace {

constexpr float kMaxDeltaTime = 0.1f;  // clamp after breakpoints / stalls

struct ImplWin32State {
    HWND hwnd = nullptr;
    win32::PlatformServices services;
    double lastTime = 0.0;
    bool dropTarget = false;
    // Drops from other applications go to the context current at that moment.
    ui::Context* dropContext = nullptr;
    std::unique_ptr<win32::ContextInputSink<ui::Context>> dropSink;
};

std::unique_ptr<ImplWin32State>& State() {
    static std::unique_ptr<ImplWin32State> state;
    return state;
}

// The current context may have been created (or switched) after Init.
void AttachServices(ImplWin32State& s) {
    if (ui::Context* ctx = GetContext(); ctx && !ctx->PlatformServices()) ctx->SetPlatformServices(&s.services);
}

} // namespace

void ImplWin32_EnableDpiAwareness() { win32::EnableDpiAwareness(); }

bool ImplWin32_Init(HWND__* hwnd, const ImplWin32Options& options) {
    auto& state = State();
    if (!hwnd || state) return false;

    state = std::make_unique<ImplWin32State>();
    state->hwnd = hwnd;
    state->services.SetWindow(hwnd);
    state->lastTime = win32::TimeSeconds();
    if (options.loadSystemFonts && !Font::Default()) win32::LoadSystemFonts(true);
    AttachServices(*state);
    if (options.acceptDrops) {
        state->dropTarget = win32::RegisterDropTarget(hwnd, []() -> win32::IInputSink* {
            ImplWin32State* s = State().get();
            ui::Context* ctx = GetContext();
            if (!s || !ctx) return nullptr;
            if (s->dropContext != ctx || !s->dropSink) {
                s->dropSink = std::make_unique<win32::ContextInputSink<ui::Context>>(*ctx);
                s->dropContext = ctx;
            }
            return s->dropSink.get();
        });
    }
    return true;
}

void ImplWin32_Shutdown() {
    auto& state = State();
    if (!state) return;
    if (ui::Context* ctx = GetContext(); ctx && ctx->PlatformServices() == &state->services)
        ctx->SetPlatformServices(nullptr);
    if (state->dropTarget) win32::RevokeDropTarget(state->hwnd);
    win32::ResetInputState(state->hwnd);
    state.reset();
}

void ImplWin32_NewFrame() {
    auto& state = State();
    IX_ASSERT(state && "ideX: call ideX::ImplWin32_Init() first");
    if (!state) return;
    AttachServices(*state);

    FrameIO& io = GetIO();
    RECT rc{};
    ::GetClientRect(state->hwnd, &rc);
    float scale = win32::DpiScale(state->hwnd);
    if (scale <= 0.0f) scale = 1.0f;
    io.pixelScale = scale;
    io.displaySize = Vec2(float(rc.right - rc.left) / scale, float(rc.bottom - rc.top) / scale);

    double now = win32::TimeSeconds();
    io.deltaTime = std::clamp(float(now - state->lastTime), 0.0f, kMaxDeltaTime);
    state->lastTime = now;
}

bool ImplWin32_WndProcHandler(HWND__* hwnd, unsigned msg, std::uintptr_t wParam, std::intptr_t lParam) {
    ui::Context* ctx = GetContext();
    if (!ctx || !State()) return false;
    bool translated = win32::HandleMessage(*ctx, hwnd, msg, wParam, lParam);
    return translated && msg == WM_SETCURSOR;
}

} // namespace ideX
