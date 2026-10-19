#pragma once

#include "Base.h"

#include <algorithm>
#include <cmath>

namespace ideX {

inline constexpr float kPi  = 3.14159265358979323846f;
inline constexpr float kTau = 6.28318530717958647692f;

constexpr float Radians(float degrees) { return degrees * (kPi / 180.0f); }
constexpr float Degrees(float radians) { return radians * (180.0f / kPi); }

template <class T> constexpr T Clamp(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }
constexpr float Saturate(float v) { return Clamp(v, 0.0f, 1.0f); }
template <class T> constexpr T Lerp(const T& a, const T& b, float t) { return a + (b - a) * t; }
constexpr float InverseLerp(float a, float b, float v) { return (b != a) ? (v - a) / (b - a) : 0.0f; }
constexpr float Remap(float v, float inA, float inB, float outA, float outB) {
    return Lerp(outA, outB, InverseLerp(inA, inB, v));
}
constexpr float Smoothstep(float e0, float e1, float x) {
    float t = Saturate((x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}
inline bool NearlyEqual(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }

// ---------------------------------------------------------------------------
// Vec2
// ---------------------------------------------------------------------------
struct Vec2 {
    float x = 0.0f, y = 0.0f;

    constexpr Vec2() = default;
    constexpr Vec2(float x_, float y_) : x(x_), y(y_) {}
    constexpr explicit Vec2(float s) : x(s), y(s) {}

    constexpr Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(Vec2 o) const { return {x * o.x, y * o.y}; }
    constexpr Vec2 operator/(Vec2 o) const { return {x / o.x, y / o.y}; }
    constexpr Vec2 operator*(float s) const { return {x * s, y * s}; }
    constexpr Vec2 operator/(float s) const { return {x / s, y / s}; }
    constexpr Vec2 operator-() const { return {-x, -y}; }
    constexpr Vec2& operator+=(Vec2 o) { x += o.x; y += o.y; return *this; }
    constexpr Vec2& operator-=(Vec2 o) { x -= o.x; y -= o.y; return *this; }
    constexpr Vec2& operator*=(float s) { x *= s; y *= s; return *this; }
    constexpr Vec2& operator/=(float s) { x /= s; y /= s; return *this; }
    constexpr bool operator==(const Vec2&) const = default;

    float Length() const { return std::sqrt(x * x + y * y); }
    constexpr float LengthSq() const { return x * x + y * y; }
    Vec2 Normalized() const {
        float l = Length();
        return l > 1e-8f ? Vec2{x / l, y / l} : Vec2{};
    }
    constexpr Vec2 Perp() const { return {-y, x}; }
    Vec2 Rotated(float radians) const {
        float c = std::cos(radians), s = std::sin(radians);
        return {x * c - y * s, x * s + y * c};
    }
    Vec2 Floor() const { return {std::floor(x), std::floor(y)}; }
    Vec2 Round() const { return {std::round(x), std::round(y)}; }
    Vec2 Abs() const { return {std::fabs(x), std::fabs(y)}; }

    static constexpr float Dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
    static constexpr float Cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
    static constexpr Vec2 Min(Vec2 a, Vec2 b) { return {(std::min)(a.x, b.x), (std::min)(a.y, b.y)}; }
    static constexpr Vec2 Max(Vec2 a, Vec2 b) { return {(std::max)(a.x, b.x), (std::max)(a.y, b.y)}; }
    static float Distance(Vec2 a, Vec2 b) { return (a - b).Length(); }
    static Vec2 FromAngle(float radians, float length = 1.0f) {
        return {std::cos(radians) * length, std::sin(radians) * length};
    }
};

constexpr Vec2 operator*(float s, Vec2 v) { return {v.x * s, v.y * s}; }

// ---------------------------------------------------------------------------
// EdgeInsets: padding / margin. Constructor order follows (left, top, right, bottom).
// ---------------------------------------------------------------------------
struct EdgeInsets {
    float left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f;

    constexpr EdgeInsets() = default;
    constexpr EdgeInsets(float all) : left(all), top(all), right(all), bottom(all) {}
    constexpr EdgeInsets(float horizontal, float vertical)
        : left(horizontal), top(vertical), right(horizontal), bottom(vertical) {}
    constexpr EdgeInsets(float l, float t, float r, float b) : left(l), top(t), right(r), bottom(b) {}

    static constexpr EdgeInsets All(float v) { return {v}; }
    static constexpr EdgeInsets Symmetric(float horizontal, float vertical) { return {horizontal, vertical}; }
    static constexpr EdgeInsets Horizontal(float v) { return {v, 0.0f, v, 0.0f}; }
    static constexpr EdgeInsets Vertical(float v) { return {0.0f, v, 0.0f, v}; }

    constexpr float HorizontalSum() const { return left + right; }
    constexpr float VerticalSum() const { return top + bottom; }
    constexpr Vec2 Sum() const { return {left + right, top + bottom}; }

    constexpr EdgeInsets operator+(const EdgeInsets& o) const {
        return {left + o.left, top + o.top, right + o.right, bottom + o.bottom};
    }
    constexpr EdgeInsets operator-(const EdgeInsets& o) const {
        return {left - o.left, top - o.top, right - o.right, bottom - o.bottom};
    }
    constexpr EdgeInsets operator*(float s) const { return {left * s, top * s, right * s, bottom * s}; }
    constexpr bool operator==(const EdgeInsets&) const = default;
};

// ---------------------------------------------------------------------------
// CornerRadii: per-corner radius (top-left, top-right, bottom-right, bottom-left).
// ---------------------------------------------------------------------------
struct CornerRadii {
    float topLeft = 0.0f, topRight = 0.0f, bottomRight = 0.0f, bottomLeft = 0.0f;

    constexpr CornerRadii() = default;
    constexpr CornerRadii(float all) : topLeft(all), topRight(all), bottomRight(all), bottomLeft(all) {}
    constexpr CornerRadii(float tl, float tr, float br, float bl)
        : topLeft(tl), topRight(tr), bottomRight(br), bottomLeft(bl) {}

    static constexpr CornerRadii Top(float r) { return {r, r, 0.0f, 0.0f}; }
    static constexpr CornerRadii Bottom(float r) { return {0.0f, 0.0f, r, r}; }
    static constexpr CornerRadii Left(float r) { return {r, 0.0f, 0.0f, r}; }
    static constexpr CornerRadii Right(float r) { return {0.0f, r, r, 0.0f}; }

    constexpr float Max() const { return (std::max)((std::max)(topLeft, topRight), (std::max)(bottomRight, bottomLeft)); }
    constexpr bool IsZero() const { return topLeft <= 0 && topRight <= 0 && bottomRight <= 0 && bottomLeft <= 0; }
    constexpr bool IsUniform() const {
        return topLeft == topRight && topLeft == bottomRight && topLeft == bottomLeft;
    }

    constexpr CornerRadii operator+(const CornerRadii& o) const {
        return {topLeft + o.topLeft, topRight + o.topRight, bottomRight + o.bottomRight, bottomLeft + o.bottomLeft};
    }
    constexpr CornerRadii operator-(const CornerRadii& o) const {
        return {topLeft - o.topLeft, topRight - o.topRight, bottomRight - o.bottomRight, bottomLeft - o.bottomLeft};
    }
    constexpr CornerRadii operator*(float s) const {
        return {topLeft * s, topRight * s, bottomRight * s, bottomLeft * s};
    }
    constexpr bool operator==(const CornerRadii&) const = default;

    // Clamp radii so they fit the given size (CSS rule: scale all radii uniformly when they overlap).
    CornerRadii Fitted(float width, float height) const {
        float f = 1.0f;
        auto fit = [&](float sum, float len) { if (sum > len && sum > 0) f = (std::min)(f, len / sum); };
        fit(topLeft + topRight, width);
        fit(bottomLeft + bottomRight, width);
        fit(topLeft + bottomLeft, height);
        fit(topRight + bottomRight, height);
        CornerRadii r = *this * f;
        r.topLeft = (std::max)(r.topLeft, 0.0f);
        r.topRight = (std::max)(r.topRight, 0.0f);
        r.bottomRight = (std::max)(r.bottomRight, 0.0f);
        r.bottomLeft = (std::max)(r.bottomLeft, 0.0f);
        return r;
    }
};

// ---------------------------------------------------------------------------
// Rect: x, y, width, height.
// ---------------------------------------------------------------------------
struct Rect {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;

    constexpr Rect() = default;
    constexpr Rect(float x_, float y_, float w_, float h_) : x(x_), y(y_), w(w_), h(h_) {}
    constexpr Rect(Vec2 pos, Vec2 size) : x(pos.x), y(pos.y), w(size.x), h(size.y) {}

    static constexpr Rect FromMinMax(Vec2 mn, Vec2 mx) { return {mn.x, mn.y, mx.x - mn.x, mx.y - mn.y}; }
    static constexpr Rect FromCenter(Vec2 c, Vec2 size) { return {c.x - size.x * 0.5f, c.y - size.y * 0.5f, size.x, size.y}; }
    static constexpr Rect Infinite() { return {-1e7f, -1e7f, 2e7f, 2e7f}; }

    constexpr Vec2 Pos() const { return {x, y}; }
    constexpr Vec2 Size() const { return {w, h}; }
    constexpr Vec2 Min() const { return {x, y}; }
    constexpr Vec2 Max() const { return {x + w, y + h}; }
    constexpr Vec2 Center() const { return {x + w * 0.5f, y + h * 0.5f}; }
    constexpr float Left() const { return x; }
    constexpr float Top() const { return y; }
    constexpr float Right() const { return x + w; }
    constexpr float Bottom() const { return y + h; }
    constexpr Vec2 TopLeft() const { return {x, y}; }
    constexpr Vec2 TopRight() const { return {x + w, y}; }
    constexpr Vec2 BottomLeft() const { return {x, y + h}; }
    constexpr Vec2 BottomRight() const { return {x + w, y + h}; }

    constexpr bool IsEmpty() const { return w <= 0.0f || h <= 0.0f; }
    constexpr bool Contains(Vec2 p) const { return p.x >= x && p.y >= y && p.x < x + w && p.y < y + h; }
    constexpr bool Contains(const Rect& r) const {
        return r.x >= x && r.y >= y && r.Right() <= Right() && r.Bottom() <= Bottom();
    }
    constexpr bool Overlaps(const Rect& r) const {
        return r.x < x + w && r.x + r.w > x && r.y < y + h && r.y + r.h > y;
    }

    constexpr Rect Translated(Vec2 d) const { return {x + d.x, y + d.y, w, h}; }
    constexpr Rect Expanded(float a) const { return {x - a, y - a, w + 2 * a, h + 2 * a}; }
    constexpr Rect Expanded(Vec2 a) const { return {x - a.x, y - a.y, w + 2 * a.x, h + 2 * a.y}; }
    constexpr Rect Inset(float a) const { return Expanded(-a); }
    constexpr Rect Inset(const EdgeInsets& e) const {
        return {x + e.left, y + e.top, (std::max)(0.0f, w - e.left - e.right), (std::max)(0.0f, h - e.top - e.bottom)};
    }
    constexpr Rect Outset(const EdgeInsets& e) const {
        return {x - e.left, y - e.top, w + e.left + e.right, h + e.top + e.bottom};
    }
    constexpr Rect Intersect(const Rect& r) const {
        Vec2 mn = Vec2::Max(Min(), r.Min());
        Vec2 mx = Vec2::Min(Max(), r.Max());
        return {mn.x, mn.y, (std::max)(0.0f, mx.x - mn.x), (std::max)(0.0f, mx.y - mn.y)};
    }
    constexpr Rect Union(const Rect& r) const {
        if (IsEmpty()) return r;
        if (r.IsEmpty()) return *this;
        return FromMinMax(Vec2::Min(Min(), r.Min()), Vec2::Max(Max(), r.Max()));
    }
    // Scale around the rect center.
    constexpr Rect Scaled(float s) const { return FromCenter(Center(), Size() * s); }
    Rect Rounded() const {
        float x0 = std::round(x), y0 = std::round(y);
        return {x0, y0, std::round(x + w) - x0, std::round(y + h) - y0};
    }

    constexpr Rect operator+(const Rect& o) const { return {x + o.x, y + o.y, w + o.w, h + o.h}; }
    constexpr Rect operator-(const Rect& o) const { return {x - o.x, y - o.y, w - o.w, h - o.h}; }
    constexpr Rect operator*(float s) const { return {x * s, y * s, w * s, h * s}; }
    constexpr bool operator==(const Rect&) const = default;
};

// ---------------------------------------------------------------------------
// Transform2D: affine 2D transform.
//   x' = a*x + c*y + tx
//   y' = b*x + d*y + ty
// ---------------------------------------------------------------------------
struct Transform2D {
    float a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;

    static constexpr Transform2D Identity() { return {}; }
    static constexpr Transform2D Translation(Vec2 t) { return {1, 0, 0, 1, t.x, t.y}; }
    static constexpr Transform2D Scale(Vec2 s) { return {s.x, 0, 0, s.y, 0, 0}; }
    static constexpr Transform2D Scale(float s) { return {s, 0, 0, s, 0, 0}; }
    static Transform2D Rotation(float radians) {
        float cs = std::cos(radians), sn = std::sin(radians);
        return {cs, sn, -sn, cs, 0, 0};
    }
    static Transform2D Skew(float radiansX, float radiansY) {
        return {1, std::tan(radiansY), std::tan(radiansX), 1, 0, 0};
    }
    // Transform `t` applied around `pivot`.
    static Transform2D Around(Vec2 pivot, const Transform2D& t) {
        return Translation(pivot) * t * Translation(-pivot);
    }

    // Composition: (A * B)(p) == A(B(p)).
    constexpr Transform2D operator*(const Transform2D& m) const {
        return {
            a * m.a + c * m.b,       b * m.a + d * m.b,
            a * m.c + c * m.d,       b * m.c + d * m.d,
            a * m.tx + c * m.ty + tx, b * m.tx + d * m.ty + ty,
        };
    }
    constexpr Vec2 Apply(Vec2 p) const { return {a * p.x + c * p.y + tx, b * p.x + d * p.y + ty}; }
    constexpr Vec2 ApplyVector(Vec2 v) const { return {a * v.x + c * v.y, b * v.x + d * v.y}; }
    Transform2D Inverse() const {
        float det = a * d - b * c;
        if (std::fabs(det) < 1e-12f) return {};
        float id = 1.0f / det;
        return {d * id, -b * id, -c * id, a * id, (c * ty - d * tx) * id, (b * tx - a * ty) * id};
    }
    constexpr bool IsIdentity() const { return a == 1 && b == 0 && c == 0 && d == 1 && tx == 0 && ty == 0; }
    constexpr bool IsTranslationOnly() const { return a == 1 && b == 0 && c == 0 && d == 1; }
    // Average scale factor (used for tessellation tolerance and AA width).
    float AverageScale() const { return std::sqrt(std::fabs(a * d - b * c)); }
    // Axis-aligned bounds of a transformed rectangle.
    Rect ApplyBounds(const Rect& r) const {
        Vec2 p0 = Apply(r.TopLeft()), p1 = Apply(r.TopRight()), p2 = Apply(r.BottomRight()), p3 = Apply(r.BottomLeft());
        Vec2 mn = Vec2::Min(Vec2::Min(p0, p1), Vec2::Min(p2, p3));
        Vec2 mx = Vec2::Max(Vec2::Max(p0, p1), Vec2::Max(p2, p3));
        return Rect::FromMinMax(mn, mx);
    }
    constexpr bool operator==(const Transform2D&) const = default;
};

} // namespace ideX
