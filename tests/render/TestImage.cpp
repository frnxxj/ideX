// Image decoding (ImageData::FromMemory / FromFile through WIC) and EXIF orientation.
#include "TestFramework.h"

#include "ideX/render/Texture.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <span>

using namespace ideX;

namespace ideX {
void ApplyImageOrientation(ImageData& image, int orientation);  // CPU pixel transform used by ImageCodec.cpp
}

namespace {

// A 24-bit bottom-up BMP whose pixel (x, y) has the color px(x, y) (0xRRGGBB).
template <class F>
std::vector<u8> MakeBmp(int w, int h, F px) {
    const int rowBytes = (w * 3 + 3) & ~3;
    const u32 dataSize = u32(rowBytes * h);
    std::vector<u8> b(54 + dataSize, 0);
    auto put16 = [&](size_t at, u32 v) {
        b[at] = u8(v);
        b[at + 1] = u8(v >> 8);
    };
    auto put32 = [&](size_t at, u32 v) {
        put16(at, v & 0xFFFFu);
        put16(at + 2, v >> 16);
    };
    b[0] = u8('B');
    b[1] = u8('M');
    put32(2, u32(b.size()));
    put32(10, 54);
    put32(14, 40);
    put32(18, u32(w));
    put32(22, u32(h));
    put16(26, 1);
    put16(28, 24);
    put32(34, dataSize);
    for (int y = 0; y < h; ++y) {
        u8* row = &b[54 + size_t(h - 1 - y) * size_t(rowBytes)];
        for (int x = 0; x < w; ++x) {
            const u32 c = px(x, y);
            row[x * 3 + 0] = u8(c);        // B
            row[x * 3 + 1] = u8(c >> 8);   // G
            row[x * 3 + 2] = u8(c >> 16);  // R
        }
    }
    return b;
}

bool PixelIs(const ImageData& img, int x, int y, u8 r, u8 g, u8 b, u8 a = 255) {
    const u8* p = &img.pixels[(size_t(y) * size_t(img.width) + size_t(x)) * 4];
    return p[0] == r && p[1] == g && p[2] == b && p[3] == a;
}

} // namespace

TEST(ImageFromPixelsCopiesOnlyVisibleBytes) {
    const std::array<u8, 24> padded = {
        1, 2, 3, 4, 5, 6, 7, 8, 0xee, 0xee, 0xee, 0xee,
        9, 10, 11, 12, 13, 14, 15, 16, 0xee, 0xee, 0xee, 0xee
    };
    const std::vector<u8> expected = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    const auto paddedImage = ImageData::FromPixels(2, 2, padded.data(), 12);
    CHECK(paddedImage.width == 2 && paddedImage.height == 2);
    CHECK(paddedImage.pixels == expected);
    CHECK(ImageData::FromPixels(2, 2, expected.data()).pixels == expected);

    // Input storage is large enough; a nonzero stride shorter than a row is nevertheless invalid.
    CHECK(ImageData::FromPixels(2, 2, padded.data(), 7).Empty());

    // Only the final visible byte is needed, not the trailing padding of the final row.
    const std::span<const u8> source(padded);
    CHECK(ImageData::FromPixels(2, 2, source.first(20), 12).pixels == expected);
    CHECK(ImageData::FromPixels(2, 2, source.first(19), 12).Empty());
    CHECK(Texture::FromPixels(2, 2, source.first(19), 12) == nullptr);
}

TEST(ImageEmptyRejectsUnrepresentableStorage) {
    ImageData image;
    image.width = 65536;
    image.height = 16384;  // 4 GiB RGBA8: the byte count wraps to zero on 32-bit
    image.pixels = {0};
    CHECK(image.Empty());
    CHECK(Texture::FromImage(image) == nullptr);
    CHECK(ImageData::FromPixels(image.width, image.height, std::span<const u8>(image.pixels)).Empty());
}

#if defined(_WIN32)

TEST(ImageDecodesBmpFromMemory) {
    // Red, green / blue, white.
    const auto bmp = MakeBmp(2, 2, [](int x, int y) {
        static const u32 c[2][2] = {{0xFF0000u, 0x00FF00u}, {0x0000FFu, 0xFFFFFFu}};
        return c[y][x];
    });
    std::string error;
    ImageData img = ImageData::FromMemory(bmp.data(), bmp.size(), {}, &error);
    REQUIRE(!img.Empty());
    CHECK(error.empty());
    CHECK(img.width == 2 && img.height == 2 && img.pixels.size() == 16);
    CHECK(PixelIs(img, 0, 0, 255, 0, 0));
    CHECK(PixelIs(img, 1, 0, 0, 255, 0));
    CHECK(PixelIs(img, 0, 1, 0, 0, 255));
    CHECK(PixelIs(img, 1, 1, 255, 255, 255));
}

TEST(ImageMaxSizeDownscales) {
    const auto bmp = MakeBmp(64, 16, [](int, int) { return 0x336699u; });
    ImageData img = ImageData::FromMemory(bmp.data(), bmp.size(), {.maxSize = 16});
    REQUIRE(!img.Empty());
    CHECK(img.width == 16 && img.height == 4);
    CHECK(PixelIs(img, 8, 2, 0x33, 0x66, 0x99));  // a flat color stays exact
    ImageData full = ImageData::FromMemory(bmp.data(), bmp.size(), {.maxSize = 100});
    CHECK(full.width == 64 && full.height == 16);  // never upscaled
}

TEST(ImageReportsErrors) {
    const char junk[] = "definitely not an image";
    std::string error;
    ImageData img = ImageData::FromMemory(junk, sizeof(junk), {}, &error);
    CHECK(img.Empty());
    CHECK(!error.empty());
    error.clear();
    CHECK(Texture::FromFile("this/file/does/not/exist.png", {}, &error) == nullptr);
    CHECK(error.find("cannot open") != std::string::npos);
}

TEST(ImageLoadsFromUnicodePath) {
    const auto bmp = MakeBmp(3, 1, [](int x, int) { return x == 2 ? 0x00FF00u : 0x000000u; });
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / u8"ideX тест 画像";
    std::filesystem::create_directories(dir);
    const std::filesystem::path file = dir / u8"картинка.bmp";
    {
        std::ofstream out(file, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bmp.data()), std::streamsize(bmp.size()));
    }
    const std::u8string u8 = file.u8string();
    auto tex = Texture::FromFile(std::string_view(reinterpret_cast<const char*>(u8.data()), u8.size()));
    REQUIRE(tex != nullptr);
    CHECK(tex->Width() == 3 && tex->Height() == 1);
    CHECK(PixelIs(tex->Image(), 2, 0, 0, 255, 0));

    // The WIC file stream must release the file after the decode; an empty file is rejected.
    std::filesystem::resize_file(file, 0);
    std::string error;
    auto empty = ImageData::FromFile(std::string_view(reinterpret_cast<const char*>(u8.data()), u8.size()), {}, &error);
    CHECK(empty.Empty());
    CHECK(!error.empty());
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

#endif // _WIN32

TEST(ImageOrientationTurnsUpright) {
    // 3x2 image as the camera stored it, pixel value = index:
    //   0 1 2
    //   3 4 5
    auto make = [] {
        ImageData img;
        img.width = 3;
        img.height = 2;
        img.pixels.resize(24);
        for (int i = 0; i < 6; ++i) img.pixels[size_t(i) * 4] = u8(i);
        return img;
    };
    auto at = [](const ImageData& img, int x, int y) {
        return int(img.pixels[(size_t(y) * size_t(img.width) + size_t(x)) * 4]);
    };
    ImageData r6 = make();
    ApplyImageOrientation(r6, 6);  // needs 90 clockwise
    REQUIRE(r6.width == 2 && r6.height == 3);
    CHECK(at(r6, 0, 0) == 3 && at(r6, 1, 0) == 0 && at(r6, 0, 2) == 5 && at(r6, 1, 2) == 2);
    ImageData r8 = make();
    ApplyImageOrientation(r8, 8);  // needs 90 counter-clockwise
    CHECK(at(r8, 0, 0) == 2 && at(r8, 1, 0) == 5 && at(r8, 0, 2) == 0 && at(r8, 1, 2) == 3);
    ImageData r3 = make();
    ApplyImageOrientation(r3, 3);
    CHECK(r3.width == 3 && at(r3, 0, 0) == 5 && at(r3, 2, 1) == 0);
    ImageData m2 = make();
    ApplyImageOrientation(m2, 2);
    CHECK(at(m2, 0, 0) == 2 && at(m2, 2, 1) == 3);
    ImageData t5 = make();
    ApplyImageOrientation(t5, 5);  // transposed
    CHECK(t5.width == 2 && at(t5, 1, 0) == 3 && at(t5, 0, 2) == 2);
    ImageData one = make();
    ApplyImageOrientation(one, 1);
    CHECK(one.width == 3 && at(one, 1, 0) == 1);
}
