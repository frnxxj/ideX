#pragma once

#include "ideX/render/RenderBackend.h"

#include <dxgiformat.h>  // DXGI_FORMAT only (no <windows.h>)

#include <memory>

// Forward declarations keep <d3d12.h> / <windows.h> out of user code.
struct ID3D12Device;
struct ID3D12CommandQueue;
struct ID3D12GraphicsCommandList;
struct ID3D12Resource;
struct ID3D12DescriptorHeap;

namespace ideX::dx12 {

// D3D12_RESOURCE_STATES values used by the API below (the enum lives in <d3d12.h>).
constexpr u32 kStateRenderTarget = 0x4;         // D3D12_RESOURCE_STATE_RENDER_TARGET
constexpr u32 kStatePixelShaderResource = 0x80; // D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
constexpr u32 kStatePresent = 0;                // D3D12_RESOURCE_STATE_PRESENT (= COMMON)

struct DeviceOptions {
    bool debugLayer = false;  // ID3D12Debug::EnableDebugLayer (process-wide); silently dropped when missing
    bool allowWarp = true;    // fall back to the WARP software rasterizer when no hardware device exists
    bool forceWarp = false;   // always use WARP (deterministic output for reference-image tests, CI without a GPU)
};

// Creates a D3D12 device (feature level 11_0 or higher) on the default hardware adapter, or on WARP.
// On success `device` holds one reference the caller must Release().
bool CreateDevice(const DeviceOptions& options, ID3D12Device** device);

struct BackendOptions {
    // Frames the CPU may record ahead of the GPU. Per-frame memory (upload ring, shader-visible
    // descriptors, objects waiting to be released) is rotated over this many slots by BeginFrame().
    u32 framesInFlight = 2;
    // Optional: the backend allocates its shader-visible descriptors from this range of the host's
    // CBV_SRV_UAV heap (`srvHeapCount` descriptors from index `srvHeapFirst`, split evenly between the frames
    // in flight) instead of from heaps of its own. Use it when the host must keep its heap bound.
    ID3D12DescriptorHeap* srvHeap = nullptr;
    u32 srvHeapFirst = 0;
    u32 srvHeapCount = 0;
    // Compile the embedded HLSL at runtime with debug info (PIX source stepping) instead of using the
    // bytecode precompiled at build time. Loads d3dcompiler_47.dll on demand (falls back to the
    // precompiled shaders when it is missing).
    bool debugShaders = false;
};

// ===========================================================================
// Direct3D 12 implementation of IRenderBackend.
//
// The backend never owns the device, the queue or the render target, and it records into a command
// list the host provides (standalone and overlay use are the same). Typical frame:
//
//     backend.BeginFrame();                                   // after the previous frame was submitted
//     backend.SetCommandList(commandList);                    // open, any allocator
//     backend.SetRenderTarget(backBuffer, w, h, DXGI_FORMAT_R8G8B8A8_UNORM);
//     renderer.Render(lists, w, h, dpiScale, std::nullopt);   // Execute(): records into commandList
//     ...close commandList, ExecuteCommandLists, Present...
//
// Synchronization: per-frame memory is reused `framesInFlight` BeginFrame() calls later. With a queue
// passed to the constructor the backend signals its own fence there in BeginFrame() and waits (rarely: the
// host normally waits for its own frame fence first) before reusing a slot. Without a queue the host must
// guarantee that the GPU finished the frame recorded `framesInFlight` BeginFrame() calls ago (the usual
// per-frame fence wait), and must be idle when the backend is destroyed or InvalidateDeviceObjects() runs.
//
// Execute() leaves the command list with the backend's root signature, pipeline state, descriptor heap,
// viewport, scissor rect and render target bound; set your own again before drawing more. The render
// target is returned to the state given to SetRenderTarget().
//
// Textures: CreateTexture() / UpdateTexture() copy the pixels; the GPU copies are recorded at the start
// of the next Execute() into its command list (no extra queue or command list needed). Their pixels are
// given with straight alpha; RGBA8 textures are stored premultiplied, and non-dynamic RGBA8 textures
// (images) get a full mip chain (built on the CPU). NativeHandle() is the ID3D12Resource*.
//
// Device loss: once a D3D call reports DXGI_ERROR_DEVICE_REMOVED / RESET, IsDeviceLost() turns true and
// Execute() records nothing. Recover with
//
//     renderer.InvalidateDeviceObjects();     // font atlas + gradient LUT are re-uploaded later
//     backend.InvalidateDeviceObjects();      // drops everything that lives on the old device
//     ...release the old device, create a new one (queue, swap chain, ...)...
//     backend.CreateDeviceObjects(newDevice, newQueue);
//
// Static textures keep a CPU copy by default and restore themselves. Dynamic textures and textures
// with keepCpuCopy=false must be re-uploaded by their owner. Partial updates without a retained CPU
// copy use only mip zero until the next complete upload. Hosts must re-wrap their own resources.
// ===========================================================================
class Backend final : public IRenderBackend {
public:
    // `queue` is optional (see Synchronization above); it must be the queue the command lists run on.
    Backend(ID3D12Device* device, ID3D12CommandQueue* queue, const BackendOptions& options = {});
    ~Backend() override;
    Backend(const Backend&) = delete;
    Backend& operator=(const Backend&) = delete;

    // False when shader or resource creation failed (details go to OutputDebugString), and between
    // InvalidateDeviceObjects() and a successful CreateDeviceObjects().
    bool IsValid() const;

    // Starts a new frame: rotates the per-frame memory (waits only when the GPU is `framesInFlight`
    // frames behind). Call once per frame, after the previous frame's command lists were submitted.
    // Several Execute() calls may share one frame.
    void BeginFrame();

    // Command list the next Execute() records into (open; not AddRef'd).
    void SetCommandList(ID3D12GraphicsCommandList* commandList);
    // Target of the next Execute() (not AddRef'd; subresource 0). `viewFormat` is the format the host
    // renders it with, e.g. DXGI_FORMAT_R8G8B8A8_UNORM_SRGB for an sRGB view of a UNORM back buffer
    // (DXGI_FORMAT_UNKNOWN: the resource's format; required for typeless resources). `state` is the
    // D3D12_RESOURCE_STATES the resource is in when the commands run; it is left in that state.
    // `width`/`height` are the frame size in device pixels (0: the resource's size).
    void SetRenderTarget(ID3D12Resource* target, int width, int height, DXGI_FORMAT viewFormat = DXGI_FORMAT_UNKNOWN,
                         u32 state = kStateRenderTarget);

    // True once the device was removed or reset (checked on every Execute and after failed D3D calls).
    bool IsDeviceLost() const;
    // ID3D12Device::GetDeviceRemovedReason() of the current device (S_OK while it works); an HRESULT.
    long DeviceRemovedReason() const;
    // Releases every object the backend created on its device (pipelines, heaps, buffers, pooled render
    // targets, the GPU copies of its textures) and its references to the device and queue, so the host can
    // release a lost device completely. With a queue it first waits for the GPU (skipped when lost).
    void InvalidateDeviceObjects();
    // Recreates the device objects on `device` / `queue`. With a null `device` the current device and
    // queue are kept (a plain rebuild; fails after InvalidateDeviceObjects). Returns IsValid().
    bool CreateDeviceObjects(ID3D12Device* device, ID3D12CommandQueue* queue = nullptr);
    // The same with new options (e.g. a descriptor range in the new device's heap).
    bool CreateDeviceObjects(ID3D12Device* device, ID3D12CommandQueue* queue, const BackendOptions& options);

    ID3D12Device* Device() const;
    ID3D12CommandQueue* Queue() const;

    // Wraps a host texture (2D, single-sampled) so DrawList::Image can draw it. AddRef'd until the
    // texture is destroyed or the device objects are invalidated. It must be in
    // D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE whenever an Execute() that draws it runs on the GPU.
    // `premultiplied`: see dx11::Backend::WrapTexture. All of its mip levels are used.
    TexturePtr WrapTexture(ID3D12Resource* resource, TextureFormat format = TextureFormat::RGBA8,
                           bool premultiplied = false);

    struct Stats {
        u32 drawCalls = 0;   // every Draw/DrawIndexed recorded, including blur and composite passes
        u32 blurPasses = 0;
        u32 backdrops = 0;
        u32 layers = 0;
        u64 layerTextureBytes = 0;  // memory of the pooled layer render targets after the frame
        u32 uploads = 0;            // texture regions copied at the start of the frame
    };
    // Statistics of the last Execute().
    const Stats& LastStats() const;

    // IRenderBackend
    const char* Name() const override { return "Direct3D 12"; }
    TexturePtr CreateTexture(const TextureDesc& desc, const void* pixels, u32 rowPitch) override;
    void UpdateTexture(ITexture* texture, int x, int y, int w, int h, const void* pixels, u32 rowPitch) override;
    void Execute(const RenderFrame& frame) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ideX::dx12
