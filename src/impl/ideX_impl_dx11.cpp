#include "ideX/impl/ideX_impl_dx11.h"

#include "ideX/backends/dx11/DX11Backend.h"
#include "ideX/render/Renderer.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <memory>
#include <span>

using Microsoft::WRL::ComPtr;

namespace ideX {

namespace {

struct ImplDX11State {
    ComPtr<ID3D11Device> device;  // for ImplDX11_CreateDeviceObjects() without arguments
    ComPtr<ID3D11DeviceContext> context;
    std::unique_ptr<dx11::Backend> backend;
    std::unique_ptr<Renderer> renderer;
};

std::unique_ptr<ImplDX11State>& State() {
    static std::unique_ptr<ImplDX11State> state;
    return state;
}

} // namespace

bool ImplDX11_Init(ID3D11Device* device, ID3D11DeviceContext* deviceContext) {
    auto& state = State();
    if (state || !device || !deviceContext) return false;
    auto s = std::make_unique<ImplDX11State>();
    s->device = device;
    s->context = deviceContext;
    s->backend = std::make_unique<dx11::Backend>(device, deviceContext);  // preserves the host's state
    if (!s->backend->IsValid()) return false;
    s->renderer = std::make_unique<Renderer>(*s->backend);
    state = std::move(s);
    return true;
}

void ImplDX11_Shutdown() { State().reset(); }

void ImplDX11_NewFrame() {
    auto& state = State();
    IX_ASSERT(state && "ideX: call ideX::ImplDX11_Init() first");
    if (state && !state->backend->IsValid() && !state->backend->IsDeviceLost()) ImplDX11_CreateDeviceObjects();
}

bool ImplDX11_IsDeviceLost() { return State() && State()->backend->IsDeviceLost(); }

void ImplDX11_InvalidateDeviceObjects() {
    auto& state = State();
    if (!state) return;
    state->renderer->InvalidateDeviceObjects();
    state->backend->InvalidateDeviceObjects();
}

bool ImplDX11_CreateDeviceObjects(ID3D11Device* device, ID3D11DeviceContext* deviceContext) {
    auto& state = State();
    if (!state || (device && !deviceContext)) return false;
    if (device) {
        state->device = device;
        state->context = deviceContext;
    }
    state->renderer->InvalidateDeviceObjects();
    return state->backend->CreateDeviceObjects(state->device.Get(), state->context.Get());
}

void ImplDX11_RenderDrawData(const DrawData* drawData, ID3D11RenderTargetView* rtv) {
    auto& state = State();
    if (!state || !drawData || !drawData->valid || drawData->listCount == 0) return;
    if (!state->backend->IsValid() || state->backend->IsDeviceLost()) return;

    ComPtr<ID3D11RenderTargetView> bound;
    if (!rtv) {
        state->backend->Context()->OMGetRenderTargets(1, bound.GetAddressOf(), nullptr);
        rtv = bound.Get();
        if (!rtv) return;
    }

    // Target size in device pixels, from the view's mip level.
    ComPtr<ID3D11Resource> resource;
    rtv->GetResource(resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(resource.As(&texture))) return;
    D3D11_TEXTURE2D_DESC td{};
    texture->GetDesc(&td);
    D3D11_RENDER_TARGET_VIEW_DESC vd{};
    rtv->GetDesc(&vd);
    UINT mip = (vd.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D) ? vd.Texture2D.MipSlice : 0;
    int width = int(std::max(1u, td.Width >> mip));
    int height = int(std::max(1u, td.Height >> mip));

    state->backend->SetRenderTarget(rtv, width, height);
    state->renderer->Render(std::span<const DrawList* const>(drawData->lists, size_t(drawData->listCount)), width,
                            height, drawData->pixelScale);
}

TexturePtr ImplDX11_CreateTexture(int width, int height, const void* rgbaPixels) {
    auto& state = State();
    if (!state || width <= 0 || height <= 0) return nullptr;
    TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.format = TextureFormat::RGBA8;
    return state->backend->CreateTexture(desc, rgbaPixels, u32(width) * 4u);
}

TexturePtr ImplDX11_WrapTexture(ID3D11ShaderResourceView* srv, int width, int height, bool premultiplied) {
    auto& state = State();
    return state ? state->backend->WrapTexture(srv, width, height, TextureFormat::RGBA8, premultiplied) : nullptr;
}

dx11::Backend* ImplDX11_GetBackend() { return State() ? State()->backend.get() : nullptr; }
Renderer* ImplDX11_GetRenderer() { return State() ? State()->renderer.get() : nullptr; }

} // namespace ideX
