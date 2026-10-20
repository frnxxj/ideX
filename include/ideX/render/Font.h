#pragma once

#include "ideX/core/Math.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ideX {

class Font;
using FontPtr = std::shared_ptr<Font>;

struct FontMetrics {
    float ascent = 0.0f;      // above baseline (positive)
    float descent = 0.0f;     // below baseline (positive)
    float lineHeight = 0.0f;  // ascent + descent + line gap
};

enum class TextAlign : u8 { Left, Center, Right };
enum class TextVAlign : u8 { Top, Center, Bottom };

struct TextLine {
    size_t begin = 0;  // byte range in the source text
    size_t end = 0;
    float width = 0.0f;
    u32 glyphBegin = 0;  // TextLayout: range in TextLayout::Glyphs()
    u32 glyphEnd = 0;
    bool rtl = false;    // the paragraph of the line is right-to-left (first strong character)
};

// A glyph placed by text layout. Positions are relative to the start of its line, in the units of the
// font size (x right, y down from the baseline); glyphs of a line are stored in visual (drawing) order.
struct PositionedGlyph {
    const Font* font = nullptr;  // face that has the glyph
    u32 index = 0;               // glyph index in `font`
    float x = 0.0f;
    float y = 0.0f;
    float advance = 0.0f;
    u32 cluster = 0;  // byte offset in the source text of the first character of the glyph's cluster
    bool rtl = false; // the glyph belongs to a right-to-left run (its cluster starts at the right edge)
    // font == nullptr: no glyph (control characters such as tab), only an advance.
};

// ---------------------------------------------------------------------------
// Font: a font face loaded through FreeType and shaped with HarfBuzz (ligatures, kerning, marks,
// Arabic / Hebrew / Indic shaping, bidirectional text). Sizes are chosen per draw call,
// glyphs are rasterized lazily into a shared atlas at the needed pixel size.
// ---------------------------------------------------------------------------
class Font {
public:
    // `utf8Path` may contain any Unicode characters (converted to a wide path on Windows).
    static FontPtr LoadFromFile(const std::string& utf8Path, int faceIndex = 0);
    static FontPtr LoadFromMemory(std::vector<u8> data, int faceIndex = 0);

    // Font used when a draw call / widget does not specify one.
    static void SetDefault(FontPtr font);
    static const FontPtr& Default();

    ~Font();

    // Glyphs missing from this font are looked up in fallbacks (icons, symbols, CJK, ...).
    void AddFallback(FontPtr fallback);

    const std::string& FamilyName() const;
    FontMetrics GetMetrics(float size) const;
    float LineHeight(float size) const { return GetMetrics(size).lineHeight; }

    // Width of a single line (newlines are ignored).
    float MeasureWidth(std::string_view text, float size) const;
    // Size of a text block. `maxWidth` > 0 enables word wrapping.
    Vec2 Measure(std::string_view text, float size, float maxWidth = 0.0f) const;
    // Splits text into lines on '\n' and, when `maxWidth` > 0, wraps at word boundaries.
    void BreakLines(std::string_view text, float size, float maxWidth, std::vector<TextLine>& out) const;
    // X offset of the caret placed before byte `index` (single line).
    float CaretOffset(std::string_view text, float size, size_t index) const;
    // Byte index of the caret position closest to `x` (single line).
    size_t HitTest(std::string_view text, float size, float x) const;

    // --- Internal glyph access (used by DrawList) ---------------------------
    struct GlyphRef {
        Font* font = nullptr;
        u32 index = 0;
        float advance = 0.0f;  // em units
    };
    GlyphRef FindGlyph(u32 codepoint) const;
    float KerningEm(u32 leftGlyph, u32 rightGlyph) const;

    struct Impl;
    Impl* GetImpl() const { return impl_.get(); }

private:
    Font();
    std::unique_ptr<Impl> impl_;
};

// ---------------------------------------------------------------------------
// TextLayout: text broken into lines with positioned glyphs, built once and reused for measuring and
// drawing (DrawList::Text(const TextLayout&, ...)). Keep one per widget / text block and call Update()
// every frame: it re-lays out only when an input changed.
//
//     layout.Update(font, 14.0f, label, wrapWidth);   // cheap when nothing changed
//     Vec2 size = layout.Extent();
//     dl.Text(layout, box, color);
// ---------------------------------------------------------------------------
class TextLayout {
public:
    // Lays out `text` (copied). `maxWidth` > 0 wraps at word boundaries, '\n' always breaks.
    void Set(const FontPtr& font, float size, std::string_view text, float maxWidth = 0.0f);
    // Set() only when the font, size, text or wrap width differ from the current layout. Returns true
    // when the layout was rebuilt.
    bool Update(const FontPtr& font, float size, std::string_view text, float maxWidth = 0.0f);
    void Clear();

    bool Matches(const FontPtr& font, float size, std::string_view text, float maxWidth) const {
        return font_ == font && size_ == size && maxWidth_ == maxWidth && text_ == text;
    }
    const FontPtr& GetFont() const { return font_; }
    float FontSize() const { return size_; }
    float MaxWidth() const { return maxWidth_; }
    const std::string& Text() const { return text_; }
    float LineHeight() const { return lineHeight_; }

    // Width of the widest line x total height of all lines.
    Vec2 Extent() const { return extent_; }
    const std::vector<TextLine>& Lines() const { return lines_; }
    const std::vector<PositionedGlyph>& Glyphs() const { return glyphs_; }

    // Line containing byte `index` (the last line for the end of the text).
    size_t LineOf(size_t index) const;
    // X of the caret before byte `index`, relative to the left edge of its line (unaligned). Cluster
    // aware: positions inside a ligature are interpolated, right-to-left runs are mirrored.
    float CaretX(size_t index) const;
    // Byte index of the caret position closest to `x` (relative to the line's left edge) on `line`.
    size_t HitTest(float x, size_t line = 0) const;

private:
    FontPtr font_;
    float size_ = 0.0f;
    float maxWidth_ = 0.0f;
    float lineHeight_ = 0.0f;
    std::string text_;
    Vec2 extent_;
    std::vector<TextLine> lines_;
    std::vector<PositionedGlyph> glyphs_;
};

} // namespace ideX
