// `--screenshot <file.png>`: renders the last recorded frame into an offscreen target and saves it
// with WIC (used to check the showcase visually without a screen grab).
#include "Showcase.h"

#include "ideX/backends/dx11/DX11Backend.h"
#include "ideX/render/Renderer.h"

#include <windows.h>
#include <d3d11.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <vector>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

using Microsoft::WRL::ComPtr;

namespace demo {
namespace {

bool SavePngBgra(const wchar_t* path, int w, int h, const unsigned char* bgra, UINT pitch, bool transparent) {
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))))
        return false;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(path, GENERIC_WRITE)) ||
        FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)))
        return false;
    std::vector<unsigned char> pixels(size_t(w) * size_t(h) * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const unsigned char* s = bgra + size_t(y) * pitch + size_t(x) * 4;
            unsigned char* d = &pixels[(size_t(y) * size_t(w) + size_t(x)) * 4];
            // DX11 blends premultiplied samples. WIC expects straight BGRA for PNG.
            const unsigned a = transparent ? s[3] : 255;
            for (int c = 0; c < 3; ++c) {
                const unsigned value = a ? (unsigned(s[c]) * 255 + a / 2) / a : 0;
                d[c] = static_cast<unsigned char>(value > 255 ? 255 : value);
            }
            d[3] = static_cast<unsigned char>(a);
        }
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    frame->SetSize((UINT)w, (UINT)h);
    if (FAILED(frame->SetPixelFormat(&fmt)) || fmt != GUID_WICPixelFormat32bppBGRA) return false;
    if (FAILED(frame->WritePixels((UINT)h, (UINT)w * 4, (UINT)pixels.size(), pixels.data()))) return false;
    return SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

} // namespace

bool SaveFrame(ideX::ui::Context& ctx, ideX::dx11::Backend& backend,
               ideX::Renderer& renderer, const char* path, bool transparent) {
    using namespace ideX;
    const float scale = ctx.PixelScale();
    const int w = (int)(ctx.ViewportSize().x * scale + 0.5f), h = (int)(ctx.ViewportSize().y * scale + 0.5f);
    if (w <= 0 || h <= 0) return false;
    ID3D11Device* dev = backend.Device();
    ID3D11DeviceContext* dc = backend.Context();

    D3D11_TEXTURE2D_DESC td{};
    td.Width = (UINT)w;
    td.Height = (UINT)h;
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;  // same as the swap chain
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> tex;
    ComPtr<ID3D11RenderTargetView> rtv;
    if (FAILED(dev->CreateTexture2D(&td, nullptr, &tex)) || FAILED(dev->CreateRenderTargetView(tex.Get(), nullptr, &rtv)))
        return false;

    // The lists still hold the last rendered frame (they are cleared by the next Update()).
    const DrawList* lists[] = {&ctx.BackgroundDrawList(), &ctx.Render(), &ctx.ForegroundDrawList()};
    backend.SetRenderTarget(rtv.Get(), w, h);
    renderer.Render(lists, w, h, scale, transparent ? Colors::Transparent : ctx.GetTheme().background);

    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(dev->CreateTexture2D(&td, nullptr, &staging))) return false;
    dc->CopyResource(staging.Get(), tex.Get());
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(dc->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m))) return false;
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const int n = MultiByteToWideChar(CP_UTF8, 0, path, -1, nullptr, 0);
    std::wstring wpath(size_t(n > 0 ? n : 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath.data(), n);
    bool ok = SavePngBgra(wpath.c_str(), w, h, (const unsigned char*)m.pData, m.RowPitch, transparent);
    if (SUCCEEDED(init)) CoUninitialize();
    dc->Unmap(staging.Get(), 0);
    return ok;
}

bool SaveScreenshot(ideX::Application& app, const char* path) {
    return SaveFrame(app.Context(), static_cast<ideX::dx11::Backend&>(app.Backend()), app.GetRenderer(), path);
}

} // namespace demo
