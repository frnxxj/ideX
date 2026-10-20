#pragma once

#include "ideX/core/Color.h"

#include <functional>
#include <memory>
#include <string>

namespace ideX {

class DrawList;
class Renderer;
class IRenderBackend;
namespace ui {
class Context;
class Widget;
} // namespace ui
namespace win32 {
class Window;
} // namespace win32

struct AppDesc {
    std::string title = "ideX";
    int width = 1280;  // client size, DIPs
    int height = 800;
    int minWidth = 320;
    int minHeight = 200;
    bool resizable = true;
    bool vsync = true;
    bool darkTitleBar = true;
    Color clearColor = Color::Hex(0x111114);
    bool loadSystemFonts = true;  // Segoe UI (+ icon / symbol fallbacks) becomes Font::Default()
    bool debugDevice = false;     // D3D11 debug layer when installed
    bool acceptDrops = true;      // files / text dragged from other applications reach the UI (ui/DragDrop.h)
    float maxDeltaTime = 0.1f;    // dt clamp in seconds (breakpoints, stalls)
};

// ===========================================================================
// Application: a ready-made window + D3D11 device + swap chain + Renderer + ui::Context.
//
//     ideX::AppDesc desc;
//     desc.title = "Hello";
//     ideX::Application app(desc);
//     app.Root()->Add<ideX::ui::Button>("OK");
//     app.onUpdate = [&](float dt) { ... };
//     app.onDraw = [&](ideX::DrawList& background, ideX::DrawList& foreground) { ... };
//     return app.Run();
//
// Frames are rendered on demand: while the Context does not need a redraw the loop sleeps in
// MsgWaitForMultipleObjects (timeout = Context::TimeUntilNextRedraw()), so an idle app uses no CPU
// or GPU. Animations run on vsync through the swap chain's frame-latency waitable object. The window
// keeps rendering while it is being resized or moved. When the D3D11 device is removed or reset (TDR,
// driver update, GPU switch) the device and swap chain are recreated and the UI continues unchanged.
// ===========================================================================
class Application {
public:
    explicit Application(const AppDesc& desc = {});
    ~Application();
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    // False when the window, device or swap chain could not be created (Run() then returns 1).
    bool IsValid() const;

    // Runs the message / render loop until the window closes or Quit() is called. Returns the exit code.
    int Run();
    void Quit(int exitCode = 0);
    // Renders another frame even if the UI does not need one (e.g. after external state changed).
    void RequestRedraw();
    // Testing aid: handles the next frame as if the device had been removed (the device and swap chain
    // are recreated, textures re-uploaded). Real device losses are detected automatically.
    void SimulateDeviceLoss();

    ui::Context& Context();
    ui::Widget* Root();
    Renderer& GetRenderer();
    IRenderBackend& Backend();
    win32::Window& Window();

    float DeltaTime() const;  // dt of the last frame, seconds
    float Fps() const;        // smoothed, counts rendered frames only

    // Called once per rendered frame before the Context updates (widget changes are laid out this frame).
    std::function<void(float dt)> onUpdate;
    // Called after the Context update: immediate drawing below and above the UI (lists already cleared).
    std::function<void(DrawList& background, DrawList& foreground)> onDraw;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ideX
