// ideX drop-in example: a plain Win32 + Direct3D 12 application (written the way an existing game or
// tool would be, after Dear ImGui's example_win32_directx12) with ideX added through the ImGui-style
// backends.
//
// Built only from the drop-in sources (see CMakeLists.txt next to this file), exactly as you would add
// ideX to a Visual Studio project by hand:
//   src/ideX.cpp, src/ideX_freetype.c, src/ideX_harfbuzz.cpp, src/ideX_win32.cpp, src/ideX_dx12.cpp
//   include dirs: include, third_party/freetype/include
//
// Usage: dropin_dx12 [--frames N] [--warp] [--simulate-device-loss N] [--screenshot file.png] [--host-heap]
//   --frames N                quit after N frames (automated runs)
//   --warp                    use the WARP software rasterizer
//   --simulate-device-loss N  at frame N recreate the device as after a real device loss
//   --screenshot file.png     save the last frame (with --frames)
//   --host-heap               give ideX a range of the application's own shader-visible descriptor heap

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wincodec.h>

#include <ideX/ideX.h>
#include <ideX/impl/ideX_impl_dx12.h>
#include <ideX/impl/ideX_impl_win32.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")

// --- Host renderer state (what the existing application already has) -------------------------
static const int kFramesInFlight = 2;
static const int kBackBuffers = 3;

struct FrameContext {
    ID3D12CommandAllocator* allocator = nullptr;
    UINT64 fenceValue = 0;
};

static FrameContext g_frames[kFramesInFlight];
static UINT g_frameIndex = 0;
static ID3D12Device* g_device = nullptr;
static ID3D12CommandQueue* g_queue = nullptr;
static ID3D12GraphicsCommandList* g_list = nullptr;
static ID3D12Fence* g_fence = nullptr;
static HANDLE g_fenceEvent = nullptr;
static UINT64 g_fenceLastSignaled = 0;
static IDXGISwapChain3* g_swapChain = nullptr;
static ID3D12DescriptorHeap* g_rtvHeap = nullptr;
static ID3D12DescriptorHeap* g_srvHeap = nullptr;  // the application's own shader-visible heap (--host-heap)
static ID3D12Resource* g_backBuffers[kBackBuffers] = {};
static D3D12_CPU_DESCRIPTOR_HANDLE g_rtvs[kBackBuffers] = {};
static UINT g_resizeWidth = 0, g_resizeHeight = 0;
static bool g_warp = false;
static bool g_hostHeap = false;

template <class T> static void SafeRelease(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

static void CreateRenderTarget() {
    for (UINT i = 0; i < kBackBuffers; ++i) {
        g_swapChain->GetBuffer(i, IID_PPV_ARGS(&g_backBuffers[i]));
        g_device->CreateRenderTargetView(g_backBuffers[i], nullptr, g_rtvs[i]);
    }
}

static void CleanupRenderTarget() {
    for (auto*& b : g_backBuffers) SafeRelease(b);
}

static void WaitForLastSubmittedFrame() {
    if (!g_fence || g_fence->GetCompletedValue() >= g_fenceLastSignaled) return;
    g_fence->SetEventOnCompletion(g_fenceLastSignaled, g_fenceEvent);
    ::WaitForSingleObject(g_fenceEvent, INFINITE);
}

// Waits until the frame context about to be reused is no longer in flight.
static FrameContext* WaitForNextFrameResources() {
    FrameContext* ctx = &g_frames[g_frameIndex % kFramesInFlight];
    if (ctx->fenceValue != 0 && g_fence->GetCompletedValue() < ctx->fenceValue) {
        g_fence->SetEventOnCompletion(ctx->fenceValue, g_fenceEvent);
        ::WaitForSingleObject(g_fenceEvent, INFINITE);
    }
    ctx->fenceValue = 0;
    return ctx;
}

static bool CreateDeviceD3D(HWND hwnd) {
    IDXGIFactory4* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return false;
    HRESULT hr = E_FAIL;
    if (!g_warp) hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&g_device));
    if (FAILED(hr)) {  // no D3D12 GPU (or --warp): software rasterizer
        IDXGIAdapter* warp = nullptr;
        if (SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))))
            hr = D3D12CreateDevice(warp, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&g_device));
        SafeRelease(warp);
    }
    if (FAILED(hr)) {
        factory->Release();
        return false;
    }

    D3D12_COMMAND_QUEUE_DESC qd = {};
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    D3D12_DESCRIPTOR_HEAP_DESC rtvDesc = {};
    rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvDesc.NumDescriptors = kBackBuffers;
    D3D12_DESCRIPTOR_HEAP_DESC srvDesc = {};
    srvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    srvDesc.NumDescriptors = 1024;
    srvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    bool ok = SUCCEEDED(g_device->CreateCommandQueue(&qd, IID_PPV_ARGS(&g_queue))) &&
              SUCCEEDED(g_device->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(&g_rtvHeap))) &&
              SUCCEEDED(g_device->CreateDescriptorHeap(&srvDesc, IID_PPV_ARGS(&g_srvHeap)));
    for (FrameContext& f : g_frames)
        ok = ok && SUCCEEDED(g_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&f.allocator)));
    ok = ok &&
         SUCCEEDED(g_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_frames[0].allocator, nullptr,
                                               IID_PPV_ARGS(&g_list))) &&
         SUCCEEDED(g_list->Close()) && SUCCEEDED(g_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_fence)));
    if (ok && !g_fenceEvent) g_fenceEvent = ::CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (ok) {
        const UINT rtvSize = g_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        D3D12_CPU_DESCRIPTOR_HANDLE h = g_rtvHeap->GetCPUDescriptorHandleForHeapStart();
        for (auto& rtv : g_rtvs) {
            rtv = h;
            h.ptr += rtvSize;
        }
        DXGI_SWAP_CHAIN_DESC1 sd = {};
        sd.BufferCount = kBackBuffers;
        sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.SampleDesc.Count = 1;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        IDXGISwapChain1* swapChain1 = nullptr;
        ok = SUCCEEDED(factory->CreateSwapChainForHwnd(g_queue, hwnd, &sd, nullptr, nullptr, &swapChain1)) &&
             SUCCEEDED(swapChain1->QueryInterface(IID_PPV_ARGS(&g_swapChain)));
        SafeRelease(swapChain1);
    }
    factory->Release();
    if (ok) CreateRenderTarget();
    return ok && g_fenceEvent;
}

static void CleanupDeviceD3D() {
    WaitForLastSubmittedFrame();
    CleanupRenderTarget();
    SafeRelease(g_swapChain);
    for (FrameContext& f : g_frames) {
        SafeRelease(f.allocator);
        f.fenceValue = 0;
    }
    SafeRelease(g_list);
    SafeRelease(g_rtvHeap);
    SafeRelease(g_srvHeap);
    SafeRelease(g_fence);
    g_fenceLastSignaled = 0;
    SafeRelease(g_queue);
    SafeRelease(g_device);
}

// The ImGui-style backend's setup: own descriptor heaps, or (--host-heap) descriptors 64..1023 of the
// application's heap, so the heap the application binds stays bound.
static ideX::ImplDX12_InitInfo DX12InitInfo() {
    ideX::ImplDX12_InitInfo info;
    info.device = g_device;
    info.commandQueue = g_queue;
    info.numFramesInFlight = kFramesInFlight;
    info.rtvFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    if (g_hostHeap) {
        info.srvDescriptorHeap = g_srvHeap;
        info.srvDescriptorFirst = 64;
        info.srvDescriptorCount = 1024 - 64;
    }
    return info;
}

// Device removed / reset (TDR, driver update, GPU switch): the host recreates its device as usual and
// ideX moves its objects over. The ideX context, the widgets and ImplDX12_CreateTexture textures survive.
static bool RecoverDevice(HWND hwnd) {
    ideX::ImplDX12_InvalidateDeviceObjects();
    CleanupDeviceD3D();
    if (!CreateDeviceD3D(hwnd)) {
        std::printf("CreateDeviceD3D failed\n");
        return false;
    }
    // With --host-heap the descriptor range is in the new heap: pass the whole setup again.
    return g_hostHeap ? ideX::ImplDX12_CreateDeviceObjects(DX12InitInfo())
                      : ideX::ImplDX12_CreateDeviceObjects(g_device, g_queue);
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
static bool SaveBackBuffer(ID3D12Resource* back, const char* path) {
    WaitForLastSubmittedFrame();
    D3D12_RESOURCE_DESC desc = back->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp = {};
    UINT64 total = 0;
    g_device->GetCopyableFootprints(&desc, 0, 1, 0, &fp, nullptr, nullptr, &total);
    D3D12_HEAP_PROPERTIES heap = {};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC bd = {};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = total;
    bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ID3D12Resource* readback = nullptr;
    if (FAILED(g_device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST,
                                                 nullptr, IID_PPV_ARGS(&readback))))
        return false;
    ID3D12CommandAllocator* allocator = g_frames[0].allocator;
    allocator->Reset();
    g_list->Reset(allocator, nullptr);
    D3D12_RESOURCE_BARRIER b = {};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = back;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    g_list->ResourceBarrier(1, &b);
    D3D12_TEXTURE_COPY_LOCATION to = {}, from = {};
    to.pResource = readback;
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint = fp;
    from.pResource = back;
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    g_list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    g_list->ResourceBarrier(1, &b);
    g_list->Close();
    ID3D12CommandList* lists[] = {g_list};
    g_queue->ExecuteCommandLists(1, lists);
    g_queue->Signal(g_fence, ++g_fenceLastSignaled);
    WaitForLastSubmittedFrame();

    const UINT w = (UINT)desc.Width, h = desc.Height;
    std::vector<BYTE> bgra(size_t(w) * h * 4);
    void* mapped = nullptr;
    bool ok = SUCCEEDED(readback->Map(0, nullptr, &mapped));
    if (ok) {
        for (UINT y = 0; y < h; ++y)
            for (UINT x = 0; x < w; ++x) {
                const BYTE* s = (const BYTE*)mapped + fp.Offset + size_t(y) * fp.Footprint.RowPitch + size_t(x) * 4;  // RGBA
                BYTE* d = &bgra[(size_t(y) * w + x) * 4];
                d[0] = s[2], d[1] = s[1], d[2] = s[0], d[3] = 255;
            }
        readback->Unmap(0, nullptr);
    }
    readback->Release();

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
         SUCCEEDED(frame->SetSize(w, h)) && SUCCEEDED(frame->SetPixelFormat(&format)) &&
         SUCCEEDED(frame->WritePixels(h, w * 4, (UINT)bgra.size(), bgra.data())) && SUCCEEDED(frame->Commit()) &&
         SUCCEEDED(encoder->Commit());
    SafeRelease(frame);
    SafeRelease(encoder);
    SafeRelease(stream);
    SafeRelease(factory);
    return ok;
}

// --- The UI, built once with the retained widget API ------------------------------------------
static ideX::ui::Label* g_status = nullptr;

// A host-provided image (straight alpha, soft transparent edge) uploaded through ImplDX12_CreateTexture.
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
    return ideX::ImplDX12_CreateTexture(n, n, px.data());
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
    body->Add<Label>("Plain Win32 + D3D12 host + impl backends.", Label::Role::Muted);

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
        else if (!std::strcmp(argv[i], "--host-heap")) g_hostHeap = true;
    }

    ideX::ImplWin32_EnableDpiAwareness();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    WNDCLASSEXW wc = {sizeof(wc), CS_CLASSDC, WndProc, 0, 0, GetModuleHandleW(nullptr), nullptr, nullptr, nullptr,
                      nullptr, L"ideX drop-in DX12", nullptr};
    ::RegisterClassExW(&wc);
    HWND hwnd = ::CreateWindowW(wc.lpszClassName, L"ideX drop-in (Win32 + DX12)", WS_OVERLAPPEDWINDOW, 100, 100, 1100,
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
    if (!ideX::ImplDX12_Init(DX12InitInfo())) {
        std::printf("ImplDX12_Init failed\n");
        return 1;
    }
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
            WaitForLastSubmittedFrame();
            CleanupRenderTarget();
            g_swapChain->ResizeBuffers(0, g_resizeWidth, g_resizeHeight, DXGI_FORMAT_UNKNOWN, 0);
            g_resizeWidth = g_resizeHeight = 0;
            CreateRenderTarget();
        }

        // 3) Start the ideX frame (after the frame context is free again).
        FrameContext* frameCtx = WaitForNextFrameResources();
        ideX::ImplDX12_NewFrame();
        ideX::ImplWin32_NewFrame();
        ideX::NewFrame();

        ideX::FrameIO& io = ideX::GetIO();
        time += io.deltaTime;
        char status[128];
        std::snprintf(status, sizeof(status), "wantCaptureMouse: %s   wantCaptureKeyboard: %s",
                      io.wantCaptureMouse ? "yes" : "no", io.wantCaptureKeyboard ? "yes" : "no");
        g_status->text = status;

        // The host's own scene: a clear color plus a few moving shapes drawn through the background list,
        // so the glass window has something to blur.
        ideX::DrawList& scene = ideX::GetBackgroundDrawList();
        ideX::Vec2 size = io.displaySize;
        for (int i = 0; i < 5; ++i) {
            float a = time * 0.6f + float(i) * 1.256f;
            ideX::Vec2 c{size.x * (0.5f + 0.35f * std::cos(a)), size.y * (0.5f + 0.3f * std::sin(a * 1.3f))};
            ideX::Color col = ideX::HSV{float(i) * 72.0f + time * 20.0f, 0.7f, 1.0f};
            scene.FillCircle(c, 110.0f, ideX::Paint::Radial(c, 110.0f, col, col.WithAlpha(0.0f)));
        }

        // 4) Render: the host records its frame, then ideX goes on top in the same command list.
        ideX::Render();
        const UINT backIndex = g_swapChain->GetCurrentBackBufferIndex();
        ID3D12Resource* back = g_backBuffers[backIndex];
        frameCtx->allocator->Reset();
        g_list->Reset(frameCtx->allocator, nullptr);
        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = back;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        g_list->ResourceBarrier(1, &barrier);
        const float clear[4] = {0.07f, 0.08f, 0.11f, 1.0f};
        g_list->ClearRenderTargetView(g_rtvs[backIndex], clear, 0, nullptr);
        if (g_hostHeap) g_list->SetDescriptorHeaps(1, &g_srvHeap);  // what an application with its own heap does
        ideX::ImplDX12_RenderDrawData(ideX::GetDrawData(), g_list, back, D3D12_RESOURCE_STATE_RENDER_TARGET);
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        g_list->ResourceBarrier(1, &barrier);
        g_list->Close();
        ID3D12CommandList* lists[] = {g_list};
        g_queue->ExecuteCommandLists(1, lists);

        ++frame;
        const bool last = maxFrames > 0 && frame >= maxFrames;
        HRESULT hr = g_swapChain->Present(1, 0);  // vsync
        g_queue->Signal(g_fence, ++g_fenceLastSignaled);
        frameCtx->fenceValue = g_fenceLastSignaled;
        ++g_frameIndex;
        if (last && screenshot) {  // the frame just presented is the previous back buffer
            std::printf("screenshot %s: %s\n", screenshot, SaveBackBuffer(back, screenshot) ? "saved" : "FAILED");
        }

        if (frame == lossFrame) {
            std::printf("frame %d: simulating a device loss\n", frame);
            hr = DXGI_ERROR_DEVICE_REMOVED;
        }
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET || ideX::ImplDX12_IsDeviceLost()) {
            if (!RecoverDevice(hwnd)) {
                std::printf("could not recreate the D3D12 device\n");
                exitCode = 2;
                break;
            }
            std::printf("device recreated, rendering continues\n");
        }
        if (last) done = true;
    }

    // 5) Shutdown.
    WaitForLastSubmittedFrame();
    ideX::ImplDX12_Shutdown();
    ideX::ImplWin32_Shutdown();
    ideX::DestroyContext();

    CleanupDeviceD3D();
    if (g_fenceEvent) ::CloseHandle(g_fenceEvent);
    ::DestroyWindow(hwnd);
    ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
    return exitCode;
}
