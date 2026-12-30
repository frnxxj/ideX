#pragma once

#include "ideX/render/DrawList.h"

namespace ideX {

namespace ui {
class Context;
class Widget;
} // namespace ui

// ===========================================================================
// ImGui-style frame API around a global ui::Context.
//
// For embedding ideX into an existing application. Together with the platform and renderer
// backends (ideX/impl/ideX_impl_win32.h, ideX/impl/ideX_impl_dx11.h) a frame looks like:
//
//     // init
//     ideX::CreateContext();
//     ideX::ImplWin32_Init(hwnd);
//     ideX::ImplDX11_Init(device, deviceContext);
//     ideX::GetRoot()->Add<ideX::ui::Button>("OK");
//
//     // WndProc
//     if (ideX::ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam)) return true;
//
//     // every frame
//     ideX::ImplDX11_NewFrame();
//     ideX::ImplWin32_NewFrame();
//     ideX::NewFrame();
//     ... optional immediate drawing: ideX::GetForegroundDrawList().FillRect(...) ...
//     ideX::Render();
//     ideX::ImplDX11_RenderDrawData(ideX::GetDrawData());
//
//     // shutdown
//     ideX::ImplDX11_Shutdown();
//     ideX::ImplWin32_Shutdown();
//     ideX::DestroyContext();
//
// Standalone apps can use ideX::Application instead, which does all of this internally.
//
// Limitations:
// - Threading: ideX is single-threaded. Contexts, widgets, fonts, DrawLists and Renderers must all be
//   used from one thread (the UI thread); nothing is internally synchronized.
// - The ImplWin32 / ImplDX11 backends keep one window and one device in static state, so this API
//   drives a single window. For several windows (or devices) create one ui::Context and one Renderer
//   per window yourself: Renderers share the glyph atlas and each uploads what it has not seen yet, and
//   Animator::Global() is ticked by exactly one live Context.
// ===========================================================================

// Per-frame inputs (filled by the platform backend) and outputs (read them before forwarding
// input to your own game / app logic).
struct FrameIO {
    // --- Inputs ---------------------------------------------------------------
    float deltaTime = 1.0f / 60.0f;  // seconds since the previous frame
    Vec2 displaySize;                // viewport size in DIPs
    float pixelScale = 1.0f;         // DIP -> device pixels (DPI scale)

    // --- Outputs (updated by NewFrame) ------------------------------------------
    bool wantCaptureMouse = false;     // the mouse is over (or dragging) a UI widget
    bool wantCaptureKeyboard = false;  // a UI widget has keyboard focus
    // The UI changed or animates, or the last Render() dropped glyphs (font atlas overflow): hosts that
    // render on demand draw another frame while it is true. Set by NewFrame(), may be raised by Render().
    bool needsRedraw = true;
};

// What the renderer backend draws: background list, UI, foreground list.
struct DrawData {
    const DrawList* lists[3] = {};
    int listCount = 0;
    Vec2 displaySize;        // DIPs
    float pixelScale = 1.0f;
    bool valid = false;      // cleared by NewFrame() or a change of current context
};

// Creates a context and makes it current. Returns it (also available through GetContext()).
ui::Context* CreateContext();
// Destroys `ctx` (the current one when null) if it was created by CreateContext().
void DestroyContext(ui::Context* ctx = nullptr);
ui::Context* GetContext();
// Makes an existing context current (for example one owned by your code). Not owned.
void SetContext(ui::Context* ctx);

FrameIO& GetIO();
ui::Widget* GetRoot();

// Applies FrameIO inputs, updates widgets, animations and layout, refreshes FrameIO outputs.
void NewFrame();
// Records the UI into the draw lists; GetDrawData() is valid afterwards.
void Render();
// Null until Render() for the current context, and after NewFrame() or a context switch.
DrawData* GetDrawData();

// Immediate-mode layers below / above the UI, cleared by NewFrame().
DrawList& GetBackgroundDrawList();
DrawList& GetForegroundDrawList();

} // namespace ideX
