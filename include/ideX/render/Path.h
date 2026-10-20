#pragma once

#include "ideX/core/Math.h"

#include <array>
#include <span>
#include <vector>

namespace ideX {

enum class LineCap : u8 { Butt, Round, Square };
enum class LineJoin : u8 { Miter, Round, Bevel };
// Where a stroke sits relative to the shape outline (Figma: Inside / Center / Outside).
enum class StrokeAlign : u8 { Center, Inside, Outside };
// Which regions of a path with overlapping or nested contours are filled (SVG fill-rule).
// NonZero: winding number != 0 (contours drawn in the same direction merge). EvenOdd: winding number is odd.
enum class FillRule : u8 { NonZero, EvenOdd };

struct StrokeStyle {
    float width = 1.0f;
    LineCap cap = LineCap::Butt;
    LineJoin join = LineJoin::Miter;
    float miterLimit = 4.0f;
    // Dash pattern: on/off lengths (up to 4 pairs). Empty = solid.
    std::array<float, 8> dashes{};
    u8 dashCount = 0;
    float dashOffset = 0.0f;
    // Draw only part of the path, as fractions of its total length (animated "drawing" effects).
    float trimStart = 0.0f;
    float trimEnd = 1.0f;

    StrokeStyle() = default;
    StrokeStyle(float w, LineCap c = LineCap::Butt, LineJoin j = LineJoin::Miter) : width(w), cap(c), join(j) {}

    StrokeStyle& Dash(std::initializer_list<float> pattern, float offset = 0.0f) {
        dashCount = 0;
        for (float v : pattern) if (dashCount < dashes.size()) dashes[dashCount++] = v;
        dashOffset = offset;
        return *this;
    }
    StrokeStyle& Trim(float start, float end) { trimStart = start; trimEnd = end; return *this; }
};

// ---------------------------------------------------------------------------
// Path: vector path made of lines and Bezier curves (like SVG / canvas paths).
// ---------------------------------------------------------------------------
class Path {
public:
    Path& MoveTo(Vec2 p);
    Path& LineTo(Vec2 p);
    Path& QuadTo(Vec2 control, Vec2 p);
    Path& CubicTo(Vec2 c1, Vec2 c2, Vec2 p);
    // Circular arc around `center`, angles in radians (0 = +X, clockwise on screen since Y points down).
    // Connects with a line from the current point when one exists.
    Path& Arc(Vec2 center, float radius, float startAngle, float sweepAngle);
    // Rounded corner between current point, `corner` and `to` (canvas arcTo).
    Path& ArcTo(Vec2 corner, Vec2 to, float radius);
    Path& Close();

    Path& AddRect(const Rect& r, const CornerRadii& radii = {});
    Path& AddCircle(Vec2 center, float radius);
    Path& AddEllipse(Vec2 center, Vec2 radii);
    Path& AddPolygon(std::span<const Vec2> points, bool closed = true);
    // Star / regular polygon helper: `points` tips, alternating radii.
    Path& AddStar(Vec2 center, int points, float outerRadius, float innerRadius, float rotation = 0.0f);

    void Clear() { verbs_.clear(); points_.clear(); }
    bool Empty() const { return verbs_.empty(); }
    Rect Bounds() const;
    Vec2 CurrentPoint() const { return points_.empty() ? Vec2{} : points_.back(); }

    struct Contour {
        std::vector<Vec2> points;
        bool closed = false;
    };
    // Converts curves into polylines, appended to `out`. `tolerance` is the max deviation in user units.
    // Every contour owns a vector, so this allocates; per-frame code should prefer FlatContours.
    void Flatten(std::vector<Contour>& out, float tolerance = 0.25f) const;

    // Flattened contours stored back to back. Keep one around and reuse it: Flatten() replaces its
    // content without allocating once its buffers are large enough.
    struct FlatContours {
        struct Range {
            u32 begin = 0, count = 0;  // in `points`
            bool closed = false;
        };
        std::vector<Vec2> points;
        std::vector<Range> contours;

        void Clear() {
            points.clear();
            contours.clear();
        }
        std::span<const Vec2> Points(const Range& r) const { return {points.data() + r.begin, r.count}; }
    };
    void Flatten(FlatContours& out, float tolerance = 0.25f) const;

private:
    enum class Verb : u8 { Move, Line, Quad, Cubic, Close };
    std::vector<Verb> verbs_;
    std::vector<Vec2> points_;
    bool hasCurrent_ = false;
    Vec2 start_;
};

} // namespace ideX
