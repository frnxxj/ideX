#pragma once

// ideX renderer backend for Direct3D 12 (ImGui-style). Records ideX::GetDrawData() into the host's
// command list, on top of whatever the host has rendered into the target.
//
//     ideX::ImplDX12_Init(device, numFramesInFlight, DXGI_FORMAT_R8G8B8A8_UNORM, commandQueue);
//     // every frame (after waiting for the frame's fence, as usual):
//     ideX::ImplDX12_NewFrame();
//     ...
//     ideX::Render();
//     ideX::ImplDX12_RenderDrawData(ideX::GetDrawData(), commandList, backBuffer);   // RENDER_TARGET state
//
// Afterwards the command list has ideX's root signature, pipeline state and descriptor heap bound: set
// your own again before recording more draws. Does not need <d3d12.h> in your code.

#include "ideX/Integration.h"
#include "ideX/render/RenderBackend.h"

#include <dxgiformat.h>  // DXGI_FORMAT only (no <windows.h>)

struct ID3D12Device;
struct ID3D12CommandQueue;
struct ID3D12GraphicsCommandList;
struct ID3D12Resource;
struct ID3D12DescriptorHeap;

namespace ideX {

class Renderer;
namespace dx12 {
class Backend;
}

struct ImplDX12_InitInfo {
    ID3D12Device* device = nullptr;
    // Optional but recommended: the queue the command lists run on. ideX then signals its own fence there
    // and never reuses per-frame memory the GPU still reads. Without it the host's frame fences must
    // guarantee that a frame finished `numFramesInFlight` NewFrame() calls later (and the GPU must be idle
    // at Shutdown / InvalidateDeviceObjects).
    ID3D12CommandQueue* commandQueue = nullptr;
    int numFramesInFlight = 2;
    // Format of the views the host renders the target with (as in ImGui). An _SRGB format of a UNORM /
    // typeless back buffer is fine: ideX writes through a UNORM view (it blends in sRGB space).
    DXGI_FORMAT rtvFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    // Optional: shader-visible descriptors come from this range of the host's CBV_SRV_UAV heap (split
    // between the frames in flight; a few hundred per frame are plenty) instead of from ideX's own heaps.
    ID3D12DescriptorHeap* srvDescriptorHeap = nullptr;
    unsigned srvDescriptorFirst = 0;
    unsigned srvDescriptorCount = 0;
};

bool ImplDX12_Init(const ImplDX12_InitInfo& info);
bool ImplDX12_Init(ID3D12Device* device, int numFramesInFlight, DXGI_FORMAT rtvFormat,
                   ID3D12CommandQueue* commandQueue = nullptr);
void ImplDX12_Shutdown();
// Starts a frame: call once per frame, after the previous frame's command lists were submitted.
void ImplDX12_NewFrame();
// Records the UI into `commandList` (open) for `renderTarget`, which is in `state` (a
// D3D12_RESOURCE_STATES value, RENDER_TARGET by default) and is left in it. Nothing is cleared: the UI is
// composited over the existing contents (background blur blurs them). Texture uploads made since the
// last call are recorded first.
void ImplDX12_RenderDrawData(const DrawData* drawData, ID3D12GraphicsCommandList* commandList,
                             ID3D12Resource* renderTarget, unsigned state = 0x4 /* D3D12_RESOURCE_STATE_RENDER_TARGET */);

// Device loss (TDR, driver update, GPU switch), ImGui naming. ImplDX12_IsDeviceLost() turns true once the
// device was removed or reset (ImplDX12_RenderDrawData then records nothing). Typical recovery:
//
//     ideX::ImplDX12_InvalidateDeviceObjects();          // before releasing the old device
//     ...release the old device / queue / swap chain, create new ones...
//     ideX::ImplDX12_CreateDeviceObjects(newDevice, newQueue);
//
// Without arguments CreateDeviceObjects() rebuilds on the device passed to Init. The ideX context, its
// widgets and every texture made by ImplDX12_CreateTexture survive (re-uploaded from a CPU copy). Wrapped
// resources (ImplDX12_WrapTexture) belong to the host: wrap the new ones again.
bool ImplDX12_IsDeviceLost();
void ImplDX12_InvalidateDeviceObjects();
bool ImplDX12_CreateDeviceObjects(ID3D12Device* device = nullptr, ID3D12CommandQueue* commandQueue = nullptr);
// The same with a new setup (e.g. a descriptor range in the new device's heap).
bool ImplDX12_CreateDeviceObjects(const ImplDX12_InitInfo& info);

// Textures for DrawList::Image / ui::Image. CreateTexture copies RGBA8 pixels with straight alpha (as
// image decoders deliver them); they are stored premultiplied with a full mip chain and uploaded through
// the next RenderDrawData's command list. WrapTexture uses a host texture as it is (it must be in
// PIXEL_SHADER_RESOURCE state when the UI draws it): pass `premultiplied` = true when its contents are
// premultiplied.
TexturePtr ImplDX12_CreateTexture(int width, int height, const void* rgbaPixels);
TexturePtr ImplDX12_WrapTexture(ID3D12Resource* texture, bool premultiplied = false);

// Advanced access (valid between Init and Shutdown).
dx12::Backend* ImplDX12_GetBackend();
Renderer* ImplDX12_GetRenderer();

} // namespace ideX
