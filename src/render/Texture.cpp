#include "ideX/render/Texture.h"

#include <cstring>
#include <limits>

namespace ideX {

// Renderer.cpp: drops the GPU copies every live Renderer made of a destroyed Texture.
void ReleaseTextureCopies(u64 textureId);

namespace {

u64 NextTextureId() {
    static u64 next = 0;
    return ++next;
}

} // namespace

// ===========================================================================
// ImageData
// ===========================================================================
namespace {

ImageData CopyImagePixels(int width, int height, const void* rgba, size_t sourceSize, u32 rowPitch) {
    ImageData out;
    // The tight pitch is passed to the renderer as u32, and all offsets must fit in size_t.
    if (width <= 0 || height <= 0 || !rgba || size_t(width) > (std::numeric_limits<u32>::max)() / 4u) return out;
    const size_t row = size_t(width) * 4u;
    const size_t pitch = rowPitch ? rowPitch : row;
    const size_t rows = size_t(height);
    const size_t maxBytes = out.pixels.max_size();
    if (pitch < row || row > maxBytes / rows) return out;
    // The last row need not include its padding. Bound the calculation before multiplying.
    if (sourceSize < row || rows - 1u > (sourceSize - row) / pitch) return out;
    // No single input buffer may exceed the largest addressable array.
    const size_t maxInput = size_t((std::numeric_limits<ptrdiff_t>::max)());
    if (row > maxInput || rows - 1u > (maxInput - row) / pitch) return out;

    out.pixels.resize(row * rows);
    for (size_t y = 0; y < rows; ++y)
        std::memcpy(&out.pixels[y * row], static_cast<const u8*>(rgba) + y * pitch, row);
    out.width = width;
    out.height = height;
    return out;
}

} // namespace

ImageData ImageData::FromPixels(int width, int height, const void* rgba, u32 rowPitch) {
    return CopyImagePixels(width, height, rgba, (std::numeric_limits<size_t>::max)(), rowPitch);
}

ImageData ImageData::FromPixels(int width, int height, std::span<const u8> rgba, u32 rowPitch) {
    return CopyImagePixels(width, height, rgba.data(), rgba.size(), rowPitch);
}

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

// ImageData::FromMemory and FromFile are in ImageCodec.cpp (platform decoder).

// ===========================================================================
// Texture
// ===========================================================================
Texture::Texture(Private, ImageData image) : image_(std::move(image)), id_(NextTextureId()) {}

Texture::~Texture() { ReleaseTextureCopies(id_); }

std::shared_ptr<Texture> Texture::FromImage(ImageData image) {
    if (image.Empty()) return nullptr;
    return std::make_shared<Texture>(Private{}, std::move(image));
}

std::shared_ptr<Texture> Texture::FromPixels(int width, int height, const void* rgba, u32 rowPitch) {
    return FromImage(ImageData::FromPixels(width, height, rgba, rowPitch));
}

std::shared_ptr<Texture> Texture::FromPixels(int width, int height, std::span<const u8> rgba, u32 rowPitch) {
    return FromImage(ImageData::FromPixels(width, height, rgba, rowPitch));
}

std::shared_ptr<Texture> Texture::FromFile(std::string_view utf8Path, const ImageDecodeOptions& options,
                                           std::string* error) {
    return FromImage(ImageData::FromFile(utf8Path, options, error));
}

std::shared_ptr<Texture> Texture::FromMemory(const void* data, size_t size, const ImageDecodeOptions& options,
                                             std::string* error) {
    return FromImage(ImageData::FromMemory(data, size, options, error));
}

void Texture::SetImage(ImageData image) {
    if (image.Empty()) return;
    image_ = std::move(image);
    ++version_;
}

} // namespace ideX
