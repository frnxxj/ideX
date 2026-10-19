#include "ideX/render/Path.h"

namespace ideX {

namespace {
constexpr float kKappa = 0.5522847498f;  // cubic approximation of a quarter circle
}

Path& Path::MoveTo(Vec2 p) {
    verbs_.push_back(Verb::Move);
    points_.push_back(p);
    hasCurrent_ = true;
    start_ = p;
    return *this;
}

Path& Path::LineTo(Vec2 p) {
    if (!hasCurrent_) return MoveTo(p);
    verbs_.push_back(Verb::Line);
    points_.push_back(p);
    return *this;
}

Path& Path::QuadTo(Vec2 control, Vec2 p) {
    if (!hasCurrent_) MoveTo(control);
    verbs_.push_back(Verb::Quad);
    points_.push_back(control);
    points_.push_back(p);
    return *this;
}

Path& Path::CubicTo(Vec2 c1, Vec2 c2, Vec2 p) {
    if (!hasCurrent_) MoveTo(c1);
    verbs_.push_back(Verb::Cubic);
    points_.push_back(c1);
    points_.push_back(c2);
    points_.push_back(p);
    return *this;
}

Path& Path::Arc(Vec2 center, float radius, float startAngle, float sweepAngle) {
    Vec2 start = center + Vec2::FromAngle(startAngle, radius);
    if (!hasCurrent_) MoveTo(start);
    else LineTo(start);
    if (std::fabs(sweepAngle) < 1e-6f || radius <= 0.0f) return *this;

    // Split into segments of at most 90 degrees, each approximated by a cubic.
    int segments = std::max(1, int(std::ceil(std::fabs(sweepAngle) / (kPi * 0.5f) - 1e-4f)));
    float step = sweepAngle / float(segments);
    float k = 4.0f / 3.0f * std::tan(step * 0.25f);
    float a0 = startAngle;
    for (int i = 0; i < segments; ++i) {
        float a1 = a0 + step;
        Vec2 p0 = Vec2::FromAngle(a0), p1 = Vec2::FromAngle(a1);
        Vec2 c1 = center + (p0 + p0.Perp() * k) * radius;
        Vec2 c2 = center + (p1 - p1.Perp() * k) * radius;
        CubicTo(c1, c2, center + p1 * radius);
        a0 = a1;
    }
    return *this;
}

Path& Path::ArcTo(Vec2 corner, Vec2 to, float radius) {
    if (!hasCurrent_) return MoveTo(corner);
    Vec2 p0 = CurrentPoint();
    Vec2 d0 = (p0 - corner).Normalized();
    Vec2 d1 = (to - corner).Normalized();
    float cosA = Vec2::Dot(d0, d1);
    if (radius <= 0.0f || std::fabs(cosA) > 0.9999f) return LineTo(corner);
    float halfAngle = std::acos(Clamp(cosA, -1.0f, 1.0f)) * 0.5f;
    float dist = radius / std::tan(halfAngle);
    Vec2 t0 = corner + d0 * dist;
    Vec2 t1 = corner + d1 * dist;
    Vec2 bis = (d0 + d1).Normalized();
    Vec2 center = corner + bis * (radius / std::sin(halfAngle));
    float a0 = std::atan2(t0.y - center.y, t0.x - center.x);
    float a1 = std::atan2(t1.y - center.y, t1.x - center.x);
    float sweep = a1 - a0;
    while (sweep > kPi) sweep -= kTau;
    while (sweep < -kPi) sweep += kTau;
    LineTo(t0);
    return Arc(center, radius, a0, sweep);
}

Path& Path::Close() {
    if (hasCurrent_) {
        verbs_.push_back(Verb::Close);
        hasCurrent_ = false;
    }
    return *this;
}

Path& Path::AddRect(const Rect& r, const CornerRadii& radiiIn) {
    CornerRadii rr = radiiIn.Fitted(r.w, r.h);
    if (rr.IsZero()) {
        MoveTo(r.TopLeft()).LineTo(r.TopRight()).LineTo(r.BottomRight()).LineTo(r.BottomLeft());
        return Close();
    }
    MoveTo({r.x + rr.topLeft, r.y});
    LineTo({r.Right() - rr.topRight, r.y});
    if (rr.topRight > 0) Arc({r.Right() - rr.topRight, r.y + rr.topRight}, rr.topRight, -kPi * 0.5f, kPi * 0.5f);
    LineTo({r.Right(), r.Bottom() - rr.bottomRight});
    if (rr.bottomRight > 0) Arc({r.Right() - rr.bottomRight, r.Bottom() - rr.bottomRight}, rr.bottomRight, 0.0f, kPi * 0.5f);
    LineTo({r.x + rr.bottomLeft, r.Bottom()});
    if (rr.bottomLeft > 0) Arc({r.x + rr.bottomLeft, r.Bottom() - rr.bottomLeft}, rr.bottomLeft, kPi * 0.5f, kPi * 0.5f);
    LineTo({r.x, r.y + rr.topLeft});
    if (rr.topLeft > 0) Arc({r.x + rr.topLeft, r.y + rr.topLeft}, rr.topLeft, kPi, kPi * 0.5f);
    return Close();
}

Path& Path::AddCircle(Vec2 center, float radius) { return AddEllipse(center, {radius, radius}); }

Path& Path::AddEllipse(Vec2 c, Vec2 r) {
    Vec2 k = r * kKappa;
    MoveTo({c.x + r.x, c.y});
    CubicTo({c.x + r.x, c.y + k.y}, {c.x + k.x, c.y + r.y}, {c.x, c.y + r.y});
    CubicTo({c.x - k.x, c.y + r.y}, {c.x - r.x, c.y + k.y}, {c.x - r.x, c.y});
    CubicTo({c.x - r.x, c.y - k.y}, {c.x - k.x, c.y - r.y}, {c.x, c.y - r.y});
    CubicTo({c.x + k.x, c.y - r.y}, {c.x + r.x, c.y - k.y}, {c.x + r.x, c.y});
    return Close();
}

Path& Path::AddPolygon(std::span<const Vec2> pts, bool closed) {
    if (pts.empty()) return *this;
    MoveTo(pts[0]);
    for (size_t i = 1; i < pts.size(); ++i) LineTo(pts[i]);
    if (closed) Close();
    return *this;
}

Path& Path::AddStar(Vec2 center, int points, float outerRadius, float innerRadius, float rotation) {
    points = std::max(points, 2);
    float step = kPi / float(points);
    float a = rotation - kPi * 0.5f;
    for (int i = 0; i < points * 2; ++i) {
        Vec2 p = center + Vec2::FromAngle(a, (i & 1) ? innerRadius : outerRadius);
        if (i == 0) MoveTo(p);
        else LineTo(p);
        a += step;
    }
    return Close();
}

Rect Path::Bounds() const {
    if (points_.empty()) return {};
    Vec2 mn = points_[0], mx = points_[0];
    for (Vec2 p : points_) {
        mn = Vec2::Min(mn, p);
        mx = Vec2::Max(mx, p);
    }
    return Rect::FromMinMax(mn, mx);
}

void Path::Flatten(FlatContours& out, float tolerance) const {
    out.Clear();
    tolerance = std::max(tolerance, 0.01f);
    FlatContours::Range* cur = nullptr;
    Vec2 last;
    size_t pi = 0;
    auto begin = [&](Vec2 p) {
        out.contours.push_back({u32(out.points.size()), 1, false});
        cur = &out.contours.back();
        out.points.push_back(p);
        last = p;
    };
    auto add = [&](Vec2 p) {
        if (!cur) begin(last);
        if ((p - out.points.back()).LengthSq() > 1e-10f) {
            out.points.push_back(p);
            ++cur->count;
        }
        last = p;
    };

    for (Verb v : verbs_) {
        switch (v) {
        case Verb::Move:
            begin(points_[pi++]);
            break;
        case Verb::Line:
            add(points_[pi++]);
            break;
        case Verb::Quad: {
            Vec2 p0 = last, p1 = points_[pi], p2 = points_[pi + 1];
            pi += 2;
            // Wang's formula for the number of segments.
            float dd = (p0 - p1 * 2.0f + p2).Length();
            int n = std::clamp(int(std::ceil(std::sqrt(0.25f * dd / tolerance))), 1, 256);
            for (int i = 1; i <= n; ++i) {
                float t = float(i) / float(n), u = 1.0f - t;
                add(p0 * (u * u) + p1 * (2.0f * u * t) + p2 * (t * t));
            }
            break;
        }
        case Verb::Cubic: {
            Vec2 p0 = last, p1 = points_[pi], p2 = points_[pi + 1], p3 = points_[pi + 2];
            pi += 3;
            float dd = std::max((p0 - p1 * 2.0f + p2).Length(), (p1 - p2 * 2.0f + p3).Length());
            int n = std::clamp(int(std::ceil(std::sqrt(0.75f * dd / tolerance))), 1, 256);
            for (int i = 1; i <= n; ++i) {
                float t = float(i) / float(n), u = 1.0f - t;
                add(p0 * (u * u * u) + p1 * (3.0f * u * u * t) + p2 * (3.0f * u * t * t) + p3 * (t * t * t));
            }
            break;
        }
        case Verb::Close:
            if (cur) {
                cur->closed = true;
                // Drop a duplicated end point that equals the start.
                if (cur->count > 1 && (out.points.back() - out.points[cur->begin]).LengthSq() < 1e-8f) {
                    out.points.pop_back();
                    --cur->count;
                }
                last = out.points[cur->begin];
                cur = nullptr;
            }
            break;
        }
    }
}

void Path::Flatten(std::vector<Contour>& out, float tolerance) const {
    FlatContours flat;
    Flatten(flat, tolerance);
    for (const FlatContours::Range& r : flat.contours) {
        std::span<const Vec2> pts = flat.Points(r);
        out.push_back({std::vector<Vec2>(pts.begin(), pts.end()), r.closed});
    }
}

} // namespace ideX
