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
};

// Creates a D3D11 device (feature level 11_1 or 11_0, BGRA support) and its immediate context.
// On success both out-pointers hold one reference the caller must Release().
bool CreateDevice(const DeviceOptions& options, ID3D11Device** device, ID3D11DeviceContext** context);

struct BackendOptions {
    // Saves and restores the whole D3D11 pipeline state around Execute(), like imgui_impl_dx11.
    // Keep it on when drawing into a host renderer (overlay); a standalone app can turn it off.
    bool preserveState = true;
    // Compile the embedded shaders with debug info (PIX / RenderDoc source stepping).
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
// ===========================================================================
class Backend final : public IRenderBackend {
public:
    Backend(ID3D11Device* device, ID3D11DeviceContext* context, const BackendOptions& options = {});
    ~Backend() override;
    Backend(const Backend&) = delete;
    Backend& operator=(const Backend&) = delete;

    // False when shader compilation or resource creation failed (details go to OutputDebugString).
    bool IsValid() const;

    // Target of the next Execute(). Not AddRef'd: keep it alive until Execute() returns
    // (this lets a swap chain resize its buffers without the backend holding them).
    // `width`/`height` are its size in device pixels.
    void SetRenderTarget(ID3D11RenderTargetView* rtv, int width, int height);

    ID3D11Device* Device() const;
    ID3D11DeviceContext* Context() const;

    // Wraps an existing shader resource view (a host texture) so DrawList::Image can draw it.
    // The view is AddRef'd for the lifetime of the returned texture. Contents must be straight alpha.
    TexturePtr WrapTexture(ID3D11ShaderResourceView* srv, int width, int height,
                           TextureFormat format = TextureFormat::RGBA8);

    struct Stats {
        u32 drawCalls = 0;   // every Draw/DrawIndexed issued, including blur and composite passes
        u32 blurPasses = 0;
        u32 backdrops = 0;
        u32 layers = 0;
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
