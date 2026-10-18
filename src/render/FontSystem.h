#pragma once

#include "ideX/render/Font.h"

#include <unordered_map>

#include <ft2build.h>
#include FT_FREETYPE_H

namespace ideX {

struct Font::Impl {
    FT_Face face = nullptr;
    std::vector<u8> data;
    std::string family;
    float unitsPerEm = 1000.0f;
    float ascentEm = 0.8f, descentEm = 0.2f, lineGapEm = 0.0f;
    bool hasKerning = false;
    u32 id = 0;  // unique id used in atlas keys
    std::vector<FontPtr> fallbacks;
    mutable std::unordered_map<u32, u32> charToGlyph;
    mutable std::unordered_map<u32, float> advances;  // glyph index -> advance (em)

    u32 GlyphIndex(u32 cp) const;
    float AdvanceEm(u32 glyph) const;
};

// A rasterized glyph inside the atlas.
struct AtlasGlyph {
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    int left = 0, top = 0;   // bitmap offset from pen position (pixels, y up)
    int width = 0, height = 0;
};

// Owns the FreeType library and the shared R8 glyph atlas.
class FontSystem {
public:
    static constexpr int kAtlasSize = 2048;

    static FontSystem& Get();

    FT_Library Library() const { return library_; }
    u32 NextFontId() { return ++fontIdCounter_; }

    // Returns nullptr when the glyph is empty (space) or the atlas is full this frame.
    const AtlasGlyph* GetGlyph(const Font::Impl& font, u32 glyphIndex, float sizePx, int subpixel);

    // Called once per frame before recording draw lists: evicts everything if the atlas filled up.
    void NewFrame();

    const u8* Pixels() const { return pixels_.data(); }
    bool HasDirtyRegion() const { return dirtyMaxX_ > dirtyMinX_; }
    // Dirty region (x, y, w, h); cleared by the renderer after upload.
    void TakeDirtyRegion(int& x, int& y, int& w, int& h);
    u32 Generation() const { return generation_; }

private:
    FontSystem();
    ~FontSystem();
    bool Allocate(int w, int h, int& outX, int& outY);
    void Reset();

    struct Shelf {
        int y, height, x;
    };

    FT_Library library_ = nullptr;
    u32 fontIdCounter_ = 0;
    std::vector<u8> pixels_;
    std::vector<Shelf> shelves_;
    int nextShelfY_ = 1;
    bool full_ = false;
    u32 generation_ = 0;
    int dirtyMinX_ = 0, dirtyMinY_ = 0, dirtyMaxX_ = 0, dirtyMaxY_ = 0;
    std::unordered_map<u64, AtlasGlyph> glyphs_;
    std::unordered_map<u64, bool> emptyGlyphs_;
};

} // namespace ideX
