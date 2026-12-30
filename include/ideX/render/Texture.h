#pragma once

#include "RenderBackend.h"

#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ideX {

// ===========================================================================
// ImageData: decoded pixels on the CPU. RGBA8, straight (not premultiplied) alpha,
// rows tightly packed (width * 4 bytes), top row first.
//
// Decoding goes through the Windows Imaging Component: PNG, JPEG, GIF (first frame), BMP, TIFF,
// ICO, JPEG XR and DDS, plus WebP / HEIF / AVIF when their codecs are installed (Windows 10/11 ship
// WebP). JPEG / TIFF photos are turned upright by their EXIF orientation.
// ===========================================================================
struct ImageDecodeOptions {
    // Downscales (high quality) so that neither side exceeds this many pixels; 0 = full size. Handy for
    // thumbnails and for photos larger than the GPU's texture limit (16384 on D3D11).
    int maxSize = 0;
    // Applies the EXIF orientation (rotation / mirroring set by cameras and phones).
    bool applyOrientation = true;
};

struct ImageData {
    int width = 0;
    int height = 0;
    std::vector<u8> pixels;  // width * height * 4 bytes

    bool Empty() const {
        return width <= 0 || height <= 0 || size_t(width) > (std::numeric_limits<u32>::max)() / 4u ||
               size_t(width) > pixels.size() / 4u / size_t(height);
    }

    // Copies `rgba` (straight alpha; rowPitch 0 = width * 4). Invalid dimensions or pitch return an
    // empty image. The pointer must refer to at least (height - 1) * pitch + width * 4 readable bytes.
    static ImageData FromPixels(int width, int height, const void* rgba, u32 rowPitch = 0);
    // Size-checked variant: also returns an empty image when the supplied buffer is too short.
    static ImageData FromPixels(int width, int height, std::span<const u8> rgba, u32 rowPitch = 0);
    // Decodes an image file. UTF-8 path (any characters). On failure the result is empty and `error`
    // (when given) says why.
    static ImageData FromFile(std::string_view utf8Path, const ImageDecodeOptions& options = {},
                              std::string* error = nullptr);
    // Decodes an encoded image (the bytes of a PNG / JPEG / ... file) from memory.
    static ImageData FromMemory(const void* data, size_t size, const ImageDecodeOptions& options = {},
                                std::string* error = nullptr);
};

// ===========================================================================
// Texture: an image that can be drawn with any Renderer, without access to the GPU backend.
//
//     auto photo = ideX::Texture::FromFile("assets/photo.jpg");   // nullptr when it cannot be decoded
//     root->Add<ideX::ui::Image>(photo, ideX::ui::Image::Fit::Cover);
//     dl.Image(photo.get(), {20, 20, 160, 120});
//
// The pixels stay on the CPU; every Renderer uploads the texture to its backend the first time it
// draws it (premultiplied, with mipmaps) and frees its GPU copy when the Texture is destroyed. So one
// Texture works in a standalone Application, in the ImGui-style backends, in several windows and
// after a device loss. SetImage() replaces the contents (each Renderer uploads them again).
//
// Backend textures (IRenderBackend::CreateTexture, ImplDX11_CreateTexture / WrapTexture) can still be
// drawn directly; Texture is the portable way to get images on screen.
// ===========================================================================
class Texture final : public ITexture {
    struct Private {};

public:
    static std::shared_ptr<Texture> FromImage(ImageData image);  // nullptr when the image is empty
    static std::shared_ptr<Texture> FromPixels(int width, int height, const void* rgba, u32 rowPitch = 0);
    static std::shared_ptr<Texture> FromPixels(int width, int height, std::span<const u8> rgba, u32 rowPitch = 0);
    static std::shared_ptr<Texture> FromFile(std::string_view utf8Path, const ImageDecodeOptions& options = {},
                                             std::string* error = nullptr);
    static std::shared_ptr<Texture> FromMemory(const void* data, size_t size, const ImageDecodeOptions& options = {},
                                               std::string* error = nullptr);

    Texture(Private, ImageData image);
    ~Texture() override;
    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;

    int Width() const override { return image_.width; }
    int Height() const override { return image_.height; }
    TextureFormat Format() const override { return TextureFormat::RGBA8; }
    void* NativeHandle() const override { return nullptr; }  // each Renderer draws its own GPU copy
    const Texture* AsTexture() const override { return this; }

    const ImageData& Image() const { return image_; }
    // Replaces the pixels (the size may change). Ignored when `image` is empty.
    void SetImage(ImageData image);
    // Unique for the program's lifetime (never reused, unlike the address).
    u64 Id() const { return id_; }
    // Bumped by SetImage(): Renderers re-upload when it differs from their copy.
    u64 Version() const { return version_; }

private:
    ImageData image_;
    u64 id_ = 0;
    u64 version_ = 1;
};

} // namespace ideX
