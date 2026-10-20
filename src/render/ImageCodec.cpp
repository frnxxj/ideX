// Image decoding: ImageData::FromMemory through the Windows Imaging Component (WIC).
// Includes <windows.h>: it is the last file of the drop-in unity build (src/ideX.cpp) so its macros
// cannot reach the rest of the library.
#include "ideX/render/Texture.h"

#include <cstdio>
#include <cstring>

#if defined(_WIN32)

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>

#if defined(_MSC_VER)
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#endif

namespace ideX {

namespace {

using Microsoft::WRL::ComPtr;

// COM on the calling thread for the duration of a decode. A thread that already initialised COM
// (in either apartment model) keeps its setting; WIC works in both.
class ComScope {
public:
    ComScope() : owns_(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {}
    ~ComScope() {
        if (owns_) CoUninitialize();
    }
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;

private:
    bool owns_;
};

ImageData Fail(std::string* error, const char* what, HRESULT hr) {
    if (error) {
        char buf[160];
        if (hr == WINCODEC_ERR_COMPONENTNOTFOUND || hr == WINCODEC_ERR_UNKNOWNIMAGEFORMAT)
            std::snprintf(buf, sizeof(buf), "unsupported or unknown image format");
        else
            std::snprintf(buf, sizeof(buf), "%s failed (HRESULT 0x%08X)", what, unsigned(hr));
        *error = buf;
    }
    return {};
}

// EXIF orientation (1..8, 1 = upright) of a frame, from the photo metadata of JPEG / TIFF / HEIF.
int ReadOrientation(IWICBitmapFrameDecode* frame) {
    ComPtr<IWICMetadataQueryReader> query;
    if (FAILED(frame->GetMetadataQueryReader(&query))) return 1;
    static const wchar_t* const kPaths[] = {L"System.Photo.Orientation", L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}"};
    for (const wchar_t* path : kPaths) {
        PROPVARIANT v;
        PropVariantInit(&v);
        int orientation = 0;
        if (SUCCEEDED(query->GetMetadataByName(path, &v)) && v.vt == VT_UI2) orientation = v.uiVal;
        PropVariantClear(&v);
        if (orientation >= 1 && orientation <= 8) return orientation;
    }
    return 1;
}

} // namespace

// Turns the stored pixels upright for an EXIF orientation (2..8 mirror and / or rotate; 5..8 swap the sides).
void ApplyImageOrientation(ImageData& image, int orientation) {
    if (orientation < 2 || orientation > 8 || image.Empty()) return;
    const int w = image.width, h = image.height;
    const bool swap = orientation >= 5;
    const int dw = swap ? h : w;
    std::vector<u8> out(image.pixels.size());
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int dx = x, dy = y;
            switch (orientation) {
            case 2: dx = w - 1 - x; break;                      // mirrored
            case 3: dx = w - 1 - x; dy = h - 1 - y; break;      // rotated 180
            case 4: dy = h - 1 - y; break;                      // flipped
            case 5: dx = y; dy = x; break;                      // transposed
            case 6: dx = h - 1 - y; dy = x; break;              // needs 90 clockwise
            case 7: dx = h - 1 - y; dy = w - 1 - x; break;      // transversed
            case 8: dx = y; dy = w - 1 - x; break;              // needs 90 counter-clockwise
            default: break;
            }
            std::memcpy(&out[(size_t(dy) * dw + dx) * 4], &image.pixels[(size_t(y) * w + x) * 4], 4);
        }
    }
    image.pixels.swap(out);
    if (swap) {
        image.width = h;
        image.height = w;
    }
}

ImageData ImageData::FromMemory(const void* data, size_t size, const ImageDecodeOptions& options, std::string* error) {
    ImageData out;
    if (!data || size == 0) {
        if (error) *error = "no data";
        return out;
    }
    if (size > 0xFFFFFFFFull) {
        if (error) *error = "encoded image larger than 4 GB";
        return out;
    }
    ComScope com;
    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return Fail(error, "creating the WIC factory", hr);

    ComPtr<IWICStream> stream;
    hr = factory->CreateStream(&stream);
    if (SUCCEEDED(hr)) hr = stream->InitializeFromMemory(static_cast<BYTE*>(const_cast<void*>(data)), DWORD(size));
    if (FAILED(hr)) return Fail(error, "creating a stream", hr);

    ComPtr<IWICBitmapDecoder> decoder;
    hr = factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr)) return Fail(error, "reading the image format", hr);
    ComPtr<IWICBitmapFrameDecode> frame;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr)) return Fail(error, "decoding the first frame", hr);

    UINT w = 0, h = 0;
    hr = frame->GetSize(&w, &h);
    if (FAILED(hr) || w == 0 || h == 0) return Fail(error, "reading the image size", FAILED(hr) ? hr : E_FAIL);

    // Optional downscale, done in premultiplied alpha so transparent texels do not bleed dark edges.
    ComPtr<IWICBitmapSource> source = frame;
    if (options.maxSize > 0 && (w > UINT(options.maxSize) || h > UINT(options.maxSize))) {
        const double k = double(options.maxSize) / double(w > h ? w : h);
        UINT sw = UINT(double(w) * k + 0.5), sh = UINT(double(h) * k + 0.5);
        sw = sw ? sw : 1u;
        sh = sh ? sh : 1u;
        ComPtr<IWICFormatConverter> premultiplied;
        ComPtr<IWICBitmapScaler> scaler;
        hr = factory->CreateFormatConverter(&premultiplied);
        if (SUCCEEDED(hr))
            hr = premultiplied->Initialize(frame.Get(), GUID_WICPixelFormat32bppPRGBA, WICBitmapDitherTypeNone, nullptr,
                                           0.0, WICBitmapPaletteTypeCustom);
        if (SUCCEEDED(hr)) hr = factory->CreateBitmapScaler(&scaler);
        if (SUCCEEDED(hr)) {
            hr = scaler->Initialize(premultiplied.Get(), sw, sh, WICBitmapInterpolationModeHighQualityCubic);
            if (FAILED(hr)) hr = scaler->Initialize(premultiplied.Get(), sw, sh, WICBitmapInterpolationModeFant);
        }
        if (FAILED(hr)) return Fail(error, "scaling the image", hr);
        source = scaler;
        w = sw;
        h = sh;
    }

    const unsigned long long bytes = 4ull * w * h;
    if (bytes > 0x7FFFFFFFull) {
        if (error) *error = "image too large (" + std::to_string(w) + "x" + std::to_string(h) + "), use maxSize";
        return out;
    }
    ComPtr<IWICFormatConverter> converter;
    hr = factory->CreateFormatConverter(&converter);
    if (SUCCEEDED(hr))
        hr = converter->Initialize(source.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                   WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) return Fail(error, "converting to RGBA", hr);

    out.pixels.resize(size_t(bytes));
    hr = converter->CopyPixels(nullptr, w * 4u, UINT(bytes), out.pixels.data());
    if (FAILED(hr)) return Fail(error, "decoding the pixels", hr);
    out.width = int(w);
    out.height = int(h);
    if (options.applyOrientation) ApplyImageOrientation(out, ReadOrientation(frame.Get()));
    return out;
}

} // namespace ideX

#else // !_WIN32

namespace ideX {

void ApplyImageOrientation(ImageData&, int) {}

ImageData ImageData::FromMemory(const void*, size_t, const ImageDecodeOptions&, std::string* error) {
    if (error) *error = "no image decoder on this platform yet (decode yourself and use ImageData::FromPixels)";
    return {};
}

} // namespace ideX

#endif
