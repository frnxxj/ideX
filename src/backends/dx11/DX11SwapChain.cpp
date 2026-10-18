#include "ideX/backends/dx11/DX11SwapChain.h"

#include <d3d11.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>

namespace ideX::dx11 {

using Microsoft::WRL::ComPtr;

struct SwapChain::Impl {
    ComPtr<ID3D11Device> device;
    ComPtr<IDXGISwapChain2> swapChain;
    ComPtr<ID3D11RenderTargetView> rtv;
    HANDLE waitable = nullptr;
    UINT flags = 0;
    int width = 0, height = 0;
    bool vsync = true;
    bool tearing = false;
    bool occluded = false;

    bool CreateRtv() {
        ComPtr<ID3D11Texture2D> back;
        if (FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(&back)))) return false;
        return SUCCEEDED(device->CreateRenderTargetView(back.Get(), nullptr, &rtv));
    }
};

SwapChain::SwapChain(ID3D11Device* device, const SwapChainDesc& desc) : impl_(std::make_unique<Impl>()) {
    Impl& m = *impl_;
    m.device = device;
    m.vsync = desc.vsync;
    if (!device || !desc.hwnd) return;
    HWND hwnd = desc.hwnd;

    ComPtr<IDXGIDevice> dxgiDevice;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(&dxgiDevice))) || FAILED(dxgiDevice->GetAdapter(&adapter)) ||
        FAILED(adapter->GetParent(IID_PPV_ARGS(&factory))))
        return;

    ComPtr<IDXGIFactory5> factory5;
    if (SUCCEEDED(factory.As(&factory5))) {
        BOOL allow = FALSE;
        if (SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow, sizeof(allow))))
            m.tearing = allow != FALSE;
    }

    RECT rc{};
    GetClientRect(hwnd, &rc);
    m.width = desc.width > 0 ? desc.width : std::max<int>(1, rc.right - rc.left);
    m.height = desc.height > 0 ? desc.height : std::max<int>(1, rc.bottom - rc.top);

    m.flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT | (m.tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u);
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = (UINT)m.width;
    sd.Height = (UINT)m.height;
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = std::max(2u, desc.bufferCount);
    sd.Scaling = DXGI_SCALING_STRETCH;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    sd.Flags = m.flags;

    ComPtr<IDXGISwapChain1> sc1;
    if (FAILED(factory->CreateSwapChainForHwnd(device, hwnd, &sd, nullptr, nullptr, &sc1)) || FAILED(sc1.As(&m.swapChain)))
        return;
    factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
    m.swapChain->SetMaximumFrameLatency(std::max(1u, desc.maxFrameLatency));
    m.waitable = m.swapChain->GetFrameLatencyWaitableObject();
    if (!m.CreateRtv()) m.swapChain.Reset();
}

SwapChain::~SwapChain() {
    if (impl_->waitable) CloseHandle(impl_->waitable);
}

bool SwapChain::IsValid() const { return impl_->swapChain && impl_->rtv; }

bool SwapChain::Resize(int width, int height) {
    Impl& m = *impl_;
    if (!m.swapChain || width <= 0 || height <= 0) return false;
    if (width == m.width && height == m.height) return true;
    // Every reference to the back buffer must be gone, including the pipeline binding.
    ComPtr<ID3D11DeviceContext> ctx;
    m.device->GetImmediateContext(&ctx);
    ctx->OMSetRenderTargets(0, nullptr, nullptr);
    m.rtv.Reset();
    ctx->Flush();
    if (FAILED(m.swapChain->ResizeBuffers(0, (UINT)width, (UINT)height, DXGI_FORMAT_UNKNOWN, m.flags))) return false;
    m.width = width;
    m.height = height;
    return m.CreateRtv();
}

bool SwapChain::WaitForNextFrame(u32 timeoutMs) {
    if (!impl_->waitable) return true;
    return WaitForSingleObjectEx(impl_->waitable, timeoutMs, TRUE) == WAIT_OBJECT_0;
}

void* SwapChain::FrameLatencyWaitable() const { return impl_->waitable; }
ID3D11RenderTargetView* SwapChain::RenderTargetView() const { return impl_->rtv.Get(); }
int SwapChain::Width() const { return impl_->width; }
int SwapChain::Height() const { return impl_->height; }

bool SwapChain::Present() {
    Impl& m = *impl_;
    if (!m.swapChain) return false;
    UINT interval = m.vsync ? 1u : 0u;
    UINT flags = (!m.vsync && m.tearing) ? DXGI_PRESENT_ALLOW_TEARING : 0u;
    HRESULT hr = m.swapChain->Present(interval, flags);
    m.occluded = hr == DXGI_STATUS_OCCLUDED;
    return !(hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET);
}

bool SwapChain::IsOccluded() const { return impl_->occluded; }
void SwapChain::SetVSync(bool on) { impl_->vsync = on; }
bool SwapChain::VSync() const { return impl_->vsync; }
bool SwapChain::TearingSupported() const { return impl_->tearing; }

} // namespace ideX::dx11
