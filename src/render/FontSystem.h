#pragma once

#include "ideX/core/Input.h"
#include "ideX/render/Font.h"

#include <array>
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
    mutable std::unordered_map<u64, float> kerning;   // (left << 32 | right) -> kerning (em)
    mutable float lastSizePx = -1.0f;                 // size currently set on the FT_Face
    // Code point -> glyph resolved through the fallback chain (cleared by AddFallback).
    mutable std::array<Font::GlyphRef, 128> asciiResolved{};
    mutable std::unordered_map<u32, Font::GlyphRef> resolved;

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
    static constexpr int kSubpixelBins = 4;  // horizontal sub-pixel positions (1/4 px)

    static FontSystem& Get();

    FT_Library Library() const { return library_; }
    u32 NextFontId() { return ++fontIdCounter_; }

    // Rasterization size actually used for a requested pixel size (limits atlas churn).
    static float QuantizeSize(float sizePx);

    // Returns nullptr when the glyph is empty (space) or the atlas is full this frame.
    const AtlasGlyph* GetGlyph(const Font::Impl& font, u32 glyphIndex, float sizePx, int subpixel);

    // Called once per frame after rendering: evicts everything if the atlas filled up.
    void NewFrame();

    const u8* Pixels() const { return pixels_.data(); }
    bool HasDirtyRegion() const { return dirtyMaxX_ > dirtyMinX_; }
    // Dirty region (x, y, w, h); cleared by the renderer after upload.
    void TakeDirtyRegion(int& x, int& y, int& w, int& h);
    // Incremented whenever the atlas is cleared (cached glyph UVs become invalid).
    u32 Generation() const { return generation_; }
    bool Full() const { return full_; }
    size_t GlyphCount() const { return glyphs_.size(); }

private:
    FontSystem();
    ~FontSystem();
    bool Allocate(int w, int h, int& outX, int& outY);
    void Reset();
    void MarkDirty(int x, int y, int w, int h);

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

// ---------------------------------------------------------------------------
// Single-line layout shared by Font (measuring) and DrawList (drawing).
// Calls fn(byteBegin, byteEnd, codepoint, glyph, penX, advance) for every code
// point (glyph.font == nullptr: nothing to draw); penX / advance are in the units of `size`. Kerning is applied between
// consecutive glyphs of the same face. '\t' advances by 4 spaces, other control
// characters (including '\r' and '\n') have zero width.
// ---------------------------------------------------------------------------
template <class Fn>
void LayoutLine(const Font& font, std::string_view text, float size, Fn&& fn) {
    float x = 0.0f;
    const Font* prevFont = nullptr;
    u32 prevGlyph = 0;
    size_t i = 0;
    while (i < text.size()) {
        size_t begin = i;
        u32 cp = utf8::Decode(text, i);
        Font::GlyphRef g;
        float advance = 0.0f;
        if (cp == '\t') {
            g = font.FindGlyph(' ');
            advance = g.advance * size * 4.0f;
            g = {};  // advance only, nothing to draw
            prevFont = nullptr;
        } else if (cp < 0x20 || cp == 0x7F) {
            g.font = nullptr;
            prevFont = nullptr;
        } else {
            g = font.FindGlyph(cp);
            if (prevFont && prevFont == g.font) x += g.font->KerningEm(prevGlyph, g.index) * size;
            advance = g.advance * size;
            prevFont = g.font;
            prevGlyph = g.index;
        }
        fn(begin, i, cp, g, x, advance);
        x += advance;
    }
}

// Positioned glyphs of a single line of text (clusters are byte offsets in `text`). Returns its width.
float LayoutRun(const Font& font, std::string_view text, float size, std::vector<PositionedGlyph>& out);

} // namespace ideX
