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

// Device loss (TDR, driver update, GPU switch), ImGui naming. ImplDX11_IsDeviceLost() turns true once the
// device was removed or reset (ImplDX11_RenderDrawData then draws nothing). Typical recovery:
//
//     ideX::ImplDX11_InvalidateDeviceObjects();           // before releasing the old device
//     ...release the old device / swap chain, create new ones...
//     ideX::ImplDX11_CreateDeviceObjects(newDevice, newContext);
//
// Without arguments CreateDeviceObjects() rebuilds on the device passed to Init (ImplDX11_NewFrame does
// that by itself after an InvalidateDeviceObjects() on a healthy device). The ideX context, its widgets
// and every texture made by ImplDX11_CreateTexture survive (they are re-uploaded from a CPU copy).
// Wrapped views (ImplDX11_WrapTexture) belong to the host: wrap the new ones again.
// Calling ImplDX11_Shutdown() and ImplDX11_Init() with the new device also works, but starts from scratch
// (textures made before Shutdown must be created again).
bool ImplDX11_IsDeviceLost();
void ImplDX11_InvalidateDeviceObjects();
bool ImplDX11_CreateDeviceObjects(ID3D11Device* device = nullptr, ID3D11DeviceContext* deviceContext = nullptr);

// Textures for DrawList::Image / ui::Image. CreateTexture uploads RGBA8 pixels with straight alpha (as
// image decoders deliver them); they are stored premultiplied with a full mip chain. WrapTexture uses a
// host SRV as it is: pass `premultiplied` = true when its contents are premultiplied (recommended,
// straight-alpha views can show dark fringes where transparent texels are black).
TexturePtr ImplDX11_CreateTexture(int width, int height, const void* rgbaPixels);
TexturePtr ImplDX11_WrapTexture(ID3D11ShaderResourceView* srv, int width, int height, bool premultiplied = false);

// Advanced access (valid between Init and Shutdown).
dx11::Backend* ImplDX11_GetBackend();
Renderer* ImplDX11_GetRenderer();

} // namespace ideX
