#pragma once

// ideX renderer backend for Direct3D 11 (ImGui-style). Draws ideX::GetDrawData() on top of whatever
// the host has rendered; the host's D3D11 pipeline state is saved and restored.
//
//     ideX::ImplDX11_Init(device, deviceContext);
//     // every frame:
//     ideX::ImplDX11_NewFrame();
//     ...
//     ideX::Render();
//     ideX::ImplDX11_RenderDrawData(ideX::GetDrawData());   // into the bound render target
//
// Does not need <d3d11.h> in your code.

#include "ideX/Integration.h"
#include "ideX/render/RenderBackend.h"

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11RenderTargetView;
struct ID3D11ShaderResourceView;

namespace ideX {

class Renderer;
namespace dx11 {
class Backend;
}

bool ImplDX11_Init(ID3D11Device* device, ID3D11DeviceContext* deviceContext);
void ImplDX11_Shutdown();
void ImplDX11_NewFrame();
// Renders into `rtv`, or into the render target currently bound to the output merger when null.
// Nothing is cleared: the UI is composited over the existing contents (background blur blurs them).
void ImplDX11_RenderDrawData(const DrawData* drawData, ID3D11RenderTargetView* rtv = nullptr);

// Textures for DrawList::Image / ui::Image: upload pixels (straight alpha) or wrap a host SRV.
TexturePtr ImplDX11_CreateTexture(int width, int height, const void* rgbaPixels);
TexturePtr ImplDX11_WrapTexture(ID3D11ShaderResourceView* srv, int width, int height);

// Advanced access (valid between Init and Shutdown).
dx11::Backend* ImplDX11_GetBackend();
Renderer* ImplDX11_GetRenderer();

} // namespace ideX
