#include "ideX/core/Color.h"

#include <cstdio>

namespace ideX {

namespace {

float SrgbToLinear(float c) {
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}
float LinearToSrgb(float c) {
    return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}
float WrapHue(float h) {
    h = std::fmod(h, 360.0f);
    return h < 0 ? h + 360.0f : h;
}
// Shortest-path hue interpolation.
float LerpHue(float a, float b, float t) {
    float d = std::fmod(b - a + 540.0f, 360.0f) - 180.0f;
    return WrapHue(a + d * t);
}
u8 ToByte(float v) { return u8(std::lround(Saturate(v) * 255.0f)); }

} // namespace

// ---------------------------------------------------------------------------
// Factories
// ---------------------------------------------------------------------------
Color Color::FromHSV(float hDeg, float s, float v, float a) {
    float h = WrapHue(hDeg) / 60.0f;
    s = ideX::Saturate(s);
    v = ideX::Saturate(v);
    float c = v * s;
    float x = c * (1.0f - std::fabs(std::fmod(h, 2.0f) - 1.0f));
    float m = v - c;
    float r = 0, g = 0, b = 0;
    switch (int(h) % 6) {
    case 0: r = c; g = x; break;
    case 1: r = x; g = c; break;
    case 2: g = c; b = x; break;
    case 3: g = x; b = c; break;
    case 4: r = x; b = c; break;
    default: r = c; b = x; break;
    }
    return {r + m, g + m, b + m, a};
}

Color Color::FromHSL(float hDeg, float s, float l, float a) {
    s = ideX::Saturate(s);
    l = ideX::Saturate(l);
    float v = l + s * std::min(l, 1.0f - l);
    float sv = v > 0 ? 2.0f * (1.0f - l / v) : 0.0f;
    return FromHSV(hDeg, sv, v, a);
}

Color Color::FromOklab(float L, float aa, float bb, float alpha) {
    float l_ = L + 0.3963377774f * aa + 0.2158037573f * bb;
    float m_ = L - 0.1055613458f * aa - 0.0638541728f * bb;
    float s_ = L - 0.0894841775f * aa - 1.2914855480f * bb;
    float l = l_ * l_ * l_, m = m_ * m_ * m_, s = s_ * s_ * s_;
    float r = +4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s;
    float g = -1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s;
    float b = -0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s;
    return FromLinear(r, g, b, alpha).Clamped();
}

Color Color::FromOklch(float L, float C, float hDeg, float alpha) {
    float h = Radians(hDeg);
    return FromOklab(L, C * std::cos(h), C * std::sin(h), alpha);
}

Color Color::FromKelvin(float kelvin, float a) {
    // Tanner Helland's approximation.
    float t = Clamp(kelvin, 1000.0f, 40000.0f) / 100.0f;
    float r, g, b;
    if (t <= 66) {
        r = 255;
        g = 99.4708025861f * std::log(t) - 161.1195681661f;
        b = t <= 19 ? 0 : 138.5177312231f * std::log(t - 10) - 305.0447927307f;
    } else {
        r = 329.698727446f * std::pow(t - 60, -0.1332047592f);
        g = 288.1221695283f * std::pow(t - 60, -0.0755148492f);
        b = 255;
    }
    return Color(r / 255.0f, g / 255.0f, b / 255.0f, a).Clamped();
}

Color Color::FromLinear(float r, float g, float b, float a) {
    auto enc = [](float c) { return c < 0 ? -LinearToSrgb(-c) : LinearToSrgb(c); };
    return {enc(r), enc(g), enc(b), a};
}

// ---------------------------------------------------------------------------
// Conversions
// ---------------------------------------------------------------------------
RGBA8 Color::ToRGBA8() const { return {ToByte(r), ToByte(g), ToByte(b), ToByte(a)}; }

HSV Color::ToHSV() const {
    float mx = std::max({r, g, b});
    float mn = std::min({r, g, b});
    float d = mx - mn;
    float h = 0;
    if (d > 1e-6f) {
        if (mx == r) h = 60.0f * std::fmod((g - b) / d, 6.0f);
        else if (mx == g) h = 60.0f * ((b - r) / d + 2.0f);
        else h = 60.0f * ((r - g) / d + 4.0f);
    }
    return {WrapHue(h), mx > 0 ? d / mx : 0.0f, mx, a};
}

HSL Color::ToHSL() const {
    HSV hsv = ToHSV();
    float l = hsv.v * (1.0f - hsv.s * 0.5f);
    float s = (l > 0 && l < 1) ? (hsv.v - l) / std::min(l, 1.0f - l) : 0.0f;
    return {hsv.h, s, l, a};
}

Color Color::ToLinear() const { return {SrgbToLinear(r), SrgbToLinear(g), SrgbToLinear(b), a}; }

Oklab Color::ToOklab() const {
    Color lin = ToLinear();
    float l = 0.4122214708f * lin.r + 0.5363325363f * lin.g + 0.0514459929f * lin.b;
    float m = 0.2119034982f * lin.r + 0.6806995451f * lin.g + 0.1073969566f * lin.b;
    float s = 0.0883024619f * lin.r + 0.2817188376f * lin.g + 0.6299787005f * lin.b;
    float l_ = std::cbrt(l), m_ = std::cbrt(m), s_ = std::cbrt(s);
    return {
        0.2104542553f * l_ + 0.7936177850f * m_ - 0.0040720468f * s_,
        1.9779984951f * l_ - 2.4285922050f * m_ + 0.4505937099f * s_,
        0.0259040371f * l_ + 0.7827717662f * m_ - 0.8086757660f * s_,
        a,
    };
}

Oklch Color::ToOklch() const {
    Oklab lab = ToOklab();
    float C = std::sqrt(lab.a * lab.a + lab.b * lab.b);
    float h = C > 1e-5f ? WrapHue(Degrees(std::atan2(lab.b, lab.a))) : 0.0f;
    return {lab.L, C, h, lab.alpha};
}

std::string Color::ToHexString(bool withAlpha) const {
    RGBA8 c = ToRGBA8();
    char buf[16];
    if (withAlpha) std::snprintf(buf, sizeof(buf), "#%02x%02x%02x%02x", c.r, c.g, c.b, c.a);
    else std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", c.r, c.g, c.b);
    return buf;
}

// ---------------------------------------------------------------------------
// Modifiers
// ---------------------------------------------------------------------------
Color Color::WithHue(float hDeg) const { HSL c = ToHSL(); c.h = hDeg; return c; }
Color Color::WithSaturation(float s) const { HSL c = ToHSL(); c.s = s; return c; }
Color Color::WithLightness(float l) const { HSL c = ToHSL(); c.l = l; return c; }
Color Color::WithValue(float v) const { HSV c = ToHSV(); c.v = v; return c; }
Color Color::RotateHue(float degrees) const { HSL c = ToHSL(); c.h = WrapHue(c.h + degrees); return c; }
Color Color::Lighten(float amount) const { HSL c = ToHSL(); c.l = ideX::Saturate(c.l + amount); return c; }
Color Color::Darken(float amount) const { HSL c = ToHSL(); c.l = ideX::Saturate(c.l - amount); return c; }
Color Color::Saturated(float amount) const { HSL c = ToHSL(); c.s = ideX::Saturate(c.s + amount); return c; }
Color Color::Desaturated(float amount) const { HSL c = ToHSL(); c.s = ideX::Saturate(c.s - amount); return c; }
Color Color::Grayscale() const {
    float L = ToOklab().L;
    return Color(Oklab{L, 0, 0, a});
}

float Color::Luminance() const {
    Color lin = ToLinear();
    return 0.2126f * lin.r + 0.7152f * lin.g + 0.0722f * lin.b;
}

float Color::ContrastRatio(const Color& other) const {
    float l1 = Luminance(), l2 = other.Luminance();
    if (l1 < l2) std::swap(l1, l2);
    return (l1 + 0.05f) / (l2 + 0.05f);
}

Color Color::ContrastingText() const {
    return ContrastRatio(Colors::White) >= ContrastRatio(Colors::Black) ? Colors::White : Colors::Black;
}

Color Color::Mix(const Color& x, const Color& y, float t, ColorSpace space) {
    switch (space) {
    case ColorSpace::sRGB:
        break;
    case ColorSpace::LinearRGB: {
        Color a = x.ToLinear(), b = y.ToLinear();
        Color m = Lerp(a, b, t);
        return FromLinear(m.r, m.g, m.b, m.a);
    }
    case ColorSpace::HSV: {
        HSV a = x.ToHSV(), b = y.ToHSV();
        // Achromatic endpoints keep the other side's hue to avoid swinging through red.
        if (a.s < 1e-4f) a.h = b.h;
        if (b.s < 1e-4f) b.h = a.h;
        return HSV{LerpHue(a.h, b.h, t), Lerp(a.s, b.s, t), Lerp(a.v, b.v, t), Lerp(a.a, b.a, t)};
    }
    case ColorSpace::HSL: {
        HSL a = x.ToHSL(), b = y.ToHSL();
        if (a.s < 1e-4f) a.h = b.h;
        if (b.s < 1e-4f) b.h = a.h;
        return HSL{LerpHue(a.h, b.h, t), Lerp(a.s, b.s, t), Lerp(a.l, b.l, t), Lerp(a.a, b.a, t)};
    }
    case ColorSpace::Oklab: {
        Oklab a = x.ToOklab(), b = y.ToOklab();
        return Oklab{Lerp(a.L, b.L, t), Lerp(a.a, b.a, t), Lerp(a.b, b.b, t), Lerp(a.alpha, b.alpha, t)};
    }
    case ColorSpace::Oklch: {
        Oklch a = x.ToOklch(), b = y.ToOklch();
        if (a.C < 1e-4f) a.h = b.h;
        if (b.C < 1e-4f) b.h = a.h;
        return Oklch{Lerp(a.L, b.L, t), Lerp(a.C, b.C, t), LerpHue(a.h, b.h, t), Lerp(a.alpha, b.alpha, t)};
    }
    }
    // sRGB: interpolate premultiplied so fading to transparent doesn't darken.
    Color a = x.Premultiplied(), b = y.Premultiplied();
    return Lerp(a, b, t).Unpremultiplied();
}

} // namespace ideX
