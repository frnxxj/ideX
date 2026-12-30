#include "ideX/impl/ideX_impl_dx12.h"

#include "ideX/backends/dx12/DX12Backend.h"
#include "ideX/render/Renderer.h"

#include <d3d12.h>
#include <wrl/client.h>

#include <memory>
#include <span>

namespace ideX {

namespace {

struct ImplDX12State {
    Microsoft::WRL::ComPtr<ID3D12Device> device;  // for ImplDX12_CreateDeviceObjects() without arguments
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue;
    DXGI_FORMAT rtvFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    std::unique_ptr<dx12::Backend> backend;
    std::unique_ptr<Renderer> renderer;
};

// Distinct name from the DX11 backend's State(): both may end up in one translation unit.
std::unique_ptr<ImplDX12State>& StateDX12() {
    static std::unique_ptr<ImplDX12State> state;
    return state;
}

} // namespace

bool ImplDX12_Init(const ImplDX12_InitInfo& info) {
    auto& state = StateDX12();
    if (state || !info.device || info.numFramesInFlight < 1) return false;
    auto s = std::make_unique<ImplDX12State>();
    s->device = info.device;
    s->queue = info.commandQueue;
    s->rtvFormat = info.rtvFormat;
    dx12::BackendOptions options;
    options.framesInFlight = (u32)info.numFramesInFlight;
    options.srvHeap = info.srvDescriptorHeap;
    options.srvHeapFirst = info.srvDescriptorFirst;
    options.srvHeapCount = info.srvDescriptorCount;
    s->backend = std::make_unique<dx12::Backend>(info.device, info.commandQueue, options);
    if (!s->backend->IsValid()) return false;
    s->renderer = std::make_unique<Renderer>(*s->backend);
    state = std::move(s);
    return true;
}

bool ImplDX12_Init(ID3D12Device* device, int numFramesInFlight, DXGI_FORMAT rtvFormat, ID3D12CommandQueue* commandQueue) {
    ImplDX12_InitInfo info;
    info.device = device;
    info.commandQueue = commandQueue;
    info.numFramesInFlight = numFramesInFlight;
    info.rtvFormat = rtvFormat;
    return ImplDX12_Init(info);
}

void ImplDX12_Shutdown() { StateDX12().reset(); }

void ImplDX12_NewFrame() {
    auto& state = StateDX12();
    IX_ASSERT(state && "ideX: call ideX::ImplDX12_Init() first");
    if (!state) return;
    if (!state->backend->IsValid() && !state->backend->IsDeviceLost()) ImplDX12_CreateDeviceObjects();
    state->backend->BeginFrame();
}

bool ImplDX12_IsDeviceLost() { return StateDX12() && StateDX12()->backend->IsDeviceLost(); }

void ImplDX12_InvalidateDeviceObjects() {
    auto& state = StateDX12();
    if (!state) return;
    state->renderer->InvalidateDeviceObjects();
    state->backend->InvalidateDeviceObjects();
}

bool ImplDX12_CreateDeviceObjects(ID3D12Device* device, ID3D12CommandQueue* commandQueue) {
    auto& state = StateDX12();
    if (!state) return false;
    if (device) {
        state->device = device;
        state->queue = commandQueue;
    }
    state->renderer->InvalidateDeviceObjects();
    return state->backend->CreateDeviceObjects(state->device.Get(), state->queue.Get());
}

bool ImplDX12_CreateDeviceObjects(const ImplDX12_InitInfo& info) {
    auto& state = StateDX12();
    if (!state || !info.device || info.numFramesInFlight < 1) return false;
    state->device = info.device;
    state->queue = info.commandQueue;
    state->rtvFormat = info.rtvFormat;
    dx12::BackendOptions options;
    options.framesInFlight = (u32)info.numFramesInFlight;
    options.srvHeap = info.srvDescriptorHeap;
    options.srvHeapFirst = info.srvDescriptorFirst;
    options.srvHeapCount = info.srvDescriptorCount;
    state->renderer->InvalidateDeviceObjects();
    return state->backend->CreateDeviceObjects(info.device, info.commandQueue, options);
}

void ImplDX12_RenderDrawData(const DrawData* drawData, ID3D12GraphicsCommandList* commandList,
                             ID3D12Resource* renderTarget, unsigned state) {
    auto& s = StateDX12();
    if (!s || !drawData || !drawData->valid || drawData->listCount == 0 || !commandList || !renderTarget) return;
    if (!s->backend->IsValid() || s->backend->IsDeviceLost()) return;

    const D3D12_RESOURCE_DESC desc = renderTarget->GetDesc();
    const int width = int(desc.Width), height = int(desc.Height);
    s->backend->SetCommandList(commandList);
    s->backend->SetRenderTarget(renderTarget, width, height, s->rtvFormat, state);
    s->renderer->Render(std::span<const DrawList* const>(drawData->lists, size_t(drawData->listCount)), width, height,
                        drawData->pixelScale);
}

TexturePtr ImplDX12_CreateTexture(int width, int height, const void* rgbaPixels) {
    auto& state = StateDX12();
    if (!state || width <= 0 || height <= 0) return nullptr;
    TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.format = TextureFormat::RGBA8;
    return state->backend->CreateTexture(desc, rgbaPixels, u32(width) * 4u);
}

TexturePtr ImplDX12_WrapTexture(ID3D12Resource* texture, bool premultiplied) {
    auto& state = StateDX12();
    return state ? state->backend->WrapTexture(texture, TextureFormat::RGBA8, premultiplied) : nullptr;
}

dx12::Backend* ImplDX12_GetBackend() { return StateDX12() ? StateDX12()->backend.get() : nullptr; }
Renderer* ImplDX12_GetRenderer() { return StateDX12() ? StateDX12()->renderer.get() : nullptr; }

} // namespace ideX
