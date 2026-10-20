// Text spacing: line height, letter spacing, paragraph spacing (TextSpacing) in Font, TextLayout and
// DrawList.
#include "TestFramework.h"

#include "TestFonts.h"
#include "ideX/render/DrawList.h"

#include <algorithm>

using namespace ideX;

#define REQUIRE_SPACING_FONT()                                                \
    const FontPtr& font = TestFont();                                         \
    if (!font) {                                                              \
        std::printf("  (skipped: C:/Windows/Fonts/segoeui.ttf not available)\n"); \
        return;                                                               \
    }

TEST(TextSpacingResolve) {
    // Line height: Auto keeps the font's own height, Px is absolute, Percent / Multiple scale the font size.
    CHECK_NEAR(LineHeight::Auto().Resolve(20.0f, 26.6f), 26.6f, 1e-5f);
    CHECK_NEAR(LineHeight::Px(30.0f).Resolve(20.0f, 26.6f), 30.0f, 1e-5f);
    CHECK_NEAR(LineHeight::Percent(150.0f).Resolve(20.0f, 26.6f), 30.0f, 1e-5f);
    CHECK_NEAR(LineHeight::Multiple(2.0f).Resolve(14.0f, 19.0f), 28.0f, 1e-5f);
    CHECK_NEAR(LineHeight::Px(-5.0f).Resolve(20.0f, 26.6f), 0.0f, 1e-5f);
    // Letter spacing: pixels, or percent of the font size (Figma).
    CHECK_NEAR(LetterSpacing::Px(1.5f).Resolve(20.0f), 1.5f, 1e-5f);
    CHECK_NEAR(LetterSpacing::Percent(10.0f).Resolve(20.0f), 2.0f, 1e-5f);
    CHECK(TextSpacing{}.IsDefault());
    TextSpacing s;
    s.paragraphSpacing = 4.0f;
    CHECK(!s.IsDefault());
}

TEST(TextLayoutDefaultSpacingUnchanged) {
    REQUIRE_SPACING_FONT();
    const float size = 16.0f, lh = font->LineHeight(size);
    TextLayout layout;
    layout.Set(font, size, "one\ntwo\nthree");
    CHECK(layout.Lines().size() == 3);
    CHECK_NEAR(layout.LineHeight(), lh, 1e-4f);
    for (size_t i = 0; i < layout.Lines().size(); ++i) CHECK_NEAR(layout.Lines()[i].top, float(i) * lh, 1e-3f);
    CHECK_NEAR(layout.Extent().y, 3.0f * lh, 1e-3f);
    CHECK_NEAR(font->Measure("one\ntwo\nthree", size).y, 3.0f * lh, 1e-3f);
}

TEST(TextLayoutLineHeight) {
    REQUIRE_SPACING_FONT();
    TextLayout layout;
    TextSpacing s;
    s.lineHeight = LineHeight::Px(30.0f);
    layout.Set(font, 16.0f, "a\nb\nc", 0.0f, s);
    CHECK_NEAR(layout.LineHeight(), 30.0f, 1e-5f);
    CHECK_NEAR(layout.Lines()[1].top, 30.0f, 1e-4f);
    CHECK_NEAR(layout.Lines()[2].top, 60.0f, 1e-4f);
    CHECK_NEAR(layout.Extent().y, 90.0f, 1e-4f);

    s.lineHeight = LineHeight::Percent(200.0f);
    layout.Set(font, 20.0f, "a\nb", 0.0f, s);
    CHECK_NEAR(layout.LineHeight(), 40.0f, 1e-5f);
    CHECK_NEAR(layout.Extent().y, 80.0f, 1e-4f);
    // Measure agrees with the layout.
    CHECK_NEAR(font->Measure("a\nb", 20.0f, 0.0f, s).y, 80.0f, 1e-4f);
    // Wrapped lines of one paragraph use the same line height.
    layout.Set(font, 20.0f, "word word word word word word word word", 120.0f, s);
    CHECK(layout.Lines().size() > 2);
    for (size_t i = 0; i < layout.Lines().size(); ++i) CHECK_NEAR(layout.Lines()[i].top, float(i) * 40.0f, 1e-3f);
}

TEST(TextLayoutParagraphSpacing) {
    REQUIRE_SPACING_FONT();
    const float size = 16.0f;
    TextSpacing s;
    s.lineHeight = LineHeight::Px(20.0f);
    s.paragraphSpacing = 10.0f;
    TextLayout layout;
    // Paragraph 1 wraps into several lines; paragraph 2 is one line.
    layout.Set(font, size, "alpha beta gamma delta epsilon zeta\nomega", 80.0f, s);
    const auto& lines = layout.Lines();
    CHECK(lines.size() >= 3);
    const size_t last = lines.size() - 1;
    for (size_t i = 1; i < last; ++i) CHECK_NEAR(lines[i].top - lines[i - 1].top, 20.0f, 1e-3f);  // same paragraph
    CHECK_NEAR(lines[last].top - lines[last - 1].top, 30.0f, 1e-3f);  // new paragraph: + spacing
    // No spacing after the last paragraph.
    CHECK_NEAR(layout.Extent().y, lines[last].top + 20.0f, 1e-3f);
    CHECK_NEAR(font->Measure(layout.Text(), size, 80.0f, s).y, layout.Extent().y, 1e-3f);
    // A point in the gap between paragraphs belongs to the line above.
    CHECK(layout.LineAtY(lines[last].top - 5.0f) == last - 1);
    CHECK(layout.LineAtY(lines[last].top + 1.0f) == last);
    CHECK(layout.LineAtY(-10.0f) == 0);
    CHECK(layout.LineAtY(1e6f) == last);
}

TEST(TextLayoutLetterSpacing) {
    REQUIRE_SPACING_FONT();
    const float size = 18.0f;
    const float plain = font->MeasureWidth("Spacing", size);
    TextSpacing s;
    s.letterSpacing = LetterSpacing::Px(2.0f);
    // Seven characters: 2 px after each of them.
    CHECK_NEAR(font->MeasureWidth("Spacing", size, s), plain + 7.0f * 2.0f, 0.01f);
    s.letterSpacing = LetterSpacing::Percent(10.0f);  // 1.8 px at 18
    CHECK_NEAR(font->MeasureWidth("Spacing", size, s), plain + 7.0f * 1.8f, 0.01f);
    // Negative spacing tightens.
    s.letterSpacing = LetterSpacing::Px(-0.5f);
    CHECK(font->MeasureWidth("Spacing", size, s) < plain);

    // Carets follow the spaced glyphs: every step grows by the spacing.
    s.letterSpacing = LetterSpacing::Px(3.0f);
    TextLayout spaced, tight;
    spaced.Set(font, size, "abc", 0.0f, s);
    tight.Set(font, size, "abc");
    for (size_t i = 1; i <= 3; ++i) CHECK_NEAR(spaced.CaretX(i), tight.CaretX(i) + float(i) * 3.0f, 0.01f);
    CHECK_NEAR(font->CaretOffset("abc", size, 2, s), spaced.CaretX(2), 0.01f);
    CHECK(font->HitTest("abc", size, spaced.CaretX(2) + 0.2f, s) == 2);
    // Combining marks stay on their base: "e" + U+0301 is one cluster, spaced once.
    CHECK_NEAR(font->MeasureWidth("e\xCC\x81", size, s) - font->MeasureWidth("e\xCC\x81", size), 3.0f, 0.01f);
    // Optional ligatures are off while spaced: every letter of "ffi" keeps its own glyph.
    TextLayout lig;
    lig.Set(font, size, "ffi", 0.0f, s);
    CHECK(lig.Glyphs().size() == 3);

    // Wrapping sees the wider words.
    TextLayout narrowPlain, narrowSpaced;
    narrowPlain.Set(font, size, "aaa bbb ccc ddd", font->MeasureWidth("aaa bbb", size) + 1.0f);
    s.letterSpacing = LetterSpacing::Px(4.0f);
    narrowSpaced.Set(font, size, "aaa bbb ccc ddd", font->MeasureWidth("aaa bbb", size) + 1.0f, s);
    CHECK(narrowSpaced.Lines().size() > narrowPlain.Lines().size());
}

TEST(TextLayoutUpdateTracksSpacing) {
    REQUIRE_SPACING_FONT();
    TextLayout layout;
    CHECK(layout.Update(font, 14.0f, "text"));
    CHECK(!layout.Update(font, 14.0f, "text"));
    TextSpacing s;
    s.lineHeight = LineHeight::Percent(140.0f);
    CHECK(layout.Update(font, 14.0f, "text", 0.0f, s));  // spacing change re-lays out
    CHECK(!layout.Update(font, 14.0f, "text", 0.0f, s));
    CHECK(layout.Spacing() == s);
}

namespace {
// Vertical extent of the glyph quads recorded in a DrawList (DIPs).
void GlyphYRange(const DrawList& dl, float& top, float& bottom) {
    top = 1e9f;
    bottom = -1e9f;
    for (const DrawVertex& v : dl.Vertices()) {
        top = std::min(top, v.pos.y);
        bottom = std::max(bottom, v.pos.y);
    }
}
} // namespace

TEST(DrawListTextCentersGlyphsInLineBox) {
    REQUIRE_SPACING_FONT();
    const float size = 16.0f, autoLh = font->LineHeight(size);
    DrawList a, b;
    a.Text(font, size, Vec2{10.0f, 20.0f}, "Hg", Colors::White);
    TextSpacing s;
    s.lineHeight = LineHeight::Px(autoLh + 20.0f);
    b.Text(font, size, Vec2{10.0f, 20.0f}, "Hg", Colors::White, s);
    float aTop, aBottom, bTop, bBottom;
    GlyphYRange(a, aTop, aBottom);
    GlyphYRange(b, bTop, bBottom);
    CHECK(!a.Vertices().empty() && !b.Vertices().empty());
    // The 20 px of extra line height are split: 10 above, 10 below (pixel snapping: +-1).
    CHECK_NEAR(bTop - aTop, 10.0f, 1.01f);
    CHECK_NEAR(bBottom - aBottom, 10.0f, 1.01f);

    // A boxed, bottom-aligned block uses the full line boxes (incl. paragraph spacing) for its height.
    DrawList c;
    TextOptions o;
    o.valign = TextVAlign::Bottom;
    o.spacing.lineHeight = LineHeight::Px(30.0f);
    o.spacing.paragraphSpacing = 10.0f;
    c.Text(font, size, Rect{0.0f, 0.0f, 200.0f, 200.0f}, "A\nB", Colors::White, o);  // block: 30 + 10 + 30 = 70
    float cTop, cBottom;
    GlyphYRange(c, cTop, cBottom);
    CHECK(cTop > 200.0f - 70.0f - 1.0f);
    CHECK(cBottom < 200.0f + 1.0f);
}
