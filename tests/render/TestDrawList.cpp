#include "TestFramework.h"

#include "TestFonts.h"
#include "ideX/render/DrawList.h"

using namespace ideX;

namespace {

struct FakeTexture : ITexture {
    int Width() const override { return 64; }
    int Height() const override { return 64; }
    TextureFormat Format() const override { return TextureFormat::RGBA8; }
    void* NativeHandle() const override { return nullptr; }
};

PrimType TypeOf(const GpuPrim& g) { return PrimType(g.info[0] & 0xFF); }
u32 FlagsOf(const GpuPrim& g) { return g.info[0] >> 8; }

// Gradient parameter t at user position p, evaluated like the pixel shader does.
float GradientT(const GpuPrim& g, Vec2 p) {
    float gx = g.paintX[0] * p.x + g.paintX[1] * p.y + g.paintX[2];
    float gy = g.paintY[0] * p.x + g.paintY[1] * p.y + g.paintY[2];
    switch (PaintType(g.info[1])) {
    case PaintType::Linear: return gx;
    case PaintType::Radial: return std::sqrt(gx * gx + gy * gy);
    case PaintType::Angular: {
        float t = std::atan2(gy, gx) / kTau;
        return t - std::floor(t);
    }
    case PaintType::Diamond: return std::fabs(gx) + std::fabs(gy);
    default: return 0.0f;
    }
}

bool VerticesFinite(const DrawList& dl) {
    for (const DrawVertex& v : dl.Vertices())
        if (!std::isfinite(v.pos.x) || !std::isfinite(v.pos.y) || !std::isfinite(v.local.x) || !std::isfinite(v.local.y))
            return false;
    for (u32 i : dl.Indices())
        if (i >= dl.Vertices().size()) return false;
    return true;
}

} // namespace

TEST(DrawListFillRectEncoding) {
    DrawList dl;
    dl.FillRect({10, 20, 100, 50}, Colors::Red, 8.0f);
    REQUIRE(dl.Prims().size() == 1);
    const GpuPrim& g = dl.Prims()[0];
    CHECK(TypeOf(g) == PrimType::RoundRect);
    CHECK(FlagsOf(g) == 0);
    CHECK(g.shape[0] == 60.0f && g.shape[1] == 45.0f && g.shape[2] == 50.0f && g.shape[3] == 25.0f);
    for (float r : g.radii) CHECK(r == 8.0f);
    CHECK(g.params[0] == 0.0f);  // fill
    CHECK(g.info[1] == u32(PaintType::Solid));
    CHECK_NEAR(g.color[0], Colors::Red.r, 1e-6f);
    CHECK(g.color[3] == 1.0f);
    CHECK(g.clip[0] < -1e6f && g.clip[2] > 1e6f);  // no clip
    REQUIRE(dl.Vertices().size() == 4 && dl.Indices().size() == 6);
    const DrawVertex& v0 = dl.Vertices()[0];
    CHECK_NEAR(v0.pos.x, 9.0f, 1e-5f);  // 1 px AA margin
    CHECK_NEAR(v0.pos.y, 19.0f, 1e-5f);
    CHECK_NEAR(v0.local.x, -51.0f, 1e-5f);  // relative to the center
    CHECK(v0.prim == 0 && v0.color == 0xFFFFFFFFu);
    REQUIRE(dl.Cmds().size() == 1);
    CHECK(dl.Cmds()[0].type == DrawCmdType::Draw && dl.Cmds()[0].indexCount == 6 && dl.Cmds()[0].texture == nullptr);

    // Radii are fitted to the size.
    dl.Reset();
    dl.FillRect({0, 0, 10, 10}, Colors::Red, 100.0f);
    CHECK(dl.Prims()[0].radii[0] == 5.0f);
}

TEST(PerCornerClipEncoding) {
    DrawList dl;
    dl.Reset(2.0f);
    dl.PushClipCorners({0, 0, 130, 36}, {18, 0, 0, 18});
    dl.PushClipRect({0, 0, 130, 36});
    dl.FillRect({0, 0, 130, 36}, Colors::Red);
    REQUIRE(dl.Prims().size() == 1);
    CHECK(dl.Prims()[0].clipParams[0] == 36);
    CHECK(dl.Prims()[0].info[3] == 0xff0000ffu);
}

TEST(DrawListStateStacks) {
    DrawList dl;
    dl.Reset(2.0f);
    dl.PushClipRect({0, 0, 50, 50}, 4.0f);
    dl.PushOpacity(0.5f);
    dl.PushTransform(Transform2D::Translation({5, 7}));
    dl.FillRect({0, 0, 10, 10}, Color(1, 1, 1, 0.8f));
    REQUIRE(dl.Prims().size() == 1);
    const GpuPrim& g = dl.Prims()[0];
    CHECK(g.clip[0] == 0.0f && g.clip[1] == 0.0f && g.clip[2] == 100.0f && g.clip[3] == 100.0f);  // device px
    CHECK(g.clipParams[0] == 8.0f);
    CHECK(FlagsOf(g) & kPrimFlagClipRounded);
    CHECK_NEAR(g.color[3], 0.4f, 1e-6f);
    CHECK(g.shape[0] == 5.0f);  // user space
    const DrawVertex& v0 = dl.Vertices()[0];
    CHECK_NEAR(v0.pos.x, 5.0f - 0.5f, 1e-5f);  // transformed, AA margin = 1 device px = 0.5 DIP
    CHECK_NEAR(v0.local.x, -5.5f, 1e-5f);

    // Culling against the clip.
    CHECK(dl.IsVisible({10, 10, 5, 5}));
    CHECK(!dl.IsVisible({100, 100, 5, 5}));
    size_t prims = dl.Prims().size();
    dl.FillRect({100, 100, 5, 5}, Colors::Red);
    CHECK(dl.Prims().size() == prims);
    Rect clip = dl.ClipRect();  // user space under the translation
    CHECK_NEAR(clip.x, -5.0f, 1e-4f);
    CHECK_NEAR(clip.w, 50.0f, 1e-4f);

    dl.PopTransform();
    dl.PopOpacity();
    dl.PushClipRect({40, 40, 100, 100});  // intersects
    CHECK_NEAR(dl.ClipRect().x, 40.0f, 1e-4f);
    CHECK_NEAR(dl.ClipRect().w, 10.0f, 1e-4f);
    dl.PopClipRect();
    dl.PopClipRect();
    dl.PopClipRect();  // extra pops are ignored
    CHECK(dl.IsVisible({1e5f, 1e5f, 1, 1}));
    CHECK(dl.Opacity() == 1.0f);
    CHECK(dl.Transform().IsIdentity());
}

TEST(DrawListStrokesAndShapes) {
    DrawList dl;
    dl.StrokeRect({0, 0, 20, 20}, Colors::White, 4.0f, {}, StrokeAlign::Inside);
    dl.StrokeRect({0, 0, 20, 20}, Colors::White, 4.0f, {}, StrokeAlign::Outside);
    dl.StrokeRect({0, 0, 20, 20}, Colors::White, 4.0f, {}, StrokeAlign::Center);
    dl.FillCircle({50, 50}, 10, Colors::White);
    dl.StrokeEllipse({50, 50}, {10, 5}, Colors::White, 2.0f);
    dl.Line({0, 0}, {10, 0}, Colors::White, 2.0f, LineCap::Square);
    dl.Arc({0, 0}, 20, 1.0f, -0.5f, Colors::White, 3.0f, LineCap::Round);
    REQUIRE(dl.Prims().size() == 7);
    const auto& p = dl.Prims();
    CHECK(p[0].params[0] == 4.0f && p[0].params[1] == 2.0f);
    CHECK(p[1].params[1] == -2.0f);
    CHECK(p[2].params[1] == 0.0f);
    CHECK_NEAR(dl.Vertices()[4].pos.x, -5.0f, 1e-5f);  // outside stroke quad: 4 + 1 AA
    CHECK(TypeOf(p[3]) == PrimType::Ellipse && p[3].shape[2] == 10.0f && p[3].params[0] == 0.0f);
    CHECK(TypeOf(p[4]) == PrimType::Ellipse && p[4].shape[3] == 5.0f && p[4].params[0] == 2.0f);
    CHECK(TypeOf(p[5]) == PrimType::Line && (FlagsOf(p[5]) & kPrimFlagCapSquare));
    CHECK(p[5].radii[0] == -5.0f && p[5].radii[2] == 5.0f && p[5].params[0] == 2.0f);
    CHECK(TypeOf(p[6]) == PrimType::Arc && (FlagsOf(p[6]) & kPrimFlagCapRound));
    CHECK(p[6].radii[0] == 20.0f && p[6].radii[1] == 3.0f);
    CHECK_NEAR(p[6].radii[2], 0.5f, 1e-6f);  // negative sweep normalized
    CHECK_NEAR(p[6].radii[3], 0.5f, 1e-6f);
    CHECK(dl.Cmds().size() == 1);  // untextured prims batch into one draw
    CHECK(VerticesFinite(dl));
}

TEST(DrawListPaths) {
    DrawList dl;
    const Vec2 pts[] = {{0, 0}, {50, 0}, {50, 50}, {25, 10}, {0, 50}};
    dl.FillPolygon(pts, Colors::Red);
    dl.Polyline(pts, Colors::Blue, StrokeStyle(3.0f, LineCap::Round, LineJoin::Round), true);
    dl.Bezier({0, 0}, {30, -40}, {60, 40}, {90, 0}, Colors::Green, StrokeStyle(2.0f).Dash({5, 3}));
    Path path;
    path.AddRect({0, 0, 40, 40}, 6.0f).AddCircle({20, 20}, 10);
    dl.FillPath(path, Paint::Vertical(Colors::Red, Colors::Blue));
    dl.StrokePath(path, Colors::White, StrokeStyle(1.5f));
    REQUIRE(dl.Prims().size() == 5);
    for (const GpuPrim& g : dl.Prims()) {
        CHECK(TypeOf(g) == PrimType::Mesh);
        CHECK(g.shape[0] == 0.0f && g.shape[1] == 0.0f);
    }
    CHECK(dl.Prims()[3].info[1] == u32(PaintType::Linear));
    CHECK(VerticesFinite(dl));
    // Mesh vertices: local == user position, color alpha carries coverage.
    bool sawFringe = false;
    for (const DrawVertex& v : dl.Vertices()) {
        CHECK(v.pos == v.local);
        if ((v.color >> 24) == 0) sawFringe = true;
    }
    CHECK(sawFringe);
    CHECK(dl.Cmds().size() == 1);
}

TEST(DrawListGradients) {
    DrawList dl;
    Rect r{0, 100, 200, 50};
    dl.FillRect(r, Paint::Vertical(Colors::Red, Colors::Blue));
    dl.FillRect(r, Paint::Vertical(Colors::Red, Colors::Blue));  // same gradient is shared
    dl.FillRect(r, Paint::Radial({50, 50}, 25.0f, Colors::White, Colors::Black));
    dl.FillRect(r, Paint::Angular({0, 0}, 0.0f, {{0, Colors::Red}, {1, Colors::Blue}}));
    dl.FillRect(r, Paint::Diamond({10, 10}, {5, 10}, {{0, Colors::Red}, {1, Colors::Blue}}));
    dl.FillRect(r, Paint::LinearAngle(90.0f, {{0, Colors::Red}, {1, Colors::Blue}}));
    dl.FillRect(r, Paint::Linear({0, 0}, {10, 0}, {{0.5f, Colors::Green}}));  // single stop: solid
    REQUIRE(dl.Prims().size() == 7);
    const auto& p = dl.Prims();
    CHECK(dl.Gradients().size() == 3);  // gradients store stops only; equal consecutive stop sets are shared
    CHECK(p[0].info[2] == 0 && p[1].info[2] == 0);
    CHECK(dl.Gradients()[0].stopCount == 2);

    CHECK_NEAR(GradientT(p[0], {37, 100}), 0.0f, 1e-5f);  // relative: top -> bottom of the rect
    CHECK_NEAR(GradientT(p[0], {150, 150}), 1.0f, 1e-5f);
    CHECK_NEAR(GradientT(p[0], {0, 125}), 0.5f, 1e-5f);
    CHECK_NEAR(GradientT(p[2], {75, 50}), 1.0f, 1e-5f);
    CHECK_NEAR(GradientT(p[2], {50, 50}), 0.0f, 1e-5f);
    CHECK_NEAR(GradientT(p[3], {0, 10}), 0.25f, 1e-5f);  // clockwise on screen (y down)
    CHECK_NEAR(GradientT(p[3], {-10, 0}), 0.5f, 1e-5f);
    CHECK_NEAR(GradientT(p[4], {15, 15}), 1.5f, 1e-5f);
    CHECK_NEAR(GradientT(p[5], {0, 120}), 0.0f, 1e-5f);  // 90deg = left -> right
    CHECK_NEAR(GradientT(p[5], {200, 120}), 1.0f, 1e-5f);
    CHECK(p[6].info[1] == u32(PaintType::Solid));
    CHECK_NEAR(p[6].color[1], Colors::Green.g, 1e-6f);
    CHECK(p[0].paintX[3] > 0.0f);  // dithering on
}

TEST(DrawListTextureBatching) {
    DrawList dl;
    FakeTexture tex1, tex2;
    dl.FillRect({0, 0, 10, 10}, Colors::Red);
    dl.Image(&tex1, {0, 0, 10, 10});
    dl.FillRect({0, 0, 10, 10}, Colors::Red);  // untextured: joins the image batch
    dl.Image(&tex1, {20, 0, 10, 10}, {0.5f, 0, 0.5f, 1});
    dl.Image(&tex2, {0, 0, 10, 10});
    REQUIRE(dl.Cmds().size() == 2);
    CHECK(dl.Cmds()[0].texture == &tex1 && dl.Cmds()[0].indexCount == 24);
    CHECK(dl.Cmds()[1].texture == &tex2 && dl.Cmds()[1].indexOffset == 24);
    const GpuPrim& img = dl.Prims()[1];
    CHECK(TypeOf(img) == PrimType::Image);
    // uv extended over the AA margin
    const DrawVertex& v = dl.Vertices()[12];
    CHECK_NEAR(v.uv.x, 0.45f, 1e-5f);
    CHECK_NEAR(v.uv.y, -0.1f, 1e-5f);

    // Backdrop and layers split draws.
    dl.Reset();
    dl.FillRect({0, 0, 100, 100}, Colors::Red);
    dl.BackdropBlur({10, 10, 50, 50}, 8.0f, 6.0f);
    dl.FillRect({10, 10, 50, 50}, Color(1, 1, 1, 0.2f));
    dl.PushOpacity(0.5f);
    dl.PushLayer({0.5f, BlendMode::Multiply, 2.0f});
    dl.FillRect({0, 0, 10, 10}, Colors::Red);
    dl.PopLayer();
    dl.PopOpacity();
    const auto& c = dl.Cmds();
    REQUIRE(c.size() == 6);
    CHECK(c[0].type == DrawCmdType::Draw);
    CHECK(c[1].type == DrawCmdType::Backdrop && c[1].blurRadius == 8.0f);
    CHECK(c[1].rect.x == 1.0f && c[1].rect.Right() == 69.0f);  // shape + AA + blur reach
    CHECK(c[2].type == DrawCmdType::Draw && c[2].indexCount == 12);  // backdrop prim + fill
    CHECK(c[3].type == DrawCmdType::PushLayer && c[3].layer.blend == BlendMode::Multiply);
    CHECK_NEAR(c[3].layer.opacity, 0.25f, 1e-6f);  // includes the enclosing opacity
    CHECK(c[3].blurRadius == 2.0f);
    CHECK(c[4].type == DrawCmdType::Draw);
    CHECK(c[5].type == DrawCmdType::PopLayer);
    const GpuPrim& inLayer = dl.Prims().back();
    CHECK(inLayer.color[3] == 1.0f);  // opacity is applied when the layer is composited
    const GpuPrim& backdrop = dl.Prims()[1];
    CHECK(TypeOf(backdrop) == PrimType::Backdrop && backdrop.radii[0] == 6.0f);
}

TEST(DrawListEffects) {
    DrawList dl;
    ShadowDesc drop;
    drop.offset = {0, 4};
    drop.blur = 8;
    drop.spread = 2;
    dl.Shadow({10, 10, 100, 50}, 8.0f, drop);
    ShadowDesc inner = drop;
    inner.inset = true;
    dl.Shadow({10, 10, 100, 50}, 8.0f, inner);
    dl.Noise({0, 0, 100, 100}, {0.1f, 2.0f, true, 7.0f}, 4.0f);
    REQUIRE(dl.Prims().size() == 3);
    const GpuPrim& d = dl.Prims()[0];
    CHECK(TypeOf(d) == PrimType::Shadow && (FlagsOf(d) & kPrimFlagKnockout) && !(FlagsOf(d) & kPrimFlagInset));
    CHECK(d.shape[1] == 39.0f);  // moved by the offset
    CHECK(d.extra[1] == 35.0f);  // original shape for knockout
    CHECK(d.params[2] == 4.0f && d.clipParams[1] == 2.0f);
    // Quad covers spread + 3 sigma + AA.
    CHECK_NEAR(dl.Vertices()[0].pos.x, 10.0f - 2.0f - 12.0f - 1.0f, 1e-4f);
    const GpuPrim& i = dl.Prims()[1];
    CHECK((FlagsOf(i) & kPrimFlagInset) && i.shape[1] == 35.0f && i.extra[1] == 39.0f);
    const GpuPrim& n = dl.Prims()[2];
    CHECK(TypeOf(n) == PrimType::Noise && (FlagsOf(n) & kPrimFlagColorNoise));
    CHECK(n.params[3] == 0.1f && n.clipParams[2] == 2.0f && n.clipParams[3] == 7.0f);
}

TEST(DrawListText) {
    const FontPtr& font = TestFont();
    if (!font) return;
    DrawList dl;
    dl.Reset(1.5f);
    dl.PushTransform(Transform2D::Translation({0.3f, 0.2f}));
    dl.Text(font, 16.0f, {10.25f, 10.0f}, "Hi Ж", Colors::White);
    REQUIRE(dl.Prims().size() == 1);
    CHECK(TypeOf(dl.Prims()[0]) == PrimType::Glyph);
    CHECK(dl.Vertices().size() == 3 * 4);  // 'H', 'i', 'Ж' (space has no bitmap)
    REQUIRE(dl.Cmds().size() == 1);
    CHECK(dl.Cmds()[0].texture == nullptr);
    for (const DrawVertex& v : dl.Vertices()) {
        float dx = v.pos.x * 1.5f, dy = v.pos.y * 1.5f;  // device px: snapped
        CHECK_NEAR(dx, std::round(dx), 1e-3f);
        CHECK_NEAR(dy, std::round(dy), 1e-3f);
        CHECK_NEAR(v.local.x, v.pos.x - 0.3f, 1e-4f);
        CHECK(v.uv.x >= 0.0f && v.uv.x <= 1.0f);
    }

    // Boxed text: alignment, wrapping, ellipsis.
    dl.Reset();
    std::string_view text = "Some long text that will not fit";
    float full = font->MeasureWidth(text, 14.0f);
    TextOptions o;
    o.ellipsis = true;
    dl.Text(font, 14.0f, Rect(0, 0, full * 0.5f, 20), text, Colors::White, o);
    float maxX = 0.0f;
    for (const DrawVertex& v : dl.Vertices()) maxX = std::max(maxX, v.pos.x);
    CHECK(maxX <= full * 0.5f + 2.0f);
    CHECK(dl.Vertices().size() < 4 * 26);

    dl.Reset();
    o = {};
    o.align = TextAlign::Right;
    o.valign = TextVAlign::Bottom;
    dl.Text(font, 14.0f, Rect(0, 0, 300, 100), "Right", Colors::White, o);
    float minX = 1e9f, maxY = 0.0f;
    for (const DrawVertex& v : dl.Vertices()) {
        minX = std::min(minX, v.pos.x);
        maxY = std::max(maxY, v.pos.y);
    }
    CHECK(minX > 300.0f - font->MeasureWidth("Right", 14.0f) - 2.0f);
    CHECK(maxY > 90.0f && maxY <= 101.0f);

    // Rotated text is not snapped but still produces finite quads.
    dl.Reset();
    dl.PushTransform(Transform2D::Rotation(0.3f));
    dl.Text(font, 14.0f, Rect(0, 0, 60, 100), "Wrapped words here", Colors::White, TextOptions{.wrap = true});
    CHECK(VerticesFinite(dl));
    CHECK(dl.Vertices().size() == 16 * 4);
}

// Issue #7: a cached TextLayout draws exactly like the immediate Text() call and is only rebuilt when
// one of its inputs changes.
TEST(DrawListTextLayoutMatchesImmediate) {
    const FontPtr& font = TestFont();
    if (!font) return;
    const std::string_view text = "Cached layout, wrapped\nand multi-line text Ж";
    const Rect box(5.0f, 7.0f, 120.0f, 200.0f);
    TextOptions o;
    o.wrap = true;
    o.align = TextAlign::Center;

    DrawList a, b;
    a.Reset(1.25f);
    b.Reset(1.25f);
    a.Text(font, 15.0f, box, text, Colors::White, o);
    TextLayout layout;
    CHECK(layout.Update(font, 15.0f, text, box.w));
    CHECK(!layout.Update(font, 15.0f, text, box.w));  // unchanged inputs: nothing to do
    b.Text(layout, box, Colors::White, o);
    REQUIRE(a.Vertices().size() == b.Vertices().size());
    REQUIRE(!a.Vertices().empty());
    for (size_t i = 0; i < a.Vertices().size(); ++i) {
        CHECK_NEAR(a.Vertices()[i].pos.x, b.Vertices()[i].pos.x, 1e-4f);
        CHECK_NEAR(a.Vertices()[i].pos.y, b.Vertices()[i].pos.y, 1e-4f);
    }

    // Lines and extent agree with Font::BreakLines / Measure; glyphs belong to their line's byte range.
    std::vector<TextLine> lines;
    font->BreakLines(text, 15.0f, box.w, lines);
    REQUIRE(layout.Lines().size() == lines.size());
    CHECK(lines.size() >= 3);
    for (size_t i = 0; i < lines.size(); ++i) {
        const TextLine& l = layout.Lines()[i];
        CHECK(l.begin == lines[i].begin && l.end == lines[i].end);
        CHECK_NEAR(l.width, lines[i].width, 1e-4f);
        for (u32 g = l.glyphBegin; g < l.glyphEnd; ++g) {
            const PositionedGlyph& pg = layout.Glyphs()[g];
            CHECK(pg.cluster >= l.begin && pg.cluster < l.end);
            CHECK(pg.x >= -1e-3f && pg.x <= l.width + 1e-3f);
        }
    }
    Vec2 measured = font->Measure(text, 15.0f, box.w);
    CHECK_NEAR(layout.Extent().x, measured.x, 1e-4f);
    CHECK_NEAR(layout.Extent().y, measured.y, 1e-4f);

    CHECK(layout.Update(font, 16.0f, text, box.w));  // size changed
    CHECK(layout.Update(font, 16.0f, "other", box.w));
    CHECK(layout.Update(font, 16.0f, "other", 0.0f));
    CHECK(layout.Lines().size() == 1);
    CHECK_NEAR(layout.Extent().x, font->MeasureWidth("other", 16.0f), 1e-4f);

    // Ellipsis from a layout cuts like the immediate path.
    a.Reset();
    b.Reset();
    const std::string_view longText = "Some long text that will not fit";
    o = {};
    o.ellipsis = true;
    a.Text(font, 14.0f, Rect(0, 0, 90, 20), longText, Colors::White, o);
    layout.Set(font, 14.0f, longText);
    b.Text(layout, Rect(0, 0, 90, 20), Colors::White, o);
    CHECK(a.Vertices().size() == b.Vertices().size());
    CHECK(a.Vertices().size() < 4 * 26);

    // A tall box still respects maxLines. Compare with the same two lines
    // constrained by the height of a box, including the forced ellipsis.
    a.Reset();
    b.Reset();
    o.wrap = true;
    layout.Set(font, 14.0f, "First\nSecond\nThird", 150.0f);
    REQUIRE(layout.Lines().size() == 3);
    b.Text(layout, Rect(0, 0, 150, layout.LineHeight() * 2), Colors::White, o);
    o.maxLines = 2;
    a.Text(layout, Rect(0, 0, 150, layout.LineHeight() * 4), Colors::White, o);
    REQUIRE(!a.Vertices().empty() && a.Vertices().size() == b.Vertices().size());
    for (size_t i = 0; i < a.Vertices().size(); ++i) {
        CHECK_NEAR(a.Vertices()[i].pos.x, b.Vertices()[i].pos.x, 1e-4f);
        CHECK_NEAR(a.Vertices()[i].pos.y, b.Vertices()[i].pos.y, 1e-4f);
    }
}
