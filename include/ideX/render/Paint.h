#pragma once

#include "ideX/core/Color.h"

#include <array>
#include <initializer_list>
#include <type_traits>

namespace ideX {

inline constexpr int kMaxGradientStops = 8;

struct GradientStop {
    float offset = 0.0f;  // 0..1
    Color color;
};

enum class PaintType : u8 {
    Solid,
    Linear,   // along the line p0 -> p1
    Radial,   // ellipse around p0 with radii p1, rotated by `angle`
    Angular,  // conic sweep around p0 starting at `angle`
    Diamond,  // L1 "diamond" around p0 with half-size p1, rotated by `angle`
};

// ---------------------------------------------------------------------------
// Paint: the fill source of every DrawList command.
//
// Any color format converts to a Paint implicitly, so for solid fills just pass
// a color. Gradients mirror Figma's gradient types. Coordinates are in the
// DrawList's user space, or, with `relative`, in 0..1 units of the bounds of
// the shape being drawn (so one Paint can be reused for any rectangle):
//
//     dl.FillRect(r, Paint::Linear({0, 0}, {0, 1}, Colors::Violet, Colors::Sky).Relative());
//     dl.FillRect(r, Paint::Radial(r.Center(), 120, {{0, Colors::White}, {1, Colors::Transparent}}));
// ---------------------------------------------------------------------------
struct Paint {
    PaintType type = PaintType::Solid;
    ColorSpace interpolation = ColorSpace::sRGB;  // how gradient stops blend
    bool relative = false;                        // geometry in 0..1 of shape bounds
    u8 stopCount = 0;
    Color color = Colors::White;  // solid color; for gradients a tint multiplied with the stops
    Vec2 p0, p1;
    float angle = 0.0f;           // radians (rotation for radial/diamond, start for angular)
    std::array<GradientStop, kMaxGradientStops> stops{};

    Paint() = default;
    Paint(const Color& c) : color(c) {}
    // Accept any color format (RGBA8, HSV, HSL, Oklab, Oklch) without an explicit Color(...).
    template <class T>
        requires(std::is_convertible_v<T, Color> && !std::is_same_v<std::remove_cvref_t<T>, Color> &&
                 !std::is_same_v<std::remove_cvref_t<T>, Paint>)
    Paint(const T& c) : color(Color(c)) {}

    static Paint Solid(const Color& c) { return Paint(c); }

    static Paint Linear(Vec2 from, Vec2 to, std::initializer_list<GradientStop> stops);
    static Paint Linear(Vec2 from, Vec2 to, const Color& a, const Color& b);
    static Paint Radial(Vec2 center, float radius, std::initializer_list<GradientStop> stops);
    static Paint Radial(Vec2 center, float radius, const Color& inner, const Color& outer);
    static Paint Radial(Vec2 center, Vec2 radii, float rotation, std::initializer_list<GradientStop> stops);
    static Paint Angular(Vec2 center, float startAngle, std::initializer_list<GradientStop> stops);
    static Paint Diamond(Vec2 center, Vec2 halfSize, std::initializer_list<GradientStop> stops);

    // Relative shortcuts (0..1 in shape bounds).
    static Paint Vertical(const Color& top, const Color& bottom);
    static Paint Horizontal(const Color& left, const Color& right);
    // CSS-like angle: 0 = to top, 90deg = to right. Covers the whole shape.
    static Paint LinearAngle(float degrees, std::initializer_list<GradientStop> stops);

    // Chainable modifiers.
    Paint& Relative(bool on = true) { relative = on; return *this; }
    Paint& Space(ColorSpace s) { interpolation = s; return *this; }
    Paint& Tint(const Color& c) { color = c; return *this; }
    Paint& AddStop(float offset, const Color& c);

    bool IsGradient() const { return type != PaintType::Solid; }
    // Multiplies the paint's alpha (tint) by `f`.
    Paint WithOpacity(float f) const { Paint p = *this; p.color.a *= f; return p; }
    bool IsFullyTransparent() const;
};

// Blend modes for layers (same set as Figma / CSS mix-blend-mode).
enum class BlendMode : u8 {
    Normal, Multiply, Screen, Overlay, Darken, Lighten, ColorDodge, ColorBurn,
    HardLight, SoftLight, Difference, Exclusion, Hue, Saturation, Color, Luminosity,
    Add,  // "plus lighter"
};

} // namespace ideX
