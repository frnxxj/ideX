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
};

// ---------------------------------------------------------------------------
// Font: a font face loaded through FreeType. Sizes are chosen per draw call,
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

} // namespace ideX
