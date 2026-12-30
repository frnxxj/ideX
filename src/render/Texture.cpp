#include "ideX/render/Texture.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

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
ImageData ImageData::FromPixels(int width, int height, const void* rgba, u32 rowPitch) {
    ImageData out;
    if (width <= 0 || height <= 0 || !rgba) return out;
    const size_t row = size_t(width) * 4u;
    const size_t pitch = rowPitch ? rowPitch : row;
    out.width = width;
    out.height = height;
    out.pixels.resize(row * size_t(height));
    for (int y = 0; y < height; ++y)
        std::memcpy(&out.pixels[size_t(y) * row], static_cast<const u8*>(rgba) + size_t(y) * pitch, row);
    return out;
}

ImageData ImageData::FromFile(std::string_view utf8Path, const ImageDecodeOptions& options, std::string* error) {
    // std::filesystem::path from char8_t keeps non-ASCII paths intact on Windows (fopen would read them
    // in the ANSI code page).
    const std::u8string u8(reinterpret_cast<const char8_t*>(utf8Path.data()), utf8Path.size());
    std::ifstream file(std::filesystem::path(u8), std::ios::binary);
    if (!file) {
        if (error) *error = "cannot open " + std::string(utf8Path);
        return {};
    }
    std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (bytes.empty()) {
        if (error) *error = "empty file " + std::string(utf8Path);
        return {};
    }
    return FromMemory(bytes.data(), bytes.size(), options, error);
}

// ImageData::FromMemory is in ImageCodec.cpp (platform decoder).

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
