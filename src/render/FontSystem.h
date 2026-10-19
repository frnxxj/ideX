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
    u32 shelf = 0;           // internal: shelf holding the bitmap (LRU eviction)
};

// ---------------------------------------------------------------------------
// FontSystem: owns the FreeType library and the shared R8 glyph atlas.
//
// The atlas is packed in shelves (rows of glyphs of similar height). Every lookup marks its shelf as
// used in the current frame; when the atlas is full, the least recently used shelf that the current
// frame has not touched is cleared and reused, so text never disappears for a frame. When one frame
// needs more glyphs than fit, the glyphs that did not fit are dropped (Full(), Renderer::WantsRedraw())
// and the atlas doubles its size at the next NewFrame(), up to kMaxAtlasSize.
//
// Uploads are tracked per consumer: every change bumps Version() and the version of the 16-row bands it
// touched, and each Renderer remembers the version it uploaded last (ForEachDirtyBand), so any number
// of renderers / devices see every glyph.
//
// Threading: not thread-safe. Fonts, layouts, DrawLists that draw text and Renderers must be used from
// one thread (the UI thread).
// ---------------------------------------------------------------------------
class FontSystem {
public:
    static constexpr int kInitialAtlasSize = 2048;
    static constexpr int kMaxAtlasSize = 4096;
    static constexpr int kBandHeight = 16;   // upload granularity (rows)
    static constexpr int kSubpixelBins = 4;  // horizontal sub-pixel positions (1/4 px)

    static FontSystem& Get();

    FT_Library Library() const { return library_; }
    u32 NextFontId() { return ++fontIdCounter_; }

    // Rasterization size actually used for a requested pixel size (limits atlas churn).
    static float QuantizeSize(float sizePx);

    // Returns nullptr when the glyph is empty (space) or did not fit into the atlas this frame.
    const AtlasGlyph* GetGlyph(const Font::Impl& font, u32 glyphIndex, float sizePx, int subpixel);

    // Called by every Renderer after rendering: starts a new LRU frame and grows the atlas if glyphs were
    // dropped.
    void NewFrame();

    // Atlas texture: AtlasSize() x AtlasSize() R8 texels.
    int AtlasSize() const { return size_; }
    const u8* Pixels() const { return pixels_.data(); }
    // Incremented by every change of the pixels.
    u64 Version() const { return version_; }
    // Calls fn(y, height) for every run of rows changed after version `since` (full texture width).
    template <class Fn>
    void ForEachDirtyBand(u64 since, Fn&& fn) const {
        const int bands = size_ / kBandHeight;
        for (int b = 0; b < bands;) {
            if (bandVersion_[size_t(b)] <= since) {
                ++b;
                continue;
            }
            int first = b;
            while (b < bands && bandVersion_[size_t(b)] > since) ++b;
            fn(first * kBandHeight, (b - first) * kBandHeight);
        }
    }
    // Incremented whenever cached glyph UVs become invalid (a shelf was evicted or the atlas grew):
    // DrawLists recorded before that must be recorded again.
    u32 Generation() const { return generation_; }
    // True when a glyph did not fit since the last NewFrame() (it was dropped from that frame).
    bool Full() const { return full_; }
    size_t GlyphCount() const { return glyphs_.size(); }
    u64 FrameIndex() const { return frame_; }

private:
    FontSystem();
    ~FontSystem();
    bool Allocate(int w, int h, int& outX, int& outY, u32& outShelf);
    bool EvictShelf(int height);
    void Grow();
    void MarkDirty(int y, int h);

    struct Shelf {
        int y, height, x;
        u64 lastUsed = 0;        // frame of the last lookup of one of its glyphs
        std::vector<u64> keys;   // glyphs stored in the shelf
    };

    FT_Library library_ = nullptr;
    u32 fontIdCounter_ = 0;
    int size_ = kInitialAtlasSize;
    std::vector<u8> pixels_;
    std::vector<Shelf> shelves_;
    int nextShelfY_ = 1;
    bool full_ = false;
    u32 generation_ = 0;
    u64 frame_ = 1;
    u64 version_ = 1;
    std::vector<u64> bandVersion_;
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
