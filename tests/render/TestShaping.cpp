// Issue #12: HarfBuzz shaping, bidirectional text, ligatures, cluster-aware carets, color glyphs.
#include "TestFramework.h"

#include "TestFonts.h"
#include "ideX/render/DrawList.h"
#include "render/Bidi.h"
#include "render/FontSystem.h"

#include <string>
#include <vector>

using namespace ideX;

namespace {

std::vector<u32> Clusters(const TextLayout& l, size_t line = 0) {
    std::vector<u32> out;
    const TextLine& tl = l.Lines()[line];
    for (u32 g = tl.glyphBegin; g < tl.glyphEnd; ++g) out.push_back(l.Glyphs()[g].cluster);
    return out;
}

bool XIncreasing(const TextLayout& l) {
    float prev = -1e9f;
    for (const PositionedGlyph& g : l.Glyphs()) {
        if (g.advance <= 0.0f) continue;
        if (g.x < prev - 1e-3f) return false;
        prev = g.x;
    }
    return true;
}

FontPtr LoadSystemFont(const char* file) { return Font::LoadFromFile(std::string("C:/Windows/Fonts/") + file); }

} // namespace

TEST(ShapingHebrewIsReversed) {
    const FontPtr& font = TestFont();
    if (!font) return;
    TextLayout l;
    l.Set(font, 20.0f, "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D");  // שלום
    REQUIRE(l.Lines().size() == 1);
    CHECK(l.Lines()[0].rtl);
    // Visual order (left to right) is the reverse of the logical order: ם ו ל ש.
    CHECK((Clusters(l) == std::vector<u32>{6, 4, 2, 0}));
    CHECK(XIncreasing(l));
    for (const PositionedGlyph& g : l.Glyphs()) {
        CHECK(g.rtl);
        CHECK(g.index != 0);
    }
    // Hebrew letters do not join: the nominal glyphs are used.
    CHECK(l.Glyphs()[3].index == font->FindGlyph(0x5E9).index);
    CHECK(l.Glyphs()[0].index == font->FindGlyph(0x5DD).index);
}

TEST(ShapingArabicJoinsAndReverses) {
    const FontPtr& font = TestFont();
    if (!font) return;
    TextLayout l;
    l.Set(font, 20.0f, "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85");  // سلام: seen lam alef meem
    REQUIRE(l.Lines().size() == 1);
    CHECK(l.Lines()[0].rtl);
    const std::vector<u32> c = Clusters(l);
    REQUIRE(!c.empty());
    for (size_t i = 1; i < c.size(); ++i) CHECK(c[i] < c[i - 1]);  // right to left
    CHECK(c.back() == 0);                                        // seen is the rightmost glyph
    CHECK(c.size() <= 4);                                        // lam + alef may form a ligature
    CHECK(XIncreasing(l));
    // Contextual shaping: the initial form of seen is not the isolated (nominal) glyph.
    CHECK(l.Glyphs().back().index != font->FindGlyph(0x633).index);
    CHECK(l.Glyphs().back().index != 0);
}

TEST(ShapingMixedDirectionVisualOrder) {
    const FontPtr& font = TestFont();
    if (!font) return;
    TextLayout l;
    // LTR paragraph with a Hebrew word: "abc " + שלום + " def"
    l.Set(font, 16.0f, "abc \xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D def");
    CHECK(!l.Lines()[0].rtl);
    CHECK((Clusters(l) == std::vector<u32>{0, 1, 2, 3, 10, 8, 6, 4, 12, 13, 14, 15}));
    CHECK(XIncreasing(l));
    // RTL paragraph with a number: digits keep their left-to-right order inside the RTL line.
    l.Set(font, 16.0f, "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D 123");
    CHECK(l.Lines()[0].rtl);
    CHECK((Clusters(l) == std::vector<u32>{9, 10, 11, 8, 6, 4, 2, 0}));
    CHECK(XIncreasing(l));

    // The bidi levels behind it.
    const u32 cps[] = {'a', ' ', 0x5D0, 0x5D1, ' ', '1', '2', ' ', 'b'};
    u8 levels[9] = {};
    CHECK(bidi::ResolveLevels(cps, levels) == 0);
    const u8 expected[9] = {0, 0, 1, 1, 1, 2, 2, 0, 0};
    for (int i = 0; i < 9; ++i) CHECK(levels[i] == expected[i]);
    const u8 runLevels[] = {0, 1, 2, 0};
    u32 order[4];
    bidi::ReorderRuns(runLevels, order);
    CHECK(order[0] == 0 && order[1] == 2 && order[2] == 1 && order[3] == 3);
}

TEST(ShapingCyrillicUnaffected) {
    const FontPtr& font = TestFont();
    if (!font) return;
    TextLayout l;
    const std::string_view text = "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82";  // Привет
    l.Set(font, 18.0f, text);
    CHECK(!l.Lines()[0].rtl);
    CHECK((Clusters(l) == std::vector<u32>{0, 2, 4, 6, 8, 10}));
    const u32 cps[] = {0x41F, 0x440, 0x438, 0x432, 0x435, 0x442};
    float plain = 0.0f;
    for (int i = 0; i < 6; ++i) {
        const PositionedGlyph& g = l.Glyphs()[size_t(i)];
        CHECK(!g.rtl);
        CHECK(g.index == font->FindGlyph(cps[i]).index);  // no substitutions
        CHECK_NEAR(g.y, 0.0f, 1e-4f);
        plain += font->FindGlyph(cps[i]).advance * 18.0f;
    }
    CHECK(std::fabs(l.Extent().x - plain) < plain * 0.03f);  // at most a little kerning
}

TEST(ShapingLigatureAndCaret) {
    // A font with an "ffi" ligature (Calibri / Cambria / Candara / Constantia / Corbel ship one).
    FontPtr font;
    TextLayout l;
    for (const char* file : {"calibri.ttf", "cambria.ttc", "candara.ttf", "constan.ttf", "corbel.ttf", "segoeui.ttf"}) {
        FontPtr f = LoadSystemFont(file);
        if (!f) continue;
        l.Set(f, 30.0f, "ffi");
        if (l.Glyphs().size() == 1) {
            font = f;
            break;
        }
    }
    if (!font) {
        std::printf("  (skipped: no system font with an ffi ligature)\n");
        return;
    }
    REQUIRE(l.Glyphs().size() == 1);
    const PositionedGlyph& lig = l.Glyphs()[0];
    CHECK(lig.cluster == 0);
    CHECK(lig.index != font->FindGlyph('f').index);
    const float w = lig.advance;
    REQUIRE(w > 0.0f);
    // Carets inside the ligature are interpolated per character.
    CHECK_NEAR(l.CaretX(0), 0.0f, 1e-3f);
    CHECK_NEAR(l.CaretX(1), w / 3.0f, 1e-3f);
    CHECK_NEAR(l.CaretX(2), w * 2.0f / 3.0f, 1e-3f);
    CHECK_NEAR(l.CaretX(3), w, 1e-3f);
    CHECK(l.HitTest(w * 0.30f) == 1);
    CHECK(l.HitTest(w * 0.70f) == 2);
    CHECK(l.HitTest(-5.0f) == 0);
    CHECK(l.HitTest(w + 5.0f) == 3);
    // Font::CaretOffset / HitTest (TextBox) agree with the layout.
    CHECK_NEAR(font->CaretOffset("ffi", 30.0f, 2), w * 2.0f / 3.0f, 1e-3f);
    CHECK(font->HitTest("ffi", 30.0f, w * 0.30f) == 1);
}

TEST(ShapingCaretRightToLeft) {
    const FontPtr& font = TestFont();
    if (!font) return;
    TextLayout l;
    const std::string_view text = "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D";  // שלום
    l.Set(font, 20.0f, text);
    const float w = l.Extent().x;
    REQUIRE(w > 0.0f);
    // Logical start is at the right edge, logical end at the left edge; carets move leftwards.
    CHECK_NEAR(l.CaretX(0), w, 1e-3f);
    CHECK_NEAR(l.CaretX(text.size()), 0.0f, 1e-3f);
    float prev = l.CaretX(0);
    for (size_t i = 2; i <= text.size(); i += 2) {
        float x = l.CaretX(i);
        CHECK(x < prev);
        prev = x;
    }
    CHECK(l.HitTest(w - 0.5f) == 0);
    CHECK(l.HitTest(0.5f) == text.size());
    CHECK(l.HitTest(w + 10.0f) == 0);
    // LTR: carets match the pen positions of the glyphs.
    l.Set(font, 20.0f, "Hello");
    for (size_t i = 0; i < 5; ++i) CHECK_NEAR(l.CaretX(i), l.Glyphs()[i].x, 1e-3f);
    CHECK_NEAR(l.CaretX(5), l.Extent().x, 1e-3f);
}

TEST(ShapingWrapsRightToLeftAndEllipsis) {
    const FontPtr& font = TestFont();
    if (!font) return;
    // Wrapped Hebrew: every line is right-to-left and reversed on its own.
    const std::string_view text = "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D \xD7\xA2\xD7\x95\xD7\x9C\xD7\x9D "
                                  "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D";  // שלום עולם שלום
    TextLayout l;
    const float word = font->MeasureWidth("\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D", 20.0f);
    l.Set(font, 20.0f, text, word * 1.3f);
    REQUIRE(l.Lines().size() == 3);
    for (size_t i = 0; i < 3; ++i) {
        CHECK(l.Lines()[i].rtl);
        std::vector<u32> c = Clusters(l, i);
        for (size_t k = 1; k < c.size(); ++k) CHECK(c[k] < c[k - 1]);
    }
    // Ellipsis on an RTL line sits at its left end; nothing is drawn right of the box.
    DrawList dl;
    TextOptions o;
    o.ellipsis = true;
    l.Set(font, 20.0f, text);
    dl.Text(l, Rect(0, 0, word * 1.5f, 30), Colors::White, o);
    REQUIRE(!dl.Vertices().empty());
    float maxX = 0.0f;
    for (const DrawVertex& v : dl.Vertices()) maxX = std::max(maxX, v.pos.x);
    CHECK(maxX <= word * 1.5f + 2.0f);
}

TEST(ShapingColorEmojiLayers) {
    FontPtr emoji = LoadSystemFont("seguiemj.ttf");
    const FontPtr& base = TestFont();
    if (!emoji || !base) {
        std::printf("  (skipped: seguiemj.ttf not available)\n");
        return;
    }
    if (!emoji->GetImpl()->hasColorLayers) {
        std::printf("  (skipped: seguiemj.ttf has no COLR v0 layers)\n");
        return;
    }
    FontPtr chain = LoadSystemFont("segoeui.ttf");
    chain->AddFallback(emoji);
    DrawList dl;
    dl.Text(chain, 32.0f, {0, 0}, "A\xF0\x9F\x98\x80", Colors::White);  // A + grinning face
    // 'A' is one quad; the emoji is several layers, most of them in palette colors.
    CHECK(dl.Vertices().size() > 3 * 4);
    size_t colored = 0;
    for (const DrawVertex& v : dl.Vertices())
        if (v.color != 0xFFFFFFFFu) ++colored;
    CHECK(colored >= 8);
    CHECK(dl.Prims().size() == 2);  // text prim + color layer prim (white paint)
}
