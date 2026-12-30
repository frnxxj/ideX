#pragma once

#include <cstdint>

// ideX platform backend for Win32 (ImGui-style). Feeds window input, DPI, size and frame time
// into the current ideX context (see ideX/Integration.h). Does not need <windows.h>.
//
//     ideX::ImplWin32_Init(hwnd);
//     // in your WndProc, before your own handling:
//     if (ideX::ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam)) return true;
//     // every frame, before ideX::NewFrame():
//     ideX::ImplWin32_NewFrame();
//
// Input always reaches the UI; check ideX::GetIO().wantCaptureMouse / wantCaptureKeyboard to decide
// whether your application should also react to it.

struct HWND__;

namespace ideX {

struct ImplWin32Options {
    // Load Segoe UI (+ icon / symbol fallbacks) as Font::Default() when no default font is set yet.
    bool loadSystemFonts = true;
    // Files / text dragged from other applications (Explorer, browsers) reach the UI as drag and drop
    // (ui/DragDrop.h). Needs an STA thread; skipped when the window already has an OLE drop target.
    bool acceptDrops = true;
};

// Opts the process into per-monitor DPI awareness (v2). Call before creating your window.
void ImplWin32_EnableDpiAwareness();

bool ImplWin32_Init(HWND__* hwnd, const ImplWin32Options& options = {});
void ImplWin32_Shutdown();
// Updates FrameIO: delta time, viewport size (DIPs) and DPI scale of the window.
void ImplWin32_NewFrame();
// Forwards a window message to the current context. Returns true when the message is fully handled
// and must not reach DefWindowProc (only WM_SETCURSOR over the client area, where ideX sets the cursor).
bool ImplWin32_WndProcHandler(HWND__* hwnd, unsigned msg, std::uintptr_t wParam, std::intptr_t lParam);

} // namespace ideX
