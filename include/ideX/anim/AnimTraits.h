#pragma once

#include "ideX/core/Color.h"

#include <array>
#include <concepts>

namespace ideX {

// ---------------------------------------------------------------------------
// AnimTraits<T>: how a type is decomposed into float components for animation.
//
// Every animation (springs, tweens, keyframes) works on a fixed-size float array,
// so supporting a new type only needs a specialization with:
//   kCount        number of float components
//   kRestEpsilon  displacement/velocity below which a spring is considered at rest
//   Store(v, out) write components
//   Load(in)      rebuild a value
// ---------------------------------------------------------------------------
template <class T>
struct AnimTraits;

template <>
struct AnimTraits<float> {
    static constexpr int kCount = 1;
    static constexpr float kRestEpsilon = 1e-3f;
    static void Store(const float& v, float* out) { out[0] = v; }
    static float Load(const float* in) { return in[0]; }
};

template <>
struct AnimTraits<Vec2> {
    static constexpr int kCount = 2;
    static constexpr float kRestEpsilon = 1e-2f;
    static void Store(const Vec2& v, float* out) { out[0] = v.x; out[1] = v.y; }
    static Vec2 Load(const float* in) { return {in[0], in[1]}; }
};

// Colors animate in premultiplied space, so fading from Transparent never passes
// through dark fringes (Transparent is black with zero alpha).
template <>
struct AnimTraits<Color> {
    static constexpr int kCount = 4;
    static constexpr float kRestEpsilon = 1e-3f;
    static void Store(const Color& c, float* out) {
        out[0] = c.r * c.a; out[1] = c.g * c.a; out[2] = c.b * c.a; out[3] = c.a;
    }
    static Color Load(const float* in) {
        float a = Saturate(in[3]);
        if (a <= 1e-6f) return {0, 0, 0, 0};
        return Color{in[0] / a, in[1] / a, in[2] / a, a}.Clamped();
    }
};

template <>
struct AnimTraits<Rect> {
    static constexpr int kCount = 4;
    static constexpr float kRestEpsilon = 1e-2f;
    static void Store(const Rect& r, float* out) { out[0] = r.x; out[1] = r.y; out[2] = r.w; out[3] = r.h; }
    static Rect Load(const float* in) { return {in[0], in[1], in[2], in[3]}; }
};

template <>
struct AnimTraits<CornerRadii> {
    static constexpr int kCount = 4;
    static constexpr float kRestEpsilon = 1e-2f;
    static void Store(const CornerRadii& r, float* out) {
        out[0] = r.topLeft; out[1] = r.topRight; out[2] = r.bottomRight; out[3] = r.bottomLeft;
    }
    static CornerRadii Load(const float* in) { return {in[0], in[1], in[2], in[3]}; }
};

template <>
struct AnimTraits<EdgeInsets> {
    static constexpr int kCount = 4;
    static constexpr float kRestEpsilon = 1e-2f;
    static void Store(const EdgeInsets& e, float* out) { out[0] = e.left; out[1] = e.top; out[2] = e.right; out[3] = e.bottom; }
    static EdgeInsets Load(const float* in) { return {in[0], in[1], in[2], in[3]}; }
};

template <class T>
concept Animatable = requires(const T& v, float* out, const float* in) {
    { AnimTraits<T>::kCount } -> std::convertible_to<int>;
    AnimTraits<T>::Store(v, out);
    { AnimTraits<T>::Load(in) } -> std::convertible_to<T>;
};

namespace anim {
template <class T>
using Components = std::array<float, AnimTraits<T>::kCount>;

template <class T>
Components<T> ToComponents(const T& v) {
    Components<T> c;
    AnimTraits<T>::Store(v, c.data());
    return c;
}
template <class T>
T FromComponents(const Components<T>& c) {
    return AnimTraits<T>::Load(c.data());
}
// Interpolation through components (t may be outside 0..1 for overshooting easings).
template <class T>
T Lerp(const T& a, const T& b, float t) {
    Components<T> ca = ToComponents(a), cb = ToComponents(b);
    for (size_t i = 0; i < ca.size(); ++i) ca[i] += (cb[i] - ca[i]) * t;
    return FromComponents<T>(ca);
}
} // namespace anim

} // namespace ideX
