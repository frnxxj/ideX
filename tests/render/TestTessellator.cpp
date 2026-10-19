#include "TestFramework.h"

#include "render/Tessellator.h"

using namespace ideX;

namespace {

bool AllFinite(const Tessellator& t) {
    for (const TessVertex& v : t.vertices)
        if (!std::isfinite(v.pos.x) || !std::isfinite(v.pos.y) || !std::isfinite(v.alpha)) return false;
    return true;
}

bool IndicesValid(const Tessellator& t) {
    if (t.indices.size() % 3 != 0) return false;
    for (u32 i : t.indices)
        if (i >= t.vertices.size()) return false;
    return true;
}

size_t TriCount(const Tessellator& t) { return t.indices.size() / 3; }

// Number of (non-degenerate) triangles strictly containing `p`.
int Coverage(const Tessellator& t, Vec2 p) {
    int count = 0;
    for (size_t i = 0; i + 2 < t.indices.size(); i += 3) {
        Vec2 a = t.vertices[t.indices[i]].pos, b = t.vertices[t.indices[i + 1]].pos, c = t.vertices[t.indices[i + 2]].pos;
        float area = Vec2::Cross(b - a, c - a);
        if (std::fabs(area) < 1e-6f) continue;
        float s = area > 0 ? 1.0f : -1.0f;
        float w0 = Vec2::Cross(b - a, p - a) * s, w1 = Vec2::Cross(c - b, p - b) * s, w2 = Vec2::Cross(a - c, p - c) * s;
        if (w0 > 1e-5f && w1 > 1e-5f && w2 > 1e-5f) ++count;
    }
    return count;
}

int MaxCoverage(const Tessellator& t, Rect area, float step) {
    int maxCount = 0;
    for (float y = area.y + 0.0123f; y < area.Bottom(); y += step)
        for (float x = area.x + 0.0371f; x < area.Right(); x += step) maxCount = std::max(maxCount, Coverage(t, {x, y}));
    return maxCount;
}

// Same, skipping discs around points where two filled regions touch: their AA fringes overlap there
// (as two separately drawn shapes would).
int MaxCoverageAway(const Tessellator& t, Rect area, float step, std::initializer_list<Vec2> avoid, float radius) {
    int maxCount = 0;
    for (float y = area.y + 0.0123f; y < area.Bottom(); y += step)
        for (float x = area.x + 0.0371f; x < area.Right(); x += step) {
            bool skip = false;
            for (Vec2 a : avoid) skip = skip || Vec2::Distance(a, {x, y}) < radius;
            if (!skip) maxCount = std::max(maxCount, Coverage(t, {x, y}));
        }
    return maxCount;
}

float DistToSegment(Vec2 p, Vec2 a, Vec2 b) {
    Vec2 ab = b - a;
    float t = Saturate(Vec2::Dot(p - a, ab) / ab.LengthSq());
    return Vec2::Distance(p, a + ab * t);
}

Rect Bounds(const Tessellator& t) {
    Vec2 mn(1e9f), mx(-1e9f);
    for (const TessVertex& v : t.vertices) {
        mn = Vec2::Min(mn, v.pos);
        mx = Vec2::Max(mx, v.pos);
    }
    return Rect::FromMinMax(mn, mx);
}

void StrokeOne(Tessellator& t, std::span<const Vec2> pts, bool closed, const StrokeStyle& s, float aa = 1.0f) {
    t.Clear();
    TessContour c{pts, closed};
    t.Stroke({&c, 1}, s, aa, 0.25f);
}

void FillContours(Tessellator& t, std::initializer_list<std::span<const Vec2>> rings, float aa = 1.0f,
                  FillRule rule = FillRule::EvenOdd) {
    t.Clear();
    std::vector<TessContour> cs;
    for (auto r : rings) cs.push_back({r, true});
    t.Fill(cs, aa, rule);
}

} // namespace

TEST(StrokeSingleSegmentCounts) {
    Tessellator t;
    const Vec2 pts[] = {{0, 0}, {100, 0}};
    StrokeOne(t, pts, false, StrokeStyle(10.0f, LineCap::Butt));
    CHECK(AllFinite(t) && IndicesValid(t));
    CHECK(TriCount(t) == 10);  // 3 body quads + 2 cap fringe quads
    Rect b = Bounds(t);
    CHECK_NEAR(b.x, -0.5f, 1e-4f);
    CHECK_NEAR(b.Right(), 100.5f, 1e-4f);
    CHECK_NEAR(b.y, -5.5f, 1e-4f);
    CHECK_NEAR(b.Bottom(), 5.5f, 1e-4f);

    StrokeOne(t, pts, false, StrokeStyle(10.0f, LineCap::Square));
    CHECK_NEAR(Bounds(t).x, -5.5f, 1e-4f);
    StrokeOne(t, pts, false, StrokeStyle(10.0f, LineCap::Round));
    CHECK(AllFinite(t) && IndicesValid(t));
    CHECK(TriCount(t) > 10);
    CHECK_NEAR(Bounds(t).x, -5.5f, 0.05f);
}

TEST(StrokeJoinsDoNotOverlap) {
    Tessellator t;
    for (LineJoin join : {LineJoin::Miter, LineJoin::Bevel, LineJoin::Round}) {
        for (float deg : {20.0f, 90.0f, 135.0f, 170.0f, -60.0f, -120.0f}) {
            float a = Radians(deg);
            const Vec2 pts[] = {{0, 0}, {100, 0}, {100 + 100 * std::cos(a), 100 * std::sin(a)}};
            StrokeStyle s(10.0f, LineCap::Butt, join);
            StrokeOne(t, pts, false, s);
            CHECK(AllFinite(t) && IndicesValid(t));
            // Every sample is covered by at most one triangle: translucent strokes blend once.
            Rect area(85, -15, 30, 30);
            CHECK(MaxCoverage(t, area, 0.29f) == 1);
            CHECK(Coverage(t, {100.013f, 0.021f}) == 1);  // right at the join
            CHECK(Coverage(t, {50, 0.01f}) == 1);
            // No gaps: points well inside the stroke are covered (near the outer corner only where
            // every join type covers: inside the bevel chord).
            float chord = 5.0f * std::cos(std::fabs(a) * 0.5f) - 1.0f;
            int gaps = 0;
            for (float y = -20.0f + 0.0123f; y < 20.0f; y += 0.43f) {
                for (float x = 80.0f + 0.0371f; x < 120.0f; x += 0.43f) {
                    Vec2 q(x, y);
                    float dist = std::min(DistToSegment(q, pts[0], pts[1]), DistToSegment(q, pts[1], pts[2]));
                    float toJoin = Vec2::Distance(q, pts[1]);
                    bool mustCover = dist < 4.0f && (toJoin > 5.0f || toJoin < chord);
                    if (mustCover && Coverage(t, q) != 1) ++gaps;
                }
            }
            CHECK(gaps == 0);
        }
    }
}

TEST(StrokeClosedPolygonCoverage) {
    Tessellator t;
    const Vec2 pts[] = {{0, 0}, {50, 0}, {50, 50}, {0, 50}};
    for (LineJoin join : {LineJoin::Miter, LineJoin::Round, LineJoin::Bevel}) {
        StrokeOne(t, pts, true, StrokeStyle(6.0f, LineCap::Butt, join));
        CHECK(AllFinite(t) && IndicesValid(t));
        CHECK(MaxCoverage(t, {-6, -6, 62, 62}, 0.37f) == 1);
        CHECK(Coverage(t, {25, 25}) == 0);  // hollow inside
        CHECK(Coverage(t, {0.01f, 0.02f}) == 1);
    }
}

TEST(StrokeThinLineFadesInsteadOfThinning) {
    Tessellator t;
    const Vec2 pts[] = {{0, 0}, {10, 10}};
    StrokeOne(t, pts, false, StrokeStyle(0.25f));
    CHECK(AllFinite(t) && IndicesValid(t));
    float maxAlpha = 0.0f;
    for (const TessVertex& v : t.vertices) maxAlpha = std::max(maxAlpha, v.alpha);
    CHECK_NEAR(maxAlpha, 0.25f, 1e-5f);
}

TEST(StrokeDashesAndTrim) {
    Tessellator t;
    const Vec2 pts[] = {{0, 0}, {100, 0}};
    StrokeStyle s(2.0f);
    s.Dash({10, 10});
    StrokeOne(t, pts, false, s);
    CHECK(AllFinite(t) && IndicesValid(t));
    CHECK(TriCount(t) == 5 * 10);  // five dashes

    StrokeStyle trimmed(2.0f);
    trimmed.Trim(0.25f, 0.5f);
    StrokeOne(t, pts, false, trimmed);
    Rect b = Bounds(t);
    CHECK_NEAR(b.x, 24.5f, 1e-3f);
    CHECK_NEAR(b.Right(), 50.5f, 1e-3f);

    // Wrapping trim on a closed contour stays one piece.
    const Vec2 sq[] = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};
    StrokeStyle wrap(1.0f);
    wrap.Trim(0.875f, 0.125f);
    StrokeOne(t, sq, true, wrap);
    CHECK(AllFinite(t) && IndicesValid(t));
    CHECK(TriCount(t) == 2 * 6 + 2 * 2);  // 2 segments through the corner (0,0) sharing a miter, 2 caps

    // Zero-length dashes with round caps become dots.
    StrokeStyle dots(4.0f, LineCap::Round);
    dots.Dash({0, 10});
    StrokeOne(t, pts, false, dots);
    CHECK(AllFinite(t) && IndicesValid(t));
    CHECK(TriCount(t) > 10 * 8);
}

TEST(StrokeDegenerateInput) {
    Tessellator t;
    const Vec2 same[] = {{5, 5}, {5, 5}, {5, 5}};
    StrokeOne(t, same, false, StrokeStyle(4.0f, LineCap::Butt));
    CHECK(t.indices.empty());
    StrokeOne(t, same, false, StrokeStyle(4.0f, LineCap::Round));
    CHECK(AllFinite(t) && IndicesValid(t) && !t.indices.empty());
    const Vec2 back[] = {{0, 0}, {10, 0}, {0, 0}};  // 180 degree turn
    for (LineJoin j : {LineJoin::Miter, LineJoin::Bevel, LineJoin::Round}) {
        StrokeOne(t, back, false, StrokeStyle(4.0f, LineCap::Butt, j));
        CHECK(AllFinite(t) && IndicesValid(t));
    }
    const Vec2 nan[] = {{0, 0}, {std::nanf(""), 1}, {10, 0}};
    StrokeOne(t, nan, false, StrokeStyle(2.0f));
    CHECK(AllFinite(t) && IndicesValid(t));
}

TEST(FillConvexFan) {
    Tessellator t;
    const Vec2 sq[] = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};
    FillContours(t, {sq});
    CHECK(AllFinite(t) && IndicesValid(t));
    CHECK(TriCount(t) == 2 + 8);  // fan + fringe strip
    CHECK(MaxCoverage(t, {-1, -1, 12, 12}, 0.31f) == 1);
    CHECK(Coverage(t, {5.03f, 4.91f}) == 1);
    Rect b = Bounds(t);
    CHECK_NEAR(b.x, -0.5f, 1e-4f);
    CHECK_NEAR(b.Right(), 10.5f, 1e-4f);
    // Orientation does not matter.
    const Vec2 ccw[] = {{0, 0}, {0, 10}, {10, 10}, {10, 0}};
    FillContours(t, {ccw});
    CHECK_NEAR(Bounds(t).x, -0.5f, 1e-4f);
}

TEST(FillConcaveAndHoles) {
    Tessellator t;
    const Vec2 ell[] = {{0, 0}, {20, 0}, {20, 10}, {10, 10}, {10, 20}, {0, 20}};
    FillContours(t, {ell});
    CHECK(AllFinite(t) && IndicesValid(t));
    CHECK(TriCount(t) == 4 + 12);
    CHECK(Coverage(t, {15, 15}) == 0);
    CHECK(Coverage(t, {5, 15}) == 1);
    CHECK(MaxCoverage(t, {-1, -1, 22, 22}, 0.33f) == 1);

    // Square with a square hole and an island inside the hole (even-odd).
    const Vec2 outer[] = {{0, 0}, {30, 0}, {30, 30}, {0, 30}};
    const Vec2 hole[] = {{5, 5}, {25, 5}, {25, 25}, {5, 25}};
    const Vec2 island[] = {{12, 12}, {18, 12}, {18, 18}, {12, 18}};
    FillContours(t, {outer, hole, island});
    CHECK(AllFinite(t) && IndicesValid(t));
    CHECK(Coverage(t, {2.5f, 15}) == 1);
    CHECK(Coverage(t, {8, 8}) == 0);
    CHECK(Coverage(t, {15.03f, 14.91f}) == 1);
    CHECK(MaxCoverage(t, {-1, -1, 32, 32}, 0.41f) == 1);
}

TEST(FillDegenerate) {
    Tessellator t;
    const Vec2 line[] = {{0, 0}, {10, 0}, {20, 0}};
    FillContours(t, {line});
    CHECK(t.indices.empty());
    const Vec2 two[] = {{0, 0}, {10, 0}};
    FillContours(t, {two});
    CHECK(t.indices.empty());
}

TEST(FillBowTieResolvesCrossing) {
    Tessellator t;
    const Vec2 bow[] = {{0, 0}, {20, 20}, {20, 0}, {0, 20}};  // two triangles meeting at (10, 10)
    for (FillRule rule : {FillRule::EvenOdd, FillRule::NonZero}) {
        FillContours(t, {bow}, 1.0f, rule);
        CHECK(AllFinite(t) && IndicesValid(t));
        CHECK(Coverage(t, {3.03f, 10.01f}) == 1);   // left lobe
        CHECK(Coverage(t, {17.03f, 10.01f}) == 1);  // right lobe
        CHECK(Coverage(t, {10.03f, 3.01f}) == 0);   // top notch
        CHECK(Coverage(t, {10.03f, 17.01f}) == 0);  // bottom notch
        CHECK(MaxCoverageAway(t, {-1, -1, 22, 22}, 0.37f, {{10, 10}}, 2.5f) == 1);
    }
}

TEST(FillRuleSelfOverlappingStar) {
    // Pentagram {5/2} as one self-crossing contour: the center pentagon has winding 2.
    Tessellator t;
    std::vector<Vec2> star;
    for (int i = 0; i < 5; ++i) star.push_back(Vec2::FromAngle(-kPi * 0.5f + float(i) * kTau * 2.0f / 5.0f, 50.0f));
    const Vec2 center{0.13f, 0.27f};
    const Rect area{-52, -52, 104, 104};
    auto spike = [](int i) { return Vec2::FromAngle(-kPi * 0.5f + float(i) * kTau / 5.0f, 32.0f) + Vec2(0.011f, 0.017f); };

    FillContours(t, {star}, 1.0f, FillRule::EvenOdd);
    CHECK(AllFinite(t) && IndicesValid(t));
    CHECK(Coverage(t, center) == 0);
    for (int i = 0; i < 5; ++i) CHECK(Coverage(t, spike(i)) == 1);
    // The spikes touch at the corners of the center pentagon.
    auto corner = [](int i) { return Vec2::FromAngle(-kPi * 0.5f + kTau / 10.0f + float(i) * kTau / 5.0f, 19.1f); };
    CHECK(MaxCoverageAway(t, area, 0.93f, {corner(0), corner(1), corner(2), corner(3), corner(4)}, 5.0f) == 1);

    FillContours(t, {star}, 1.0f, FillRule::NonZero);
    CHECK(AllFinite(t) && IndicesValid(t));
    CHECK(Coverage(t, center) == 1);
    for (int i = 0; i < 5; ++i) CHECK(Coverage(t, spike(i)) == 1);
    CHECK(MaxCoverage(t, area, 0.93f) == 1);
    CHECK(Coverage(t, Vec2::FromAngle(-kPi * 0.5f + kTau / 10.0f, 35.0f)) == 0);  // between two spikes
}

TEST(FillRuleOverlappingAndNestedContours) {
    Tessellator t;
    // Two overlapping squares drawn in the same direction: union with non-zero, overlap cut out with even-odd.
    const Vec2 a[] = {{0, 0}, {20, 0}, {20, 20}, {0, 20}};
    const Vec2 b[] = {{10, 10}, {30, 10}, {30, 30}, {10, 30}};
    FillContours(t, {a, b}, 1.0f, FillRule::NonZero);
    CHECK(AllFinite(t) && IndicesValid(t));
    CHECK(Coverage(t, {15.03f, 15.01f}) == 1);
    CHECK(Coverage(t, {5.03f, 5.01f}) == 1);
    CHECK(Coverage(t, {25.03f, 25.01f}) == 1);
    CHECK(Coverage(t, {25.03f, 5.01f}) == 0);
    CHECK(MaxCoverage(t, {-1, -1, 32, 32}, 0.41f) == 1);
    FillContours(t, {a, b}, 1.0f, FillRule::EvenOdd);
    CHECK(Coverage(t, {15.03f, 15.01f}) == 0);
    CHECK(Coverage(t, {5.03f, 5.01f}) == 1);
    CHECK(Coverage(t, {25.03f, 25.01f}) == 1);
    CHECK(MaxCoverageAway(t, {-1, -1, 32, 32}, 0.41f, {{20, 10}, {10, 20}}, 2.0f) == 1);  // L shapes touch

    // Nested squares (no crossings): same direction -> solid with non-zero, opposite -> hole.
    const Vec2 outer[] = {{0, 0}, {30, 0}, {30, 30}, {0, 30}};
    const Vec2 innerSame[] = {{10, 10}, {20, 10}, {20, 20}, {10, 20}};
    const Vec2 innerOpposite[] = {{10, 10}, {10, 20}, {20, 20}, {20, 10}};
    FillContours(t, {outer, innerSame}, 1.0f, FillRule::NonZero);
    CHECK(Coverage(t, {15.03f, 15.01f}) == 1);
    CHECK(Coverage(t, {5.03f, 5.01f}) == 1);
    CHECK(MaxCoverage(t, {-1, -1, 32, 32}, 0.41f) == 1);
    FillContours(t, {outer, innerOpposite}, 1.0f, FillRule::NonZero);
    CHECK(Coverage(t, {15.03f, 15.01f}) == 0);
    CHECK(Coverage(t, {5.03f, 5.01f}) == 1);
    CHECK(MaxCoverage(t, {-1, -1, 32, 32}, 0.41f) == 1);
    FillContours(t, {outer, innerSame}, 1.0f, FillRule::EvenOdd);
    CHECK(Coverage(t, {15.03f, 15.01f}) == 0);
    CHECK(Coverage(t, {5.03f, 5.01f}) == 1);
}
