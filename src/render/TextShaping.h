#pragma once

#include "ideX/render/Font.h"

#include <string_view>
#include <vector>

struct hb_buffer_t;

namespace ideX::text {

// One code point of an analyzed paragraph, logical order. The advance of a shaped cluster (ligature,
// base + marks) belongs to its first code point, the others have zero advance.
struct ShapedChar {
    u32 begin, end;  // byte range in the paragraph
    u32 cp;
    float x;         // logical pen position (sum of the previous advances), units of the font size
    float advance;
};

// ---------------------------------------------------------------------------
// ParagraphShaper: shapes one paragraph of UTF-8 text with HarfBuzz.
//
// Analyze() resolves bidi levels (Bidi.h), splits the text into runs of one level, font (fallback
// chain) and script, shapes every run and attributes the advances to code points (for measuring and
// line breaking). ShapeLine() returns the glyphs of one line of the paragraph in visual order (runs
// reordered with UAX #9 L2), reusing the paragraph's shaped runs when the line boundaries allow it.
// Control characters are zero width, '\t' advances by four spaces; they produce glyphs without a font
// so that every character belongs to a cluster (caret positions).
// ---------------------------------------------------------------------------
class ParagraphShaper {
public:
    ParagraphShaper();
    ~ParagraphShaper();
    ParagraphShaper(const ParagraphShaper&) = delete;
    ParagraphShaper& operator=(const ParagraphShaper&) = delete;

    // `letterSpacing` (DIPs) is added after every cluster; non-zero also turns optional ligatures off.
    void Analyze(const Font& font, std::string_view paragraph, float size, float letterSpacing = 0.0f);
    const std::vector<ShapedChar>& Chars() const { return chars_; }
    u8 ParagraphLevel() const { return paraLevel_; }
    float Width() const { return width_; }

    // Appends the visually ordered glyphs of the paragraph bytes [begin, end) (x from 0 at the line's
    // left edge, clusters + `clusterOffset`). Returns the line width.
    float ShapeLine(size_t begin, size_t end, u32 clusterOffset, std::vector<PositionedGlyph>& out);

private:
    struct RunGlyph {
        const Font* font;  // nullptr: spacer (control character)
        u32 index;
        float xOffset, yOffset, advance;
        u32 cluster;
    };
    struct Run {
        u32 charBegin, charEnd;
        const Font* font;  // nullptr: spacer run
        u32 script;
        u8 level;
        u32 glyphBegin, glyphEnd;  // in the glyph pool the run was shaped into
        bool paragraphGlyphs;      // ShapeLine: reuses the paragraph's glyphs (glyphs_), else lineGlyphs_
    };

    void Itemize(size_t charBegin, size_t charEnd, const std::vector<u8>& levels, std::vector<Run>& runs) const;
    void ShapeRun(Run& run, std::vector<RunGlyph>& pool);

    const Font* font_ = nullptr;
    float size_ = 0.0f;
    float letterSpacing_ = 0.0f;
    std::string_view text_;
    u8 paraLevel_ = 0;
    float width_ = 0.0f;
    std::vector<ShapedChar> chars_;
    std::vector<u32> cps_;
    std::vector<u8> levels_;
    std::vector<const Font*> charFonts_;  // nullptr: control character
    std::vector<u32> charScripts_;
    std::vector<Run> runs_;
    std::vector<RunGlyph> glyphs_;
    // ShapeLine scratch.
    std::vector<u8> lineLevels_;
    std::vector<Run> lineRuns_;
    std::vector<RunGlyph> lineGlyphs_;
    std::vector<u8> runLevels_;
    std::vector<u32> order_;
    hb_buffer_t* buffer_ = nullptr;
};

// Per-thread shaper used by Font / TextLayout / DrawList (UI code is single-threaded).
ParagraphShaper& ThreadShaper();

} // namespace ideX::text
