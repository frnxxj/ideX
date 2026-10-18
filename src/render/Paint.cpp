#include "ideX/render/Paint.h"

namespace ideX {

namespace {
Paint MakeGradient(PaintType type, std::initializer_list<GradientStop> stops) {
    Paint p;
    p.type = type;
    p.color = Colors::White;
    for (const GradientStop& s : stops) p.AddStop(s.offset, s.color);
    return p;
}
} // namespace

Paint& Paint::AddStop(float offset, const Color& c) {
    if (stopCount >= kMaxGradientStops) return *this;
    // Keep stops sorted by offset.
    int i = stopCount;
    while (i > 0 && stops[i - 1].offset > offset) {
        stops[i] = stops[i - 1];
        --i;
    }
    stops[i] = {Saturate(offset), c};
    ++stopCount;
    return *this;
}

Paint Paint::Linear(Vec2 from, Vec2 to, std::initializer_list<GradientStop> stops) {
    Paint p = MakeGradient(PaintType::Linear, stops);
    p.p0 = from;
    p.p1 = to;
    return p;
}

Paint Paint::Linear(Vec2 from, Vec2 to, const Color& a, const Color& b) {
    return Linear(from, to, {{0.0f, a}, {1.0f, b}});
}

Paint Paint::Radial(Vec2 center, float radius, std::initializer_list<GradientStop> stops) {
    return Radial(center, Vec2(radius, radius), 0.0f, stops);
}

Paint Paint::Radial(Vec2 center, float radius, const Color& inner, const Color& outer) {
    return Radial(center, radius, {{0.0f, inner}, {1.0f, outer}});
}

Paint Paint::Radial(Vec2 center, Vec2 radii, float rotation, std::initializer_list<GradientStop> stops) {
    Paint p = MakeGradient(PaintType::Radial, stops);
    p.p0 = center;
    p.p1 = radii;
    p.angle = rotation;
    return p;
}

Paint Paint::Angular(Vec2 center, float startAngle, std::initializer_list<GradientStop> stops) {
    Paint p = MakeGradient(PaintType::Angular, stops);
    p.p0 = center;
    p.angle = startAngle;
    return p;
}

Paint Paint::Diamond(Vec2 center, Vec2 halfSize, std::initializer_list<GradientStop> stops) {
    Paint p = MakeGradient(PaintType::Diamond, stops);
    p.p0 = center;
    p.p1 = halfSize;
    return p;
}

Paint Paint::Vertical(const Color& top, const Color& bottom) {
    return Linear({0.5f, 0.0f}, {0.5f, 1.0f}, top, bottom).Relative();
}

Paint Paint::Horizontal(const Color& left, const Color& right) {
    return Linear({0.0f, 0.5f}, {1.0f, 0.5f}, left, right).Relative();
}

Paint Paint::LinearAngle(float degrees, std::initializer_list<GradientStop> stops) {
    // Direction vector for CSS angles (0deg points up, clockwise).
    float rad = Radians(degrees);
    Vec2 dir(std::sin(rad), -std::cos(rad));
    // Gradient line passes through the center and spans the unit square's projection.
    float half = 0.5f * (std::fabs(dir.x) + std::fabs(dir.y));
    Vec2 c(0.5f, 0.5f);
    return Linear(c - dir * half, c + dir * half, stops).Relative();
}

bool Paint::IsFullyTransparent() const {
    if (color.a <= 0.0f) return true;
    if (type == PaintType::Solid) return false;
    for (int i = 0; i < stopCount; ++i)
        if (stops[i].color.a > 0.0f) return false;
    return true;
}

} // namespace ideX
