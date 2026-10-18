#pragma once

#include "Math.h"

#include <string>
#include <string_view>

namespace ideX {

// ===========================================================================
// Color formats.
//
// `Color` is the canonical type used everywhere in the API: float RGBA in sRGB
// space (0..1, straight / non-premultiplied alpha). Every other format below is
// a separate struct that converts implicitly to Color, so any API taking a
// Color also accepts them directly:
//
//     dl.FillRect(r, Color(1, 0.5f, 0));              // float RGBA 0..1
//     dl.FillRect(r, RGBA8{255, 128, 0});              // 8-bit channels
//     dl.FillRect(r, HSV{30, 1, 1});                   // hue in degrees, s/v 0..1
//     dl.FillRect(r, HSL{30, 1, 0.5f, 0.8f});          // with alpha
//     dl.FillRect(r, Oklch{0.75f, 0.17f, 55});         // perceptual
//     dl.FillRect(r, Color::Hex(0xFF8000));            // 0xRRGGBB
//     dl.FillRect(r, Color::Hex("#ff8000cc"));          // CSS-style string
//     dl.FillRect(r, "#ff8000"_hex);                    // literal (using namespace ideX::literals)
//     dl.FillRect(r, 0xFF8000_rgb);  dl.FillRect(r, 0xFF8000CC_rgba);
// ===========================================================================

struct Color;

// 8-bit per channel RGBA (0..255).
struct RGBA8 {
    u8 r = 0, g = 0, b = 0, a = 255;

    constexpr bool operator==(const RGBA8&) const = default;
    // Packed 0xRRGGBBAA.
    constexpr u32 ToHex() const { return (u32(r) << 24) | (u32(g) << 16) | (u32(b) << 8) | u32(a); }
    // Packed in memory order R,G,B,A (little-endian 0xAABBGGRR), i.e. DXGI R8G8B8A8_UNORM.
    constexpr u32 PackRGBA() const { return u32(r) | (u32(g) << 8) | (u32(b) << 16) | (u32(a) << 24); }
    static constexpr RGBA8 FromHex(u32 rrggbbaa) {
        return {u8(rrggbbaa >> 24), u8(rrggbbaa >> 16), u8(rrggbbaa >> 8), u8(rrggbbaa)};
    }
};

// Hue (degrees 0..360), saturation 0..1, value 0..1, alpha 0..1.
struct HSV {
    float h = 0.0f, s = 0.0f, v = 0.0f, a = 1.0f;
    constexpr bool operator==(const HSV&) const = default;
};

// Hue (degrees 0..360), saturation 0..1, lightness 0..1, alpha 0..1.
struct HSL {
    float h = 0.0f, s = 0.0f, l = 0.0f, a = 1.0f;
    constexpr bool operator==(const HSL&) const = default;
};

// Oklab perceptual space. L 0..1, a/b roughly -0.4..0.4.
struct Oklab {
    float L = 0.0f, a = 0.0f, b = 0.0f, alpha = 1.0f;
    constexpr bool operator==(const Oklab&) const = default;
};

// Oklch: polar Oklab. L 0..1, chroma 0..~0.37, hue degrees 0..360.
// Best space for designing palettes: equal L looks equally bright for any hue.
struct Oklch {
    float L = 0.0f, C = 0.0f, h = 0.0f, alpha = 1.0f;
    constexpr bool operator==(const Oklch&) const = default;
};

// Space used when interpolating between two colors (gradients, animations).
enum class ColorSpace : u8 {
    sRGB,       // plain component lerp (what Figma / CSS do by default)
    LinearRGB,  // physically linear light
    HSV,        // shortest-hue path
    HSL,        // shortest-hue path
    Oklab,      // perceptually uniform, no muddy mid-tones
    Oklch,      // perceptually uniform with hue rotation
};

// ===========================================================================
// Color: float RGBA, sRGB encoded, straight alpha.
// ===========================================================================
struct Color {
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;

    constexpr Color() = default;
    constexpr Color(float r_, float g_, float b_, float a_ = 1.0f) : r(r_), g(g_), b(b_), a(a_) {}

    // Implicit conversions from every other format.
    constexpr Color(const RGBA8& c) : r(c.r / 255.0f), g(c.g / 255.0f), b(c.b / 255.0f), a(c.a / 255.0f) {}
    Color(const HSV& c) { *this = FromHSV(c.h, c.s, c.v, c.a); }
    Color(const HSL& c) { *this = FromHSL(c.h, c.s, c.l, c.a); }
    Color(const Oklab& c) { *this = FromOklab(c.L, c.a, c.b, c.alpha); }
    Color(const Oklch& c) { *this = FromOklch(c.L, c.C, c.h, c.alpha); }

    // --- Factories ---------------------------------------------------------
    // 8-bit channels.
    static constexpr Color RGB(int r, int g, int b) { return RGBA(r, g, b, 255); }
    static constexpr Color RGBA(int r, int g, int b, int a) {
        return {r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f};
    }
    // 0xRRGGBB, alpha = 1.
    static constexpr Color Hex(u32 rrggbb) { return RGBA((rrggbb >> 16) & 0xFF, (rrggbb >> 8) & 0xFF, rrggbb & 0xFF, 255); }
    // 0xRRGGBBAA.
    static constexpr Color HexA(u32 rrggbbaa) {
        return RGBA((rrggbbaa >> 24) & 0xFF, (rrggbbaa >> 16) & 0xFF, (rrggbbaa >> 8) & 0xFF, rrggbbaa & 0xFF);
    }
    // 0xAARRGGBB (Windows / ImGui style).
    static constexpr Color ARGB(u32 aarrggbb) {
        return RGBA((aarrggbb >> 16) & 0xFF, (aarrggbb >> 8) & 0xFF, aarrggbb & 0xFF, (aarrggbb >> 24) & 0xFF);
    }
    // "#RGB", "#RGBA", "#RRGGBB", "#RRGGBBAA" (the '#' is optional). Invalid input yields magenta.
    static constexpr Color Hex(std::string_view text);
    static constexpr Color Gray(float v, float a = 1.0f) { return {v, v, v, a}; }
    static constexpr Color White(float a = 1.0f) { return {1, 1, 1, a}; }
    static constexpr Color Black(float a = 1.0f) { return {0, 0, 0, a}; }

    static Color FromHSV(float hDeg, float s, float v, float a = 1.0f);
    static Color FromHSL(float hDeg, float s, float l, float a = 1.0f);
    static Color FromOklab(float L, float aa, float bb, float alpha = 1.0f);
    static Color FromOklch(float L, float C, float hDeg, float alpha = 1.0f);
    // Color temperature in Kelvin (1000..40000), e.g. 6500 = daylight white.
    static Color FromKelvin(float kelvin, float a = 1.0f);
    // From linear-light RGB.
    static Color FromLinear(float r, float g, float b, float a = 1.0f);

    // --- Conversions -------------------------------------------------------
    RGBA8 ToRGBA8() const;
    HSV ToHSV() const;
    HSL ToHSL() const;
    Oklab ToOklab() const;
    Oklch ToOklch() const;
    Color ToLinear() const;           // returns linear-light components in r,g,b
    u32 ToHex() const { return ToRGBA8().ToHex(); }            // 0xRRGGBBAA
    u32 PackRGBA() const { return ToRGBA8().PackRGBA(); }      // GPU R8G8B8A8 order
    std::string ToHexString(bool withAlpha = false) const;     // "#rrggbb" / "#rrggbbaa"

    // --- Modifiers (all return new colors) --------------------------------
    constexpr Color WithAlpha(float alpha) const { return {r, g, b, alpha}; }
    constexpr Color MultiplyAlpha(float f) const { return {r, g, b, a * f}; }
    Color WithHue(float hDeg) const;
    Color WithSaturation(float s) const;   // HSL saturation
    Color WithLightness(float l) const;    // HSL lightness
    Color WithValue(float v) const;        // HSV value
    Color RotateHue(float degrees) const;
    Color Lighten(float amount) const;     // +amount HSL lightness (0..1)
    Color Darken(float amount) const;
    Color Saturated(float amount) const;   // +amount HSL saturation
    Color Desaturated(float amount) const;
    Color Grayscale() const;
    constexpr Color Inverted() const { return {1 - r, 1 - g, 1 - b, a}; }
    constexpr Color Premultiplied() const { return {r * a, g * a, b * a, a}; }
    constexpr Color Unpremultiplied() const { return a > 0 ? Color{r / a, g / a, b / a, a} : Color{0, 0, 0, 0}; }
    constexpr Color Clamped() const { return {ideX::Saturate(r), ideX::Saturate(g), ideX::Saturate(b), ideX::Saturate(a)}; }

    // WCAG relative luminance (0..1) and contrast ratio (1..21).
    float Luminance() const;
    float ContrastRatio(const Color& other) const;
    // Black or white, whichever reads better on top of this color.
    Color ContrastingText() const;
    bool IsDark() const { return Luminance() < 0.4f; }

    // Interpolate a -> b in the given color space.
    static Color Mix(const Color& a, const Color& b, float t, ColorSpace space = ColorSpace::sRGB);

    // Component-wise arithmetic (used by animations / blending math).
    constexpr Color operator+(const Color& o) const { return {r + o.r, g + o.g, b + o.b, a + o.a}; }
    constexpr Color operator-(const Color& o) const { return {r - o.r, g - o.g, b - o.b, a - o.a}; }
    constexpr Color operator*(const Color& o) const { return {r * o.r, g * o.g, b * o.b, a * o.a}; }
    constexpr Color operator*(float s) const { return {r * s, g * s, b * s, a * s}; }
    constexpr bool operator==(const Color&) const = default;
};

// ---------------------------------------------------------------------------
// constexpr hex string parsing
// ---------------------------------------------------------------------------
namespace detail {
constexpr int HexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
} // namespace detail

constexpr Color Color::Hex(std::string_view s) {
    if (!s.empty() && s.front() == '#') s.remove_prefix(1);
    u32 v = 0;
    for (char c : s) {
        int d = detail::HexDigit(c);
        if (d < 0) return {1, 0, 1, 1};
        v = (v << 4) | u32(d);
    }
    auto expand = [](u32 nibble) { return int(nibble * 17); };
    switch (s.size()) {
    case 3: return RGBA(expand((v >> 8) & 0xF), expand((v >> 4) & 0xF), expand(v & 0xF), 255);
    case 4: return RGBA(expand((v >> 12) & 0xF), expand((v >> 8) & 0xF), expand((v >> 4) & 0xF), expand(v & 0xF));
    case 6: return Hex(v);
    case 8: return HexA(v);
    default: return {1, 0, 1, 1};
    }
}

// ---------------------------------------------------------------------------
// Named colors.
// ---------------------------------------------------------------------------
namespace Colors {
inline constexpr Color Transparent{0, 0, 0, 0};
inline constexpr Color Black{0, 0, 0, 1};
inline constexpr Color White{1, 1, 1, 1};
inline constexpr Color Red     = Color::Hex(0xEF4444u);
inline constexpr Color Orange  = Color::Hex(0xF97316u);
inline constexpr Color Amber   = Color::Hex(0xF59E0Bu);
inline constexpr Color Yellow  = Color::Hex(0xEAB308u);
inline constexpr Color Lime    = Color::Hex(0x84CC16u);
inline constexpr Color Green   = Color::Hex(0x22C55Eu);
inline constexpr Color Emerald = Color::Hex(0x10B981u);
inline constexpr Color Teal    = Color::Hex(0x14B8A6u);
inline constexpr Color Cyan    = Color::Hex(0x06B6D4u);
inline constexpr Color Sky     = Color::Hex(0x0EA5E9u);
inline constexpr Color Blue    = Color::Hex(0x3B82F6u);
inline constexpr Color Indigo  = Color::Hex(0x6366F1u);
inline constexpr Color Violet  = Color::Hex(0x8B5CF6u);
inline constexpr Color Purple  = Color::Hex(0xA855F7u);
inline constexpr Color Fuchsia = Color::Hex(0xD946EFu);
inline constexpr Color Pink    = Color::Hex(0xEC4899u);
inline constexpr Color Rose    = Color::Hex(0xF43F5Eu);
inline constexpr Color Gray    = Color::Hex(0x6B7280u);
inline constexpr Color Slate   = Color::Hex(0x64748Bu);
} // namespace Colors

// ---------------------------------------------------------------------------
// Literals:  using namespace ideX::literals;
//   0xFF8800_rgb   0xFF8800CC_rgba   "#ff8800"_hex
// ---------------------------------------------------------------------------
namespace literals {
constexpr Color operator""_rgb(unsigned long long v) { return Color::Hex(u32(v)); }
constexpr Color operator""_rgba(unsigned long long v) { return Color::HexA(u32(v)); }
constexpr Color operator""_hex(const char* s, std::size_t n) { return Color::Hex(std::string_view(s, n)); }
} // namespace literals

} // namespace ideX
