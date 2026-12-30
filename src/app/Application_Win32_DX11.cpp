// Standalone application: Win32 window + D3D11 swap chain + Renderer + ui::Context.
// Compiled only when the UI library (track C) is present, see the root CMakeLists.txt.
#include "ideX/app/Application.h"

#include "ideX/backends/dx11/DX11Backend.h"
#include "ideX/backends/dx11/DX11SwapChain.h"
#include "ideX/platform/win32/Win32Fonts.h"
#include "ideX/platform/win32/Win32Platform.h"
#include "ideX/render/Renderer.h"
#include "ideX/ui/Context.h"

#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>

namespace ideX {

using Microsoft::WRL::ComPtr;

struct Application::Impl {
    Application* owner = nullptr;
    AppDesc desc;
    bool valid = false;

    // Declaration order = reverse destruction order: the UI goes first, the window last.
    std::unique_ptr<win32::Window> window;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    std::unique_ptr<dx11::SwapChain> swapChain;
    std::unique_ptr<dx11::Backend> backend;
    std::unique_ptr<Renderer> renderer;
    win32::PlatformServices services;
    std::unique_ptr<ui::Context> ui;

    bool running = false;
    int exitCode = 0;
    bool redrawRequested = true;  // first frame
    bool sizeChanged = false;
    bool idleBeforeFrame = true;  // the loop slept since the last frame: use a nominal dt
    double lastFrameTime = 0.0;
    float dt = 1.0f / 60.0f;
    float fps = 0.0f;
    bool deviceLost = false;
    int recreateFailures = 0;

    bool WantsFrame() const {
        return redrawRequested || sizeChanged || ui->NeedsRedraw() || renderer->WantsRedraw();
    }
    bool CreateDeviceAndSwapChain();
    bool RecreateDevice();
    void Frame();
};

bool Application::Impl::CreateDeviceAndSwapChain() {
    dx11::DeviceOptions dopts;
    dopts.debugLayer = desc.debugDevice;
    if (!dx11::CreateDevice(dopts, &device, &context)) return false;
    dx11::SwapChainDesc sd;
    sd.hwnd = window->Handle();
    sd.vsync = desc.vsync;
    swapChain = std::make_unique<dx11::SwapChain>(device.Get(), sd);
    return swapChain->IsValid();
}

// Device removed / reset: everything on the old device goes, the Renderer and the UI stay.
bool Application::Impl::RecreateDevice() {
    OutputDebugStringA("[ideX] D3D11 device lost, recreating the device and swap chain\n");
    renderer->InvalidateDeviceObjects();
    backend->InvalidateDeviceObjects();
    swapChain.reset();
    if (context) {
        context->ClearState();
        context->Flush();
    }
    context.Reset();
    device.Reset();
    if (!CreateDeviceAndSwapChain() || !backend->CreateDeviceObjects(device.Get(), context.Get())) return false;
    deviceLost = false;
    redrawRequested = true;
    return true;
}

void Application::Impl::Frame() {
    if (deviceLost) return;
    const int w = swapChain->Width(), h = swapChain->Height();
    if (w <= 0 || h <= 0) return;

    const double now = win32::TimeSeconds();
    float frameDt = idleBeforeFrame ? 1.0f / 60.0f : (float)(now - lastFrameTime);
    dt = std::clamp(frameDt, 0.0f, desc.maxDeltaTime);
    if (!idleBeforeFrame && frameDt > 0) fps = fps > 0 ? fps * 0.9f + 0.1f / frameDt : 1.0f / frameDt;
    lastFrameTime = now;
    idleBeforeFrame = false;
    redrawRequested = false;
    sizeChanged = false;

    if (owner->onUpdate) owner->onUpdate(dt);
    ui->Update(dt);  // also clears the background / foreground lists
    if (owner->onDraw) owner->onDraw(ui->BackgroundDrawList(), ui->ForegroundDrawList());
    const DrawList& uiList = ui->Render();
    const DrawList* lists[] = {&ui->BackgroundDrawList(), &uiList, &ui->ForegroundDrawList()};

    backend->SetRenderTarget(swapChain->RenderTargetView(), w, h);
    renderer->Render(lists, w, h, window->DpiScale(), desc.clearColor);
    if (!swapChain->Present() || backend->IsDeviceLost()) deviceLost = true;  // recreated by Run()
}

Application::Application(const AppDesc& desc) : impl_(std::make_unique<Impl>()) {
    Impl& m = *impl_;
    m.owner = this;
    m.desc = desc;

    win32::WindowDesc wd;
    wd.title = desc.title;
    wd.size = Vec2((float)desc.width, (float)desc.height);
    wd.minSize = Vec2((float)desc.minWidth, (float)desc.minHeight);
    wd.resizable = desc.resizable;
    wd.darkTitleBar = desc.darkTitleBar;
    wd.acceptDrops = desc.acceptDrops;
    wd.visible = false;  // shown after the first frame (no white flash)
    wd.quitOnClose = true;
    m.window = std::make_unique<win32::Window>(wd);
    if (!m.window->Handle()) return;

    if (!m.CreateDeviceAndSwapChain()) return;
    dx11::BackendOptions bopts;
    bopts.preserveState = false;  // we own the device context
    m.backend = std::make_unique<dx11::Backend>(m.device.Get(), m.context.Get(), bopts);
    if (!m.backend->IsValid()) return;
    m.renderer = std::make_unique<Renderer>(*m.backend);

    if (desc.loadSystemFonts) win32::LoadSystemFonts(true);

    m.ui = std::make_unique<ui::Context>();
    m.services.SetWindow(m.window->Handle());
    m.ui->SetPlatformServices(&m.services);
    m.ui->SetViewport(m.window->SizeDip(), m.window->DpiScale());
    m.window->SetInputTarget(*m.ui);  // HandleMessage -> Context, incl. viewport on WM_SIZE / WM_DPICHANGED

    m.window->onResize = [&m](int w, int h, float) {
        if (m.swapChain) m.swapChain->Resize(w, h);  // null only while a lost device is being recreated
        m.sizeChanged = true;
    };
    // WM_PAINT, live resize (after each WM_SIZE) and the ~60 Hz timer of the modal move/size loop.
    m.window->onPaint = [&m] {
        if (m.WantsFrame()) m.Frame();
    };
    m.window->onMessage = [&m](unsigned msg, win32::WParam, win32::LParam, win32::LResult&) {
        if (msg == WM_PAINT) m.redrawRequested = true;  // exposed area: present again
        return false;
    };
    m.valid = true;
}

Application::~Application() = default;

bool Application::IsValid() const { return impl_->valid; }

int Application::Run() {
    Impl& m = *impl_;
    if (!m.valid) return 1;
    m.running = true;
    m.exitCode = 0;

    // First frame before showing the window.
    m.swapChain->WaitForNextFrame();
    m.Frame();
    m.window->Show();

    while (m.running) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                m.running = false;
                m.exitCode = (int)msg.wParam;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!m.running) break;

        if (m.deviceLost) {
            // Device removed / reset: recreate it; while that fails (driver restarting) retry for ~10 s.
            if (!m.RecreateDevice()) {
                if (++m.recreateFailures > 40) {
                    OutputDebugStringA("[ideX] could not recreate the D3D11 device, quitting\n");
                    m.exitCode = 2;
                    break;
                }
                MsgWaitForMultipleObjectsEx(0, nullptr, 250, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                continue;
            }
            m.recreateFailures = 0;
        }

        const bool minimized = m.window->IsMinimized();
        if (minimized || !m.WantsFrame()) {
            // Idle: sleep until input arrives or the UI's next scheduled redraw (caret blink, tooltip).
            DWORD timeout = INFINITE;
            if (!minimized) {
                const double wait = m.ui->TimeUntilNextRedraw();
                if (std::isfinite(wait)) timeout = (DWORD)std::ceil(std::max(wait, 0.0) * 1000.0);
            }
            MsgWaitForMultipleObjectsEx(0, nullptr, timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            m.idleBeforeFrame = true;
            continue;
        }
        if (m.swapChain->IsOccluded()) {
            // Window fully covered: throttle to ~10 Hz; the next Present tells whether it is visible again.
            MsgWaitForMultipleObjectsEx(0, nullptr, 100, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }

        // Wait until DXGI can take a frame (vsync pacing, latency <= maxFrameLatency) but keep
        // handling input meanwhile: the waitable stays signalled until we actually wait on it.
        if (HANDLE waitable = (HANDLE)m.swapChain->FrameLatencyWaitable()) {
            DWORD r = MsgWaitForMultipleObjectsEx(1, &waitable, 1000, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            if (r == WAIT_OBJECT_0 + 1) continue;  // messages first, then wait again
        }
        m.Frame();
    }
    return m.exitCode;
}

void Application::Quit(int exitCode) {
    impl_->exitCode = exitCode;
    impl_->running = false;
    PostQuitMessage(exitCode);
}

void Application::RequestRedraw() { impl_->redrawRequested = true; }

void Application::SimulateDeviceLoss() { impl_->deviceLost = true; }

ui::Context& Application::Context() { return *impl_->ui; }
ui::Widget* Application::Root() { return impl_->ui->Root(); }
Renderer& Application::GetRenderer() { return *impl_->renderer; }
IRenderBackend& Application::Backend() { return *impl_->backend; }
win32::Window& Application::Window() { return *impl_->window; }
float Application::DeltaTime() const { return impl_->dt; }
float Application::Fps() const { return impl_->fps; }

} // namespace ideX
