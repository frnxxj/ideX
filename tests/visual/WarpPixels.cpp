#include "ideX/backends/dx11/DX11Backend.h"
#include "ideX/render/Renderer.h"

#include <d3d11.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstdlib>

using namespace ideX;
using Microsoft::WRL::ComPtr;

namespace {
// An analytical reference, not an image blessed from the renderer under test.
// 0 = black clear, 1 = red panel, 2 = white glyph. The two L shapes each advance 16.
int Reference(int x, int y) {
    if (x < 8 || x >= 56 || y < 4 || y >= 28) return 0;
    for (int origin : {12, 28}) {
        const int dx = x - origin, dy = y - 12;
        if (dx >= 0 && dx < 12 && dy >= 0 && dy < 12 && (dx < 4 || dy >= 8)) return 2;
    }
    return 1;
}

int Fail(const char* operation) {
    std::fprintf(stderr, "UI visual regression: %s failed\n", operation);
    return 1;
}
} // namespace

int CheckWarpPixels(const DrawList& ui, int width, int height) {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    dx11::DeviceOptions options;
    options.forceWarp = true;
    if (!dx11::CreateDevice(options, device.GetAddressOf(), context.GetAddressOf())) return Fail("WARP device");
    dx11::Backend backend(device.Get(), context.Get());
    if (!backend.IsValid()) return Fail("D3D11 backend");

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = UINT(width);
    desc.Height = UINT(height);
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> target, staging;
    ComPtr<ID3D11RenderTargetView> view;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, target.GetAddressOf())) ||
        FAILED(device->CreateRenderTargetView(target.Get(), nullptr, view.GetAddressOf()))) return Fail("render target");
    backend.SetRenderTarget(view.Get(), width, height);
    Renderer renderer(backend);
    renderer.Render(ui, width, height, 1.0f, Colors::Black);

    desc.BindFlags = 0;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) return Fail("staging texture");
    context->CopyResource(staging.Get(), target.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return Fail("CPU readback");

    unsigned mismatches = 0;
    for (int y = 0; y < height; ++y) {
        const auto* row = static_cast<const u8*>(mapped.pData) + size_t(y) * mapped.RowPitch;
        for (int x = 0; x < width; ++x) {
            const int k = Reference(x, y);
            // Do not turn AA coverage at glyph and SDF boundaries into platform-specific noise.
            if (Reference(x - 1, y) != k || Reference(x + 1, y) != k ||
                Reference(x, y - 1) != k || Reference(x, y + 1) != k) continue;
            const int expected[4] = {k ? 255 : 0, k == 2 ? 255 : 0, k == 2 ? 255 : 0, 255};
            const u8* p = row + size_t(x) * 4;
            for (int i = 0; i < 4; ++i) {
                if (std::abs(int(p[i]) - expected[i]) <= 4) continue;
                if (++mismatches == 1) std::fprintf(stderr, "(%d,%d) channel %d: expected %d, got %d\n",
                                                     x, y, i, expected[i], int(p[i]));
                break;
            }
        }
    }
    context->Unmap(staging.Get(), 0);
    if (mismatches) std::fprintf(stderr, "%u interior pixels differ from the analytical UI reference\n", mismatches);
    return mismatches ? 1 : 0;
}
