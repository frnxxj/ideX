#include "TextShaping.h"

#include "Bidi.h"
#include "FontSystem.h"

#include "../../third_party/harfbuzz/src/hb.h"

#include <algorithm>
#include <iterator>

namespace ideX::text {

namespace {

bool IsControl(u32 cp) { return cp < 0x20 || cp == 0x7F; }

// Characters that belong to the cluster of the previous one and must be shaped with its font
// (combining marks, joiners, variation selectors, emoji modifiers / tags, keycap).
bool ExtendsCluster(u32 cp, hb_unicode_funcs_t* uf) {
    if (cp == 0x200C || cp == 0x200D || cp == 0x20E3 || (cp >= 0xFE00 && cp <= 0xFE0F) ||
        (cp >= 0xE0100 && cp <= 0xE01EF) || (cp >= 0x1F3FB && cp <= 0x1F3FF) || (cp >= 0xE0020 && cp <= 0xE007F))
        return true;
    if (cp < 0x300) return false;
    const hb_unicode_general_category_t gc = hb_unicode_general_category(uf, cp);
    return gc == HB_UNICODE_GENERAL_CATEGORY_NON_SPACING_MARK || gc == HB_UNICODE_GENERAL_CATEGORY_SPACING_MARK ||
           gc == HB_UNICODE_GENERAL_CATEGORY_ENCLOSING_MARK;
}

bool IsNeutralScript(u32 script) {
    return script == HB_SCRIPT_COMMON || script == HB_SCRIPT_INHERITED || script == HB_SCRIPT_UNKNOWN;
}

} // namespace

ParagraphShaper::ParagraphShaper() : buffer_(hb_buffer_create()) {}

ParagraphShaper::~ParagraphShaper() { hb_buffer_destroy(buffer_); }

ParagraphShaper& ThreadShaper() {
    static thread_local ParagraphShaper shaper;
    return shaper;
}

void ParagraphShaper::Analyze(const Font& font, std::string_view text, float size, float letterSpacing) {
    font_ = &font;
    size_ = size;
    letterSpacing_ = letterSpacing;
    text_ = text;
    chars_.clear();
    cps_.clear();
    for (size_t i = 0; i < text.size();) {
        size_t b = i;
        u32 cp = utf8::Decode(text, i);
        chars_.push_back({u32(b), u32(i), cp, 0.0f, 0.0f});
        cps_.push_back(cp);
    }
    const size_t n = chars_.size();

    // Bidi levels (all LTR unless the text has right-to-left characters).
    levels_.assign(n, 0);
    paraLevel_ = 0;
    for (u32 cp : cps_) {
        if (bidi::IsRtlCodepoint(cp)) {
            paraLevel_ = bidi::ResolveLevels(cps_, levels_);
            break;
        }
    }

    // Font (fallback chain) and script of every code point.
    hb_unicode_funcs_t* uf = hb_unicode_funcs_get_default();
    charFonts_.resize(n);
    charScripts_.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const u32 cp = cps_[i];
        charScripts_[i] = u32(hb_unicode_script(uf, cp));
        if (IsControl(cp)) {
            charFonts_[i] = nullptr;
        } else if (i > 0 && charFonts_[i - 1] && ExtendsCluster(cp, uf)) {
            charFonts_[i] = charFonts_[i - 1];
        } else {
            charFonts_[i] = font.FindGlyph(cp).font;
        }
    }

    runs_.clear();
    glyphs_.clear();
    Itemize(0, n, levels_, runs_);
    for (Run& r : runs_) ShapeRun(r, glyphs_);

    // Cluster advances belong to the first code point of the cluster.
    for (const Run& r : runs_) {
        for (u32 g = r.glyphBegin; g < r.glyphEnd; ++g) {
            const RunGlyph& rg = glyphs_[g];
            auto it = std::lower_bound(chars_.begin() + r.charBegin, chars_.begin() + r.charEnd, rg.cluster,
                                       [](const ShapedChar& c, u32 byte) { return c.end <= byte; });
            if (it != chars_.end()) it->advance += rg.advance;
        }
    }
    float x = 0.0f;
    for (ShapedChar& c : chars_) {
        c.x = x;
        x += c.advance;
    }
    width_ = x;
}

void ParagraphShaper::Itemize(size_t charBegin, size_t charEnd, const std::vector<u8>& levels,
                              std::vector<Run>& runs) const {
    for (size_t i = charBegin; i < charEnd;) {
        Run r{};
        r.charBegin = u32(i);
        r.font = charFonts_[i];
        r.level = levels[i];
        r.script = charScripts_[i];
        ++i;
        if (r.font) {
            while (i < charEnd && charFonts_[i] == r.font && levels[i] == r.level) {
                const u32 script = charScripts_[i];
                if (!IsNeutralScript(script)) {
                    if (IsNeutralScript(r.script)) r.script = script;
                    else if (script != r.script) break;
                }
                ++i;
            }
        }
        r.charEnd = u32(i);
        runs.push_back(r);
    }
}

void ParagraphShaper::ShapeRun(Run& r, std::vector<RunGlyph>& pool) {
    r.glyphBegin = u32(pool.size());
    if (!r.font) {
        // Control characters: '\t' advances by four spaces, everything else is zero width.
        // A tab is a character too and gets the letter spacing; zero-width controls do not.
        for (u32 c = r.charBegin; c < r.charEnd; ++c) {
            float advance = cps_[c] == '\t' ? font_->FindGlyph(' ').advance * size_ * 4.0f + letterSpacing_ : 0.0f;
            pool.push_back({nullptr, 0, 0.0f, 0.0f, advance, chars_[c].begin});
        }
        r.glyphEnd = u32(pool.size());
        return;
    }
    const Font::Impl& im = *r.font->GetImpl();
    hb_buffer_clear_contents(buffer_);
    const u32 byteBegin = chars_[r.charBegin].begin, byteEnd = chars_[r.charEnd - 1].end;
    hb_buffer_add_utf8(buffer_, text_.data(), int(text_.size()), byteBegin, int(byteEnd - byteBegin));
    hb_buffer_set_direction(buffer_, (r.level & 1) ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
    if (!IsNeutralScript(r.script)) hb_buffer_set_script(buffer_, hb_script_t(r.script));
    hb_buffer_guess_segment_properties(buffer_);
    // Letter spacing spreads the letters apart, so optional ligatures are turned off (CSS does the same):
    // a spaced "fi" must stay two letters. Required ligatures (Arabic joining, ...) are unaffected.
    static const hb_feature_t kNoLigatures[] = {
        {HB_TAG('l', 'i', 'g', 'a'), 0, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END},
        {HB_TAG('c', 'l', 'i', 'g'), 0, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END},
        {HB_TAG('d', 'l', 'i', 'g'), 0, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END},
        {HB_TAG('h', 'l', 'i', 'g'), 0, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END},
    };
    const bool spaced = letterSpacing_ != 0.0f;
    hb_shape(im.hbFont, buffer_, spaced ? kNoLigatures : nullptr, spaced ? unsigned(std::size(kNoLigatures)) : 0u);

    unsigned count = 0;
    const hb_glyph_info_t* info = hb_buffer_get_glyph_infos(buffer_, &count);
    const hb_glyph_position_t* pos = hb_buffer_get_glyph_positions(buffer_, &count);
    const float k = size_ / im.unitsPerEm;  // the hb_font scale is the font's units per em
    for (unsigned g = 0; g < count; ++g) {
        float advance = float(pos[g].x_advance) * k;
        // Glyphs of one cluster are contiguous: the spacing goes after the last glyph of each cluster
        // (in visual order), so marks stay on their base and every cluster moves as one.
        if (spaced && (g + 1 == count || info[g + 1].cluster != info[g].cluster)) advance += letterSpacing_;
        pool.push_back({r.font, info[g].codepoint, float(pos[g].x_offset) * k, -float(pos[g].y_offset) * k, advance,
                        info[g].cluster});
    }
    r.glyphEnd = u32(pool.size());
}

float ParagraphShaper::ShapeLine(size_t begin, size_t end, u32 clusterOffset, std::vector<PositionedGlyph>& out) {
    auto charAt = [&](size_t byte) {
        return size_t(std::lower_bound(chars_.begin(), chars_.end(), byte,
                                       [](const ShapedChar& c, size_t b) { return c.begin < b; }) -
                      chars_.begin());
    };
    const size_t cb = charAt(begin), ce = charAt(end);
    if (cb >= ce) return 0.0f;

    // L1 on this line, then runs of the line; runs identical to the paragraph's reuse its glyphs.
    lineLevels_ = levels_;
    if (paraLevel_ != 0 || std::any_of(levels_.begin() + ptrdiff_t(cb), levels_.begin() + ptrdiff_t(ce),
                                       [](u8 l) { return l != 0; }))
        bidi::ResetLineWhitespace(cps_, lineLevels_, cb, ce, paraLevel_);
    lineRuns_.clear();
    lineGlyphs_.clear();
    Itemize(cb, ce, lineLevels_, lineRuns_);
    runLevels_.resize(lineRuns_.size());
    for (size_t i = 0; i < lineRuns_.size(); ++i) {
        Run& lr = lineRuns_[i];
        runLevels_[i] = lr.level;
        const Run* same = nullptr;
        for (const Run& pr : runs_) {
            if (pr.charBegin == lr.charBegin && pr.charEnd == lr.charEnd && pr.level == lr.level && pr.font == lr.font) {
                same = &pr;
                break;
            }
        }
        if (same) {
            lr.glyphBegin = same->glyphBegin;
            lr.glyphEnd = same->glyphEnd;
            lr.paragraphGlyphs = true;
        } else {
            ShapeRun(lr, lineGlyphs_);
        }
    }
    order_.resize(lineRuns_.size());
    bidi::ReorderRuns(runLevels_, order_);

    float x = 0.0f;
    for (u32 o : order_) {
        const Run& r = lineRuns_[o];
        const std::vector<RunGlyph>& pool = r.paragraphGlyphs ? glyphs_ : lineGlyphs_;
        const bool rtl = (r.level & 1) != 0;
        for (u32 g = r.glyphBegin; g < r.glyphEnd; ++g) {
            const RunGlyph& rg = pool[g];
            PositionedGlyph pg;
            pg.font = rg.font;
            pg.index = rg.index;
            pg.x = x + rg.xOffset;
            pg.y = rg.yOffset;
            pg.advance = rg.advance;
            pg.cluster = rg.cluster + clusterOffset;
            pg.rtl = rtl;
            out.push_back(pg);
            x += rg.advance;
        }
    }
    return x;
}

} // namespace ideX::text
