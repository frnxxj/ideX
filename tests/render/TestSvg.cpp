#include "TestFramework.h"

#include "ideX/render/DrawList.h"
#include "ideX/render/Svg.h"

#include <filesystem>
#include <fstream>

using namespace ideX;

namespace {

// 24x12 viewBox drawn at 48x24: everything in image space is scaled by 2.
constexpr const char* kDoc = R"svg(<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="48" height="24" viewBox="0 0 24 12">
  <defs>
    <linearGradient id="lin" x1="0" y1="0" x2="1" y2="0">
      <stop offset="0" stop-color="#000000"/>
      <stop offset="1" stop-color="#ffffff"/>
    </linearGradient>
    <radialGradient id="rad" gradientUnits="userSpaceOnUse" cx="18" cy="6" r="2"
                    gradientTransform="translate(18 6) scale(2 1) translate(-18 -6)">
      <stop offset="0" stop-color="#ff0000"/>
      <stop offset="0.5" stop-color="#00ff00" stop-opacity="0.5"/>
      <stop offset="1" stop-color="#0000ff"/>
    </radialGradient>
  </defs>
  <rect id="solid" x="1" y="1" width="10" height="4" fill="#ff8000"/>
  <path d="M1 6 H11 V11 H1 Z M3 8 H9 V10 H3 Z" fill="#00ff00" fill-opacity="0.5" fill-rule="evenodd"/>
  <rect x="13" y="1" width="10" height="4" fill="url(#lin)"/>
  <ellipse cx="18" cy="8" rx="4" ry="3" fill="url(#rad)" stroke="currentColor" stroke-width="0.5"
           stroke-linecap="round" stroke-linejoin="bevel" stroke-dasharray="1 0.5"/>
  <g opacity="0.5"><line x1="0" y1="0" x2="24" y2="12" stroke="#123456" stroke-width="1"/></g>
  <circle cx="1" cy="1" r="1" fill="#ffffff" display="none"/>
  <rect width="5" height="5" fill="none"/>
</svg>)svg";

// Typical single-color icon: stroke-only outline plus a filled dot, both in currentColor.
constexpr const char* kIcon = R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none"
  stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">
  <path d="M3 12 L12 3 L21 12 L12 21 Z"/>
  <circle cx="12" cy="12" r="2" fill="currentColor" stroke="none"/>
</svg>)svg";

bool Near(const Color& a, const Color& b, float eps = 0.003f) {
    return std::fabs(a.r - b.r) <= eps && std::fabs(a.g - b.g) <= eps && std::fabs(a.b - b.b) <= eps &&
           std::fabs(a.a - b.a) <= eps;
}

float LinearT(const Paint& p, Vec2 at) {
    Vec2 d = p.p1 - p.p0;
    return Vec2::Dot(at - p.p0, d) / d.LengthSq();
}

Rect VertexBounds(const DrawList& dl) {
    Vec2 mn(1e9f), mx(-1e9f);
    for (const DrawVertex& v : dl.Vertices()) {
        mn = Vec2::Min(mn, v.pos);
        mx = Vec2::Max(mx, v.pos);
    }
    return Rect::FromMinMax(mn, mx);
}

} // namespace

TEST(SvgParseShapesAndSize) {
    SvgImage img;
    REQUIRE(img.LoadFromMemory(kDoc));
    CHECK(img.IsValid());
    CHECK_NEAR(img.Size().x, 48.0f, 1e-4f);
    CHECK_NEAR(img.Size().y, 24.0f, 1e-4f);
    CHECK(img.ViewBox() == Rect(0.0f, 0.0f, 24.0f, 12.0f));
    // Hidden (display:none) and unpainted elements are skipped.
    REQUIRE(img.Shapes().size() == 5);

    const SvgShape& solid = img.Shapes()[0];
    CHECK(solid.id == "solid");
    CHECK(solid.hasFill && !solid.hasStroke);
    CHECK(!solid.fill.IsGradient());
    CHECK(Near(solid.fill.color, Color::Hex(0xFF8000u)));
    CHECK(solid.fillRule == FillRule::NonZero);
    CHECK_NEAR(solid.bounds.x, 2.0f, 1e-3f);
    CHECK_NEAR(solid.bounds.w, 20.0f, 1e-3f);
    CHECK_NEAR(solid.bounds.h, 8.0f, 1e-3f);

    const SvgShape& holed = img.Shapes()[1];
    CHECK(holed.fillRule == FillRule::EvenOdd);
    CHECK(Near(holed.fill.color, Color(0.0f, 1.0f, 0.0f, 0.5f)));
    std::vector<Path::Contour> contours;
    holed.path.Flatten(contours);
    CHECK(contours.size() == 2);
}

TEST(SvgGradientsAndStrokes) {
    SvgImage img;
    REQUIRE(img.LoadFromMemory(kDoc));
    REQUIRE(img.Shapes().size() == 5);

    // objectBoundingBox linear gradient across the rect (x 13..23 in the viewBox, 26..46 in image space).
    const Paint& lin = img.Shapes()[2].fill;
    REQUIRE(lin.type == PaintType::Linear);
    CHECK(lin.stopCount == 2);
    CHECK(Near(lin.stops[0].color, Colors::Black) && Near(lin.stops[1].color, Colors::White));
    CHECK_NEAR(LinearT(lin, {26.0f, 3.0f}), 0.0f, 1e-3f);
    CHECK_NEAR(LinearT(lin, {46.0f, 9.0f}), 1.0f, 1e-3f);
    CHECK_NEAR(LinearT(lin, {36.0f, 0.0f}), 0.5f, 1e-3f);

    // userSpaceOnUse radial gradient stretched by gradientTransform into a 2:1 ellipse.
    const SvgShape& ell = img.Shapes()[3];
    const Paint& rad = ell.fill;
    REQUIRE(rad.type == PaintType::Radial);
    CHECK(rad.stopCount == 3);
    CHECK(Near(rad.stops[1].color, Color(0.0f, 1.0f, 0.0f, 0.5f)));
    CHECK_NEAR(rad.p0.x, 36.0f, 1e-3f);
    CHECK_NEAR(rad.p0.y, 12.0f, 1e-3f);
    CHECK_NEAR(rad.p1.x, 8.0f, 1e-3f);
    CHECK_NEAR(rad.p1.y, 4.0f, 1e-3f);
    CHECK_NEAR(std::sin(rad.angle), 0.0f, 1e-4f);

    CHECK(ell.hasStroke && ell.strokeCurrentColor && !ell.fillCurrentColor);
    CHECK_NEAR(ell.strokeStyle.width, 1.0f, 1e-4f);
    CHECK(ell.strokeStyle.cap == LineCap::Round);
    CHECK(ell.strokeStyle.join == LineJoin::Bevel);
    REQUIRE(ell.strokeStyle.dashCount == 2);
    CHECK_NEAR(ell.strokeStyle.dashes[0], 2.0f, 1e-4f);
    CHECK_NEAR(ell.strokeStyle.dashes[1], 1.0f, 1e-4f);

    const SvgShape& line = img.Shapes()[4];
    CHECK(line.hasStroke);
    CHECK(Near(line.stroke.color, Color::Hex(0x123456u)));
    CHECK_NEAR(line.opacity, 0.5f, 1e-4f);
}

TEST(SvgInvalidInput) {
    SvgImage img;
    CHECK(!img.LoadFromMemory("this is not an svg"));
    CHECK(!img.IsValid());
    CHECK(img.Shapes().empty());
    CHECK(!img.LoadFromFile("does/not/exist.svg"));
    CHECK(SvgImage::FromMemory("") == nullptr);
    // An empty document with a size is valid.
    CHECK(img.LoadFromMemory(R"(<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"></svg>)"));
    CHECK(img.Shapes().empty());
}

TEST(SvgCurrentColorIcon) {
    SvgImage icon;
    REQUIRE(icon.LoadFromMemory(kIcon));
    CHECK_NEAR(icon.Size().x, 24.0f, 1e-4f);
    REQUIRE(icon.Shapes().size() == 2);
    const SvgShape& outline = icon.Shapes()[0];
    CHECK(!outline.hasFill && outline.hasStroke && outline.strokeCurrentColor);
    CHECK(outline.strokeStyle.join == LineJoin::Round);
    const SvgShape& dot = icon.Shapes()[1];
    CHECK(dot.hasFill && !dot.hasStroke && dot.fillCurrentColor);
}

TEST(SvgDrawCachesMeshesPerScale) {
    SvgImage icon;
    REQUIRE(icon.LoadFromMemory(kIcon));
    DrawList dl;
    dl.Reset(1.0f);
    dl.Svg(icon, {0.0f, 0.0f, 48.0f, 48.0f});
    REQUIRE(!dl.Prims().empty());
    CHECK(dl.Prims().size() == 2);
    CHECK(icon.CachedScaleCount() == 1);
    size_t vertices = dl.Vertices().size();
    Rect b = VertexBounds(dl);
    CHECK(b.x > -1.0f && b.y > -1.0f && b.Right() < 49.0f && b.Bottom() < 49.0f);
    CHECK(b.x < 6.0f && b.Right() > 42.0f);  // the outline spans 3..21 of 24 (+ half the stroke)

    // A slightly different size reuses the cached meshes; doubling it tessellates a new set.
    dl.Reset(1.0f);
    dl.Svg(icon, {10.0f, 10.0f, 50.0f, 50.0f});
    CHECK(icon.CachedScaleCount() == 1);
    CHECK(dl.Vertices().size() == vertices);
    dl.Reset(2.0f);
    dl.Svg(icon, {0.0f, 0.0f, 48.0f, 48.0f});
    CHECK(icon.CachedScaleCount() == 2);
    dl.Reset(1.0f);
    dl.Svg(icon, {0.0f, 0.0f, 48.0f, 48.0f});
    CHECK(icon.CachedScaleCount() == 2);
    CHECK(dl.Vertices().size() == vertices);
}

TEST(SvgDrawColorsAndFit) {
    SvgImage icon;
    REQUIRE(icon.LoadFromMemory(kIcon));
    DrawList dl;

    // currentColor comes from the options; tint overrides every color.
    SvgDrawOptions opt;
    opt.currentColor = Color(0.0f, 0.0f, 1.0f);
    dl.Reset(1.0f);
    dl.Svg(icon, {0.0f, 0.0f, 24.0f, 24.0f}, opt);
    REQUIRE(dl.Prims().size() == 2);
    for (const GpuPrim& g : dl.Prims()) {
        CHECK_NEAR(g.color[2], 1.0f, 1e-4f);
        CHECK_NEAR(g.color[0], 0.0f, 1e-4f);
    }
    opt.tint = Color(1.0f, 0.0f, 0.0f, 0.5f);
    opt.opacity = 0.5f;
    dl.Reset(1.0f);
    dl.Svg(icon, {0.0f, 0.0f, 24.0f, 24.0f}, opt);
    REQUIRE(dl.Prims().size() == 2);
    for (const GpuPrim& g : dl.Prims()) {
        CHECK_NEAR(g.color[0], 1.0f, 1e-4f);
        CHECK_NEAR(g.color[2], 0.0f, 1e-4f);
        CHECK_NEAR(g.color[3], 0.25f, 1e-4f);
    }

    // Contain centers a square image in a wide box; Stretch fills it.
    dl.Reset(1.0f);
    dl.Svg(icon, {0.0f, 0.0f, 96.0f, 48.0f});
    Rect b = VertexBounds(dl);
    CHECK(b.x > 24.0f && b.Right() < 72.0f);
    dl.Reset(1.0f);
    dl.Svg(icon, {0.0f, 0.0f, 96.0f, 48.0f}, {.fit = SvgFit::Stretch});
    b = VertexBounds(dl);
    CHECK(b.x < 14.0f && b.Right() > 82.0f);
    // Cover clips to the box.
    dl.Reset(1.0f);
    dl.Svg(icon, {0.0f, 0.0f, 96.0f, 48.0f}, {.fit = SvgFit::Cover});
    REQUIRE(!dl.Prims().empty());
    CHECK_NEAR(dl.Prims()[0].clip[3], 48.0f, 1e-4f);
}

TEST(SvgFillRuleReachesTessellation) {
    // The same self-crossing star with both rules: non-zero fills the center pentagon too.
    auto doc = [](const char* rule) {
        return std::string(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100">)"
                           R"(<path d="M50 0 L79.4 90.5 L2.4 34.5 L97.6 34.5 L20.6 90.5 Z" fill-rule=")") +
               rule + R"("/></svg>)";
    };
    SvgImage evenOdd, nonZero;
    REQUIRE(evenOdd.LoadFromMemory(doc("evenodd")));
    REQUIRE(nonZero.LoadFromMemory(doc("nonzero")));
    CHECK(evenOdd.Shapes()[0].fillRule == FillRule::EvenOdd);
    CHECK(nonZero.Shapes()[0].fillRule == FillRule::NonZero);

    // Point-in-mesh test on the emitted triangles (center of the star).
    auto covered = [](const DrawList& dl, Vec2 p) {
        const auto& v = dl.Vertices();
        const auto& idx = dl.Indices();
        for (size_t i = 0; i + 2 < idx.size(); i += 3) {
            Vec2 a = v[idx[i]].pos, b = v[idx[i + 1]].pos, c = v[idx[i + 2]].pos;
            float area = Vec2::Cross(b - a, c - a);
            if (std::fabs(area) < 1e-6f) continue;
            float s = area > 0 ? 1.0f : -1.0f;
            if (Vec2::Cross(b - a, p - a) * s > 0 && Vec2::Cross(c - b, p - b) * s > 0 && Vec2::Cross(a - c, p - c) * s > 0)
                return true;
        }
        return false;
    };
    DrawList dl;
    dl.Reset(1.0f);
    dl.Svg(evenOdd, {0.0f, 0.0f, 100.0f, 100.0f});
    CHECK(!covered(dl, {50.1f, 50.2f}));
    CHECK(covered(dl, {50.1f, 12.0f}));
    dl.Reset(1.0f);
    dl.Svg(nonZero, {0.0f, 0.0f, 100.0f, 100.0f});
    CHECK(covered(dl, {50.1f, 50.2f}));
    CHECK(covered(dl, {50.1f, 12.0f}));
}

TEST(SvgLoadFromFile) {
    std::filesystem::path path = std::filesystem::temp_directory_path() / "ideX_test_icon.svg";
    {
        std::ofstream out(path, std::ios::binary);
        out << kIcon;
    }
    auto icon = SvgImage::FromFile(reinterpret_cast<const char*>(path.u8string().c_str()));
    std::filesystem::remove(path);
    REQUIRE(icon != nullptr);
    CHECK(icon->Shapes().size() == 2);
    CHECK_NEAR(icon->Size().y, 24.0f, 1e-4f);
}
