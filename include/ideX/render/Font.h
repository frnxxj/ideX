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

// ---------------------------------------------------------------------------
// Text spacing, modelled after Figma's text properties.
//
//     TextSpacing s;
//     s.lineHeight = LineHeight::Percent(150);      // 1.5 x the font size (also: Px(24), Multiple(1.5))
//     s.letterSpacing = LetterSpacing::Percent(2);  // 2 % of the font size (also: Px(0.5))
//     s.paragraphSpacing = 12.0f;                   // extra space after every '\n'
// ---------------------------------------------------------------------------

// Height of one line box. The glyphs sit centered in it (half of the extra space above, half below,
// like Figma and CSS), so a line height smaller than the font's lets lines overlap.
struct LineHeight {
    enum class Unit : u8 { Auto, Pixels, Percent };
    Unit unit = Unit::Auto;  // Auto: the font's own line height (ascent + descent + line gap)
    float value = 0.0f;

    static constexpr LineHeight Auto() { return {}; }
    static constexpr LineHeight Px(float px) { return {Unit::Pixels, px}; }
    // Percent of the font size: 100 = the font size itself, 150 = 1.5 x the font size.
    static constexpr LineHeight Percent(float percent) { return {Unit::Percent, percent}; }
    // Multiple of the font size (CSS unitless line-height): 1.5 = Percent(150).
    static constexpr LineHeight Multiple(float factor) { return {Unit::Percent, factor * 100.0f}; }

    // Line height in DIPs for `fontSize`; `autoHeight` is the font's own line height at that size.
    constexpr float Resolve(float fontSize, float autoHeight) const {
        switch (unit) {
        case Unit::Pixels: return value > 0.0f ? value : 0.0f;
        case Unit::Percent: return value > 0.0f ? fontSize * value * 0.01f : 0.0f;
        default: return autoHeight;
        }
    }
    constexpr bool operator==(const LineHeight&) const = default;
};

// Extra space after every character (grapheme cluster); negative values tighten the text. While it is
// not zero, optional ligatures (fi, fl, ...) are turned off so every letter gets its own space.
struct LetterSpacing {
    enum class Unit : u8 { Pixels, Percent };
    Unit unit = Unit::Pixels;
    float value = 0.0f;

    static constexpr LetterSpacing Px(float px) { return {Unit::Pixels, px}; }
    static constexpr LetterSpacing Percent(float percentOfFontSize) { return {Unit::Percent, percentOfFontSize}; }

    constexpr float Resolve(float fontSize) const { return unit == Unit::Percent ? fontSize * value * 0.01f : value; }
    constexpr bool operator==(const LetterSpacing&) const = default;
};

struct TextSpacing {
    LineHeight lineHeight;          // Auto by default
    LetterSpacing letterSpacing;    // none by default
    float paragraphSpacing = 0.0f;  // extra space after each paragraph (a '\n'), DIPs; not after the last one

    constexpr bool IsDefault() const { return *this == TextSpacing{}; }
    constexpr bool operator==(const TextSpacing&) const = default;
};

struct TextLine {
    size_t begin = 0;  // byte range in the source text
    size_t end = 0;
    float width = 0.0f;
    float top = 0.0f;    // top of the line box, relative to the top of the text block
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
    // Shared across faces to include nested changes in fallback chains.
    static u64 FallbackRevision();
    void AddFallback(FontPtr fallback);

    const std::string& FamilyName() const;
    FontMetrics GetMetrics(float size) const;
    float LineHeight(float size) const { return GetMetrics(size).lineHeight; }

    // Line height at `size` with `spacing` applied (the font's own height for LineHeight::Auto).
    float LineHeight(float size, const TextSpacing& spacing) const {
        return spacing.lineHeight.Resolve(size, LineHeight(size));
    }

    // Width of a single line (newlines are ignored).
    float MeasureWidth(std::string_view text, float size, const TextSpacing& spacing = {}) const;
    // Size of a text block. `maxWidth` > 0 enables word wrapping.
    Vec2 Measure(std::string_view text, float size, float maxWidth = 0.0f, const TextSpacing& spacing = {}) const;
    // Splits text into lines on '\n' and, when `maxWidth` > 0, wraps at word boundaries. TextLine::top
    // follows the spacing's line height and paragraph spacing.
    void BreakLines(std::string_view text, float size, float maxWidth, std::vector<TextLine>& out,
                    const TextSpacing& spacing = {}) const;
    // X offset of the caret placed before byte `index` (single line).
    float CaretOffset(std::string_view text, float size, size_t index, const TextSpacing& spacing = {}) const;
    // Byte index of the caret position closest to `x` (single line).
    size_t HitTest(std::string_view text, float size, float x, const TextSpacing& spacing = {}) const;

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
//
// Spacing (line height, letter spacing, paragraph spacing) is part of the layout:
//
//     layout.Update(font, 14.0f, label, wrapWidth, {.lineHeight = LineHeight::Percent(150)});
// ---------------------------------------------------------------------------
class TextLayout {
public:
    // Lays out `text` (copied). `maxWidth` > 0 wraps at word boundaries, '\n' always breaks.
    void Set(const FontPtr& font, float size, std::string_view text, float maxWidth = 0.0f,
             const TextSpacing& spacing = {});
    // Set() only when the font, size, text, wrap width or spacing differ from the current layout.
    // Returns true when the layout was rebuilt.
    bool Update(const FontPtr& font, float size, std::string_view text, float maxWidth = 0.0f,
                const TextSpacing& spacing = {});
    void Clear();

    bool Matches(const FontPtr& font, float size, std::string_view text, float maxWidth,
                 const TextSpacing& spacing = {}) const {
        return font_ == font && (!font || fallbackRevision_ == Font::FallbackRevision()) &&
               size_ == size && maxWidth_ == maxWidth && spacing_ == spacing && text_ == text;
    }
    const FontPtr& GetFont() const { return font_; }
    float FontSize() const { return size_; }
    float MaxWidth() const { return maxWidth_; }
    const TextSpacing& Spacing() const { return spacing_; }
    const std::string& Text() const { return text_; }
    // Height of one line box (the spacing's line height resolved for this font and size).
    float LineHeight() const { return lineHeight_; }

    // Width of the widest line x total height of all lines (line boxes plus paragraph spacing).
    Vec2 Extent() const { return extent_; }
    const std::vector<TextLine>& Lines() const { return lines_; }
    const std::vector<PositionedGlyph>& Glyphs() const { return glyphs_; }

    // Line containing byte `index` (the last line for the end of the text).
    size_t LineOf(size_t index) const;
    // Line whose box contains `y` (relative to the top of the block), clamped to the first / last line.
    size_t LineAtY(float y) const;
    // X of the caret before byte `index`, relative to the left edge of its line (unaligned). Cluster
    // aware: positions inside a ligature are interpolated, right-to-left runs are mirrored.
    float CaretX(size_t index) const;
    // Byte index of the caret position closest to `x` (relative to the line's left edge) on `line`.
    size_t HitTest(float x, size_t line = 0) const;

private:
    u64 fallbackRevision_ = 0;
    FontPtr font_;
    float size_ = 0.0f;
    float maxWidth_ = 0.0f;
    TextSpacing spacing_;
    float lineHeight_ = 0.0f;
    std::string text_;
    Vec2 extent_;
    std::vector<TextLine> lines_;
    std::vector<PositionedGlyph> glyphs_;
};

} // namespace ideX
