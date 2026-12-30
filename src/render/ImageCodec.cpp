// Image decoding: ImageData::FromMemory / FromFile through the Windows Imaging Component (WIC).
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

// CPU-only helper defined in Texture.cpp (also available on non-Windows).
void ApplyImageOrientation(ImageData& image, int orientation);

namespace {

using Microsoft::WRL::ComPtr;

// COM on the calling thread for the duration of a decode. A thread that already initialised COM
// (in either apartment model) keeps its setting; WIC works in both.
class ComScope {
public:
    ComScope() : hr_(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}
    ~ComScope() {
        if (SUCCEEDED(hr_)) CoUninitialize();
    }
    HRESULT Status() const { return hr_ == RPC_E_CHANGED_MODE ? S_OK : hr_; }
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;

private:
    HRESULT hr_;
};

// A WIC decoder created from a file handle requires that handle to remain open until it dies.
class ImageFileHandle {
public:
    explicit ImageFileHandle(HANDLE value) : value_(value) {}
    ~ImageFileHandle() {
        if (value_ != INVALID_HANDLE_VALUE) CloseHandle(value_);
    }
    HANDLE Get() const { return value_; }
    ImageFileHandle(const ImageFileHandle&) = delete;
    ImageFileHandle& operator=(const ImageFileHandle&) = delete;

private:
    HANDLE value_;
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

namespace {

// Shared first-frame decoding for memory and file-backed decoders.
ImageData DecodeImageFrame(IWICImagingFactory* factory, IWICBitmapDecoder* decoder, const ImageDecodeOptions& options,
                           std::string* error) {
    ImageData out;
    ComPtr<IWICBitmapFrameDecode> frame;
    HRESULT hr = decoder->GetFrame(0, &frame);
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

    // Bound the pixel count before multiplying by 4 (two UINT dimensions can overflow even u64).
    if (static_cast<u64>(w) * h > 0x7FFFFFFFull / 4u) {
        if (error) *error = "image too large (" + std::to_string(w) + "x" + std::to_string(h) + "), use maxSize";
        return out;
    }
    const UINT bytes = w * h * 4u; // safe after the pixel-count check
    ComPtr<IWICFormatConverter> converter;
    hr = factory->CreateFormatConverter(&converter);
    if (SUCCEEDED(hr))
        hr = converter->Initialize(source.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                   WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) return Fail(error, "converting to RGBA", hr);

    out.pixels.resize(size_t(bytes));
    hr = converter->CopyPixels(nullptr, w * 4u, bytes, out.pixels.data());
    if (FAILED(hr)) return Fail(error, "decoding the pixels", hr);
    out.width = int(w);
    out.height = int(h);
    if (options.applyOrientation) ApplyImageOrientation(out, ReadOrientation(frame.Get()));
    return out;
}

} // namespace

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
    if (FAILED(com.Status())) return Fail(error, "initializing COM", com.Status());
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
    return DecodeImageFrame(factory.Get(), decoder.Get(), options, error);
}

ImageData ImageData::FromFile(std::string_view utf8Path, const ImageDecodeOptions& options, std::string* error) {
    if (utf8Path.empty() || utf8Path.find('\0') != std::string_view::npos ||
        utf8Path.size() > size_t((std::numeric_limits<int>::max)())) {
        if (error) *error = "cannot open image: invalid path";
        return {};
    }
    // Convert strictly to Windows' native UTF-16, so malformed UTF-8 is reported as an error.
    const int pathSize = int(utf8Path.size());
    const int wideSize = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8Path.data(), pathSize, nullptr, 0);
    if (wideSize <= 0) return Fail(error, "converting the image path", HRESULT_FROM_WIN32(GetLastError()));
    std::wstring path(size_t(wideSize), L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8Path.data(), pathSize, path.data(), wideSize))
        return Fail(error, "converting the image path", HRESULT_FROM_WIN32(GetLastError()));

    // Open once, allowing other readers but preventing writes during size validation and decoding.
    ImageFileHandle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                                     OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (file.Get() == INVALID_HANDLE_VALUE) {
        if (error) *error = "cannot open " + std::string(utf8Path);
        return {};
    }
    if (GetFileType(file.Get()) != FILE_TYPE_DISK) {
        if (error) *error = "not a disk image file";
        return {};
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file.Get(), &size)) return Fail(error, "reading the file size", HRESULT_FROM_WIN32(GetLastError()));
    if (size.QuadPart == 0) {
        if (error) *error = "empty file " + std::string(utf8Path);
        return {};
    }
    // Retain the encoded-size limit of FromMemory before passing the handle to WIC.
    if (size.QuadPart < 0 || size.QuadPart > 0xFFFFFFFFll) {
        if (error) *error = "encoded image larger than 4 GB";
        return {};
    }

    ComScope com;
    if (FAILED(com.Status())) return Fail(error, "initializing COM", com.Status());
    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return Fail(error, "creating the WIC factory", hr);
    ComPtr<IWICBitmapDecoder> decoder;
    hr = factory->CreateDecoderFromFileHandle(reinterpret_cast<ULONG_PTR>(file.Get()), nullptr,
                                              WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr)) return Fail(error, "reading the image format", hr);
    return DecodeImageFrame(factory.Get(), decoder.Get(), options, error);
}

} // namespace ideX

#else // !_WIN32

namespace ideX {

ImageData ImageData::FromMemory(const void*, size_t, const ImageDecodeOptions&, std::string* error) {
    if (error) *error = "no image decoder on this platform yet (decode yourself and use ImageData::FromPixels)";
    return {};
}

ImageData ImageData::FromFile(std::string_view, const ImageDecodeOptions&, std::string* error) {
    return FromMemory(nullptr, 0, {}, error);
}

} // namespace ideX

#endif
