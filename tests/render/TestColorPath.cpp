#include "TestFramework.h"

#include "ideX/core/Color.h"
#include "ideX/render/Path.h"

using namespace ideX;

namespace {
// Deterministic pseudo-random colors.
struct Rng {
    u32 s = 12345;
    float Next() {
        s = s * 1664525u + 1013904223u;
        return float(s >> 8) / float(1u << 24);
    }
};

bool Near(const Color& a, const Color& b, float eps) {
    return std::fabs(a.r - b.r) <= eps && std::fabs(a.g - b.g) <= eps && std::fabs(a.b - b.b) <= eps &&
           std::fabs(a.a - b.a) <= eps;
}
} // namespace

TEST(ColorRGBA8RoundTrip) {
    for (int v = 0; v < 256; ++v) {
        RGBA8 c{u8(v), u8(255 - v), u8((v * 7) & 255), u8((v * 13) & 255)};
        CHECK(Color(c).ToRGBA8() == c);
        CHECK(RGBA8::FromHex(c.ToHex()) == c);
    }
    CHECK(Color::Hex("#ff8000").ToRGBA8() == (RGBA8{255, 128, 0, 255}));
    CHECK(Color::FromBytes(1, 2, 3).PackRGBA() == 0xFF030201u);  // byte 0 = R
}

TEST(ColorSpaceRoundTrips) {
    Rng rng;
    for (int i = 0; i < 500; ++i) {
        Color c(rng.Next(), rng.Next(), rng.Next(), rng.Next());
        CHECK(Near(Color(c.ToHSV()), c, 1e-4f));
        CHECK(Near(Color(c.ToHSL()), c, 1e-4f));
        CHECK(Near(Color(c.ToOklab()), c, 1e-3f));
        CHECK(Near(Color(c.ToOklch()), c, 1e-3f));
        Color lin = c.ToLinear();
        CHECK(Near(Color::FromLinear(lin.r, lin.g, lin.b, lin.a), c, 1e-4f));
    }
}

TEST(ColorMixEndpoints) {
    Color a = Colors::Red, b = Colors::Blue;
    for (ColorSpace s : {ColorSpace::sRGB, ColorSpace::LinearRGB, ColorSpace::HSV, ColorSpace::HSL, ColorSpace::Oklab,
                         ColorSpace::Oklch}) {
        CHECK(Near(Color::Mix(a, b, 0.0f, s), a, 2e-3f));
        CHECK(Near(Color::Mix(a, b, 1.0f, s), b, 2e-3f));
    }
}

TEST(PathFlattenRect) {
    Path p;
    p.AddRect({10, 20, 30, 40});
    std::vector<Path::Contour> out;
    p.Flatten(out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].closed);
    CHECK(out[0].points.size() == 4);
    CHECK(p.Bounds() == Rect(10, 20, 30, 40));
}

TEST(PathFlattenCircleTolerance) {
    Path p;
    p.AddCircle({50, 50}, 40);
    std::vector<Path::Contour> coarse, fine;
    p.Flatten(coarse, 1.0f);
    p.Flatten(fine, 0.05f);
    REQUIRE(coarse.size() == 1 && fine.size() == 1);
    CHECK(coarse[0].closed);
    CHECK(fine[0].points.size() > coarse[0].points.size());
    for (const auto* c : {&coarse[0], &fine[0]}) {
        for (Vec2 v : c->points) CHECK_NEAR(Vec2::Distance(v, {50, 50}), 40.0f, 0.05f);  // vertices on the curve
        // Chord midpoints stay within the tolerance (+ cubic approximation error).
        float tol = c == &coarse[0] ? 1.0f : 0.05f;
        for (size_t i = 0; i < c->points.size(); ++i) {
            Vec2 m = (c->points[i] + c->points[(i + 1) % c->points.size()]) * 0.5f;
            CHECK(40.0f - Vec2::Distance(m, {50, 50}) <= tol + 0.02f);
        }
    }
}

TEST(PathArcEndpointsAndSubpaths) {
    Path p;
    p.Arc({0, 0}, 10, 0.0f, kPi * 0.5f);  // clockwise on screen: (10,0) -> (0,10)
    p.MoveTo({100, 100}).LineTo({110, 100}).QuadTo({120, 100}, {120, 110});
    std::vector<Path::Contour> out;
    p.Flatten(out);
    REQUIRE(out.size() == 2);
    CHECK_NEAR(out[0].points.front().x, 10.0f, 1e-4f);
    CHECK_NEAR(out[0].points.back().y, 10.0f, 1e-4f);
    CHECK(!out[0].closed && !out[1].closed);
    CHECK_NEAR(out[1].points.back().x, 120.0f, 1e-4f);
    CHECK_NEAR(out[1].points.back().y, 110.0f, 1e-4f);
}
