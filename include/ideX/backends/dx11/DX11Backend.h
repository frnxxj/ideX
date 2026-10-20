#pragma once

#include "ideX/render/RenderBackend.h"

#include <memory>

// Forward declarations keep <d3d11.h> / <windows.h> out of user code.
struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11RenderTargetView;
struct ID3D11ShaderResourceView;

namespace ideX::dx11 {

struct DeviceOptions {
    bool debugLayer = false;  // D3D11_CREATE_DEVICE_DEBUG; silently dropped when the SDK layers are missing
    bool allowWarp = true;    // fall back to the WARP software rasterizer when no hardware device exists
    bool forceWarp = false;   // always use WARP (deterministic output for reference-image tests, CI without a GPU)
};

// Creates a D3D11 device (feature level 11_1 or 11_0, BGRA support) and its immediate context.
// On success both out-pointers hold one reference the caller must Release().
bool CreateDevice(const DeviceOptions& options, ID3D11Device** device, ID3D11DeviceContext** context);

struct BackendOptions {
    // Saves and restores the whole D3D11 pipeline state around Execute(), like imgui_impl_dx11.
    // Keep it on when drawing into a host renderer (overlay); a standalone app can turn it off.
    bool preserveState = true;
    // Compile the embedded HLSL at runtime with debug info (PIX / RenderDoc source stepping) instead of
    // using the bytecode precompiled at build time. Loads d3dcompiler_47.dll on demand (falls back to the
    // precompiled shaders when it is missing); nothing else needs that DLL.
    bool debugShaders = false;
};

// ===========================================================================
// Direct3D 11 implementation of IRenderBackend.
//
// Standalone and embedded use are the same class: the backend never owns the device or the
// render target. Typical overlay use:
//
//     dx11::Backend backend(hostDevice, hostContext);          // state is preserved by default
//     ...each frame, after the host has drawn:
//     backend.SetRenderTarget(hostBackBufferRtv, width, height);
//     renderer.Render(lists, width, height, dpiScale, std::nullopt);  // no clear: draw on top
//
// Textures returned by CreateTexture() expose their ID3D11ShaderResourceView* as NativeHandle().
// Their pixels are given with straight alpha; RGBA8 textures are stored premultiplied, and non-dynamic
// RGBA8 textures (images) get a full mip chain.
//
// Device loss (TDR, driver update, GPU switch): once a D3D call reports DXGI_ERROR_DEVICE_REMOVED /
// DXGI_ERROR_DEVICE_RESET, IsDeviceLost() turns true and Execute() draws nothing. Recover with
//
//     renderer.InvalidateDeviceObjects();          // font atlas + gradient LUT are re-uploaded later
//     backend.InvalidateDeviceObjects();           // drops everything that lives on the old device
//     ...release the old device, create a new one (and the swap chain)...
//     backend.CreateDeviceObjects(newDevice, newContext);
//
// The Renderer and every TexturePtr stay valid: textures made by CreateTexture() keep a CPU copy and
// are recreated on their next use (dynamic ones come back cleared; their owner re-uploads them).
// Views passed to WrapTexture() belong to the host, which must wrap its new views again.
// ===========================================================================
class Backend final : public IRenderBackend {
public:
    Backend(ID3D11Device* device, ID3D11DeviceContext* context, const BackendOptions& options = {});
    ~Backend() override;
    Backend(const Backend&) = delete;
    Backend& operator=(const Backend&) = delete;

    // False when shader compilation or resource creation failed (details go to OutputDebugString),
    // and between InvalidateDeviceObjects() and a successful CreateDeviceObjects().
    bool IsValid() const;

    // True once the device was removed or reset (checked on every Execute and after failed D3D calls).
    bool IsDeviceLost() const;
    // ID3D11Device::GetDeviceRemovedReason() of the current device (S_OK while it works); an HRESULT.
    long DeviceRemovedReason() const;
    // Releases every object the backend created on its device (shaders, states, buffers, pooled render
    // targets, the GPU copies of its textures) and its references to the device and context, so the
    // host can release a lost device completely. Device() is null until CreateDeviceObjects().
    void InvalidateDeviceObjects();
    // Recreates the device objects on `device` / `context` (null context: the device's immediate one).
    // With a null `device` the current device is kept (a plain rebuild; fails after InvalidateDeviceObjects).
    // Invalidates first if that was not done. Returns IsValid().
    bool CreateDeviceObjects(ID3D11Device* device, ID3D11DeviceContext* context = nullptr);

    // Target of the next Execute(). Not AddRef'd: keep it alive until Execute() returns
    // (this lets a swap chain resize its buffers without the backend holding them).
    // `width`/`height` are its size in device pixels.
    void SetRenderTarget(ID3D11RenderTargetView* rtv, int width, int height);

    ID3D11Device* Device() const;
    ID3D11DeviceContext* Context() const;

    // Wraps an existing shader resource view (a host texture) so DrawList::Image can draw it.
    // The view is AddRef'd until the texture is destroyed or the backend's device objects are invalidated
    // (after a device loss the texture draws nothing: wrap the host's new view).
    // `premultiplied`: the view holds premultiplied alpha (recommended: filtering is then correct at
    // transparent edges). Straight-alpha views are premultiplied after filtering, which can leave dark
    // fringes where transparent texels are black. The view's own mip levels are used.
    TexturePtr WrapTexture(ID3D11ShaderResourceView* srv, int width, int height,
                           TextureFormat format = TextureFormat::RGBA8, bool premultiplied = false);

    struct Stats {
        u32 drawCalls = 0;   // every Draw/DrawIndexed issued, including blur and composite passes
        u32 blurPasses = 0;
        u32 backdrops = 0;
        u32 layers = 0;
        u64 layerTextureBytes = 0;  // memory of the pooled layer render targets after the frame
    };
    // Statistics of the last Execute().
    const Stats& LastStats() const;

    // IRenderBackend
    const char* Name() const override { return "Direct3D 11"; }
    TexturePtr CreateTexture(const TextureDesc& desc, const void* pixels, u32 rowPitch) override;
    void UpdateTexture(ITexture* texture, int x, int y, int w, int h, const void* pixels, u32 rowPitch) override;
    void Execute(const RenderFrame& frame) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ideX::dx11
