// ideX drop-in example: a plain Win32 + Direct3D 11 application (written the way an existing game or
// tool would be) with ideX added through the ImGui-style backends.
//
// Built only from the drop-in sources (see CMakeLists.txt next to this file), exactly as you would add
// ideX to a Visual Studio project by hand:
//   src/ideX.cpp, src/ideX_freetype.c, src/ideX_harfbuzz.cpp, src/ideX_win32.cpp, src/ideX_dx11.cpp
//   include dirs: include, third_party/freetype/include
//
// Usage: dropin_dx11 [--frames N] [--warp] [--simulate-device-loss N] [--screenshot file.png]
//   --frames N                quit after N frames (automated runs)
//   --warp                    use the WARP software rasterizer
//   --simulate-device-loss N  at frame N recreate the device as after a real device loss
//   --screenshot file.png     save the last frame (with --frames)

#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wincodec.h>

#include <ideX/ideX.h>
#include <ideX/impl/ideX_impl_dx11.h>
#include <ideX/impl/ideX_impl_win32.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")

// --- Host renderer state (what the existing application already has) -------------------------
static ID3D11Device* g_device = nullptr;
static ID3D11DeviceContext* g_context = nullptr;
static IDXGISwapChain* g_swapChain = nullptr;
static ID3D11RenderTargetView* g_rtv = nullptr;
static UINT g_resizeWidth = 0, g_resizeHeight = 0;
static bool g_warp = false;

static void CreateRenderTarget() {
    ID3D11Texture2D* backBuffer = nullptr;
    g_swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    g_device->CreateRenderTargetView(backBuffer, nullptr, &g_rtv);
    backBuffer->Release();
}

static void CleanupRenderTarget() {
    if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; }
}

static bool CreateDeviceD3D(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0};
    HRESULT hr = DXGI_ERROR_UNSUPPORTED;
    if (!g_warp)
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 1, D3D11_SDK_VERSION,
                                           &sd, &g_swapChain, &g_device, nullptr, &g_context);
    if (hr == DXGI_ERROR_UNSUPPORTED)  // no GPU (or --warp): software rasterizer
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 1, D3D11_SDK_VERSION,
                                           &sd, &g_swapChain, &g_device, nullptr, &g_context);
    if (FAILED(hr)) return false;
    CreateRenderTarget();
    return true;
}

static void CleanupDeviceD3D() {
    CleanupRenderTarget();
    if (g_swapChain) { g_swapChain->Release(); g_swapChain = nullptr; }
    if (g_context) {  // D3D11 destroys objects lazily: unbind and flush so the window is free for a new swap chain
        g_context->ClearState();
        g_context->Flush();
    }
    if (g_context) { g_context->Release(); g_context = nullptr; }
    if (g_device) { g_device->Release(); g_device = nullptr; }
}

// Device removed / reset (TDR, driver update, GPU switch): the host recreates its device as usual and
// ideX moves its objects over. The ideX context, the widgets and ImplDX11_CreateTexture textures survive.
static bool RecoverDevice(HWND hwnd) {
    ideX::ImplDX11_InvalidateDeviceObjects();
    CleanupDeviceD3D();
    if (!CreateDeviceD3D(hwnd)) {
        std::printf("CreateDeviceD3D failed\n");
        return false;
    }
    return ideX::ImplDX11_CreateDeviceObjects(g_device, g_context);
}

static LRESULT WINAPI WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    // 1) Let ideX see every message first.
    if (ideX::ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam)) return true;

    switch (msg) {
    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED) {
            g_resizeWidth = LOWORD(lParam);
            g_resizeHeight = HIWORD(lParam);
        }
        return 0;
    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) return 0;  // no Alt application menu
        break;
    case WM_DESTROY:
        ::PostQuitMessage(0);
        return 0;
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

// --- Optional: save the back buffer as PNG (automated checks) -----------------------------------
static bool SaveBackBuffer(const char* path) {
    ID3D11Texture2D* back = nullptr;
    if (FAILED(g_swapChain->GetBuffer(0, IID_PPV_ARGS(&back)))) return false;
    D3D11_TEXTURE2D_DESC td;
    back->GetDesc(&td);
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    td.MiscFlags = 0;
    ID3D11Texture2D* staging = nullptr;
    bool ok = SUCCEEDED(g_device->CreateTexture2D(&td, nullptr, &staging));
    std::vector<BYTE> bgra(size_t(td.Width) * td.Height * 4);
    D3D11_MAPPED_SUBRESOURCE m{};
    if (ok) {
        g_context->CopyResource(staging, back);
        ok = SUCCEEDED(g_context->Map(staging, 0, D3D11_MAP_READ, 0, &m));
    }
    if (ok) {
        for (UINT y = 0; y < td.Height; ++y)
            for (UINT x = 0; x < td.Width; ++x) {
                const BYTE* s = (const BYTE*)m.pData + size_t(y) * m.RowPitch + size_t(x) * 4;  // RGBA
                BYTE* d = &bgra[(size_t(y) * td.Width + x) * 4];
                d[0] = s[2], d[1] = s[1], d[2] = s[0], d[3] = 255;
            }
        g_context->Unmap(staging, 0);
    }
    if (staging) staging->Release();
    back->Release();

    IWICImagingFactory* factory = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    wchar_t wpath[MAX_PATH];
    ok = ok && MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, MAX_PATH) > 0 &&
         SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
         SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(wpath, GENERIC_WRITE)) &&
         SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
         SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) &&
         SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
         SUCCEEDED(frame->SetSize(td.Width, td.Height)) && SUCCEEDED(frame->SetPixelFormat(&format)) &&
         SUCCEEDED(frame->WritePixels(td.Height, td.Width * 4, (UINT)bgra.size(), bgra.data())) &&
         SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
    if (frame) frame->Release();
    if (encoder) encoder->Release();
    if (stream) stream->Release();
    if (factory) factory->Release();
    return ok;
}

// --- The UI, built once with the retained widget API ------------------------------------------
static ideX::ui::Label* g_status = nullptr;

// A host-provided image (straight alpha, soft transparent edge) uploaded through ImplDX11_CreateTexture.
static ideX::TexturePtr MakeBadgeTexture() {
    const int n = 128;
    std::vector<unsigned char> px(size_t(n) * n * 4);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            float u = (x + 0.5f) / n - 0.5f, v = (y + 0.5f) / n - 0.5f;
            float d = std::sqrt(u * u + v * v);
            unsigned char* p = &px[(size_t(y) * n + x) * 4];
            p[0] = (unsigned char)(255 * (0.5f + u));
            p[1] = (unsigned char)(180 + 70 * v);
            p[2] = 255;
            p[3] = (unsigned char)(255 * std::fmin(std::fmax((0.5f - d) * 6.0f, 0.0f), 1.0f));
        }
    return ideX::ImplDX11_CreateTexture(n, n, px.data());
}

static void BuildUi(ideX::TexturePtr badge) {
    using namespace ideX;
    using namespace ideX::ui;

    Widget* root = GetRoot();

    auto* win = root->Add<Window>("ideX overlay", Vec2{40, 40}, Vec2{340, 360});
    win->glass = true;
    win->closable = false;
    Widget* body = win->Body();
    body->layout.gap = 10.0f;

    body->Add<Label>("Drop-in integration", Label::Role::Large);
    body->Add<Label>("Plain Win32 + D3D11 host + impl backends.", Label::Role::Muted);

    auto* volume = body->Add<Slider>(0.0f, 100.0f, 40.0f);
    volume->layout.width = Length::Fill();
    body->Add<Toggle>("Background blur", true);

    auto* row = body->Add<Widget>();
    row->layout.Row().Gap(8.0f);
    auto* hello = row->Add<Button>("Say hello", ButtonVariant::Primary);
    hello->onClick = [] { std::puts("Hello from ideX!"); };
    row->Add<Button>("Secondary");

    auto* image = body->Add<Image>(std::move(badge));
    image->scale = 2.0f;  // 128 px texture drawn at 64 DIPs

    g_status = body->Add<Label>("", Label::Role::Small);
}

int main(int argc, char** argv) {
    int maxFrames = 0, lossFrame = 0;
    const char* screenshot = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--frames") && i + 1 < argc) maxFrames = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--simulate-device-loss") && i + 1 < argc) lossFrame = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--screenshot") && i + 1 < argc) screenshot = argv[++i];
        else if (!std::strcmp(argv[i], "--warp")) g_warp = true;
    }

    ideX::ImplWin32_EnableDpiAwareness();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    WNDCLASSEXW wc = {sizeof(wc), CS_CLASSDC, WndProc, 0, 0, GetModuleHandleW(nullptr), nullptr, nullptr, nullptr,
                      nullptr, L"ideX drop-in", nullptr};
    ::RegisterClassExW(&wc);
    HWND hwnd = ::CreateWindowW(wc.lpszClassName, L"ideX drop-in (Win32 + DX11)", WS_OVERLAPPEDWINDOW, 100, 100, 1100,
                                720, nullptr, nullptr, wc.hInstance, nullptr);
    if (!CreateDeviceD3D(hwnd)) {
        CleanupDeviceD3D();
        ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return 1;
    }
    ::ShowWindow(hwnd, SW_SHOWDEFAULT);
    ::UpdateWindow(hwnd);

    // 2) Set up ideX: context + platform backend + renderer backend.
    ideX::CreateContext();
    ideX::ImplWin32_Init(hwnd);
    ideX::ImplDX11_Init(g_device, g_context);
    BuildUi(MakeBadgeTexture());

    bool done = false;
    int frame = 0, exitCode = 0;
    float time = 0.0f;
    while (!done) {
        MSG msg;
        while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            ::TranslateMessage(&msg);
            ::DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) done = true;
        }
        if (done) break;

        if (g_resizeWidth != 0 && g_resizeHeight != 0) {
            CleanupRenderTarget();
            g_swapChain->ResizeBuffers(0, g_resizeWidth, g_resizeHeight, DXGI_FORMAT_UNKNOWN, 0);
            g_resizeWidth = g_resizeHeight = 0;
            CreateRenderTarget();
        }

        // 3) Start the ideX frame.
        ideX::ImplDX11_NewFrame();
        ideX::ImplWin32_NewFrame();
        ideX::NewFrame();

        ideX::FrameIO& io = ideX::GetIO();
        time += io.deltaTime;
        char status[128];
        std::snprintf(status, sizeof(status), "wantCaptureMouse: %s   wantCaptureKeyboard: %s",
                      io.wantCaptureMouse ? "yes" : "no", io.wantCaptureKeyboard ? "yes" : "no");
        g_status->text = status;

        // The host's own scene. Here it is a clear color plus a few moving shapes drawn through the
        // background list, so the glass window has something to blur.
        ideX::DrawList& scene = ideX::GetBackgroundDrawList();
        ideX::Vec2 size = io.displaySize;
        for (int i = 0; i < 5; ++i) {
            float a = time * 0.6f + float(i) * 1.256f;
            ideX::Vec2 c{size.x * (0.5f + 0.35f * std::cos(a)), size.y * (0.5f + 0.3f * std::sin(a * 1.3f))};
            ideX::Color col = ideX::HSV{float(i) * 72.0f + time * 20.0f, 0.7f, 1.0f};
            scene.FillCircle(c, 110.0f, ideX::Paint::Radial(c, 110.0f, col, col.WithAlpha(0.0f)));
        }

        // 4) Render: the host draws its frame, then ideX goes on top.
        ideX::Render();
        const float clear[4] = {0.07f, 0.08f, 0.11f, 1.0f};
        g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
        g_context->ClearRenderTargetView(g_rtv, clear);
        ideX::ImplDX11_RenderDrawData(ideX::GetDrawData());

        ++frame;
        const bool last = maxFrames > 0 && frame >= maxFrames;
        if (last && screenshot) std::printf("screenshot %s: %s\n", screenshot, SaveBackBuffer(screenshot) ? "saved" : "FAILED");

        HRESULT hr = g_swapChain->Present(1, 0);  // vsync
        if (frame == lossFrame) {
            std::printf("frame %d: simulating a device loss\n", frame);
            hr = DXGI_ERROR_DEVICE_REMOVED;
        }
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET || ideX::ImplDX11_IsDeviceLost()) {
            if (!RecoverDevice(hwnd)) {
                std::printf("could not recreate the D3D11 device\n");
                exitCode = 2;
                break;
            }
            std::printf("device recreated, rendering continues\n");
        }
        if (last) done = true;
    }

    // 5) Shutdown.
    ideX::ImplDX11_Shutdown();
    ideX::ImplWin32_Shutdown();
    ideX::DestroyContext();

    CleanupDeviceD3D();
    ::DestroyWindow(hwnd);
    ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
    return exitCode;
}
