#include "ideX/anim/Easing.h"

#include "ideX/core/Math.h"

#include <cmath>

namespace ideX {
namespace {

float BounceOut(float t) {
    constexpr float n = 7.5625f, d = 2.75f;
    if (t < 1.0f / d) return n * t * t;
    if (t < 2.0f / d) { t -= 1.5f / d; return n * t * t + 0.75f; }
    if (t < 2.5f / d) { t -= 2.25f / d; return n * t * t + 0.9375f; }
    t -= 2.625f / d;
    return n * t * t + 0.984375f;
}

// "In" form of each family; Out and InOut are derived from it.
float EvalIn(const Easing& e, float t) {
    switch (e.type) {
    case Easing::Type::Sine: return 1.0f - std::cos(t * kPi * 0.5f);
    case Easing::Type::Quad: return t * t;
    case Easing::Type::Cubic: return t * t * t;
    case Easing::Type::Quart: return t * t * t * t;
    case Easing::Type::Quint: return t * t * t * t * t;
    case Easing::Type::Expo: return t <= 0.0f ? 0.0f : std::pow(2.0f, 10.0f * t - 10.0f);
    case Easing::Type::Circ: return 1.0f - std::sqrt(std::max(0.0f, 1.0f - t * t));
    case Easing::Type::Back: {
        float s = e.a;
        return t * t * ((s + 1.0f) * t - s);
    }
    case Easing::Type::Elastic: {
        if (t <= 0.0f || t >= 1.0f) return t;
        float amp = std::max(1.0f, e.a);
        float period = e.b > 0.0f ? e.b : 0.3f;
        float s = period / kTau * std::asin(1.0f / amp);
        float u = t - 1.0f;
        return -(amp * std::pow(2.0f, 10.0f * u) * std::sin((u - s) * kTau / period));
    }
    case Easing::Type::Bounce: return 1.0f - BounceOut(1.0f - t);
    default: return t;
    }
}

// CSS cubic-bezier: solve x(u) = t for u, return y(u).
float CubicBezier(float x1, float y1, float x2, float y2, float t) {
    // Polynomial coefficients for P(u) = ((a u + b) u + c) u.
    float cx = 3.0f * x1, bx = 3.0f * (x2 - x1) - cx, ax = 1.0f - cx - bx;
    float cy = 3.0f * y1, by = 3.0f * (y2 - y1) - cy, ay = 1.0f - cy - by;
    auto sampleX = [&](float u) { return ((ax * u + bx) * u + cx) * u; };
    auto sampleY = [&](float u) { return ((ay * u + by) * u + cy) * u; };
    auto slopeX = [&](float u) { return (3.0f * ax * u + 2.0f * bx) * u + cx; };

    float u = t;
    for (int i = 0; i < 8; ++i) {  // Newton-Raphson
        float err = sampleX(u) - t;
        if (std::fabs(err) < 1e-6f) return sampleY(u);
        float d = slopeX(u);
        if (std::fabs(d) < 1e-6f) break;
        u -= err / d;
    }
    // Bisection fallback (flat regions).
    float lo = 0.0f, hi = 1.0f;
    u = t;
    for (int i = 0; i < 32; ++i) {
        float x = sampleX(u);
        if (std::fabs(x - t) < 1e-6f) break;
        if (x < t) lo = u; else hi = u;
        u = 0.5f * (lo + hi);
    }
    return sampleY(u);
}

float StepsEase(int count, Easing::StepPosition pos, float t) {
    float n = float(count);
    float step = std::floor(t * n);
    float jumps = n;
    switch (pos) {
    case Easing::StepPosition::Start: step += 1.0f; break;
    case Easing::StepPosition::None: jumps = n - 1.0f; break;
    case Easing::StepPosition::Both: step += 1.0f; jumps = n + 1.0f; break;
    case Easing::StepPosition::End: break;
    }
    if (t >= 1.0f) return 1.0f;
    if (jumps <= 0.0f) return t < 1.0f ? 0.0f : 1.0f;
    return Saturate(step / jumps);
}

} // namespace

float Easing::Evaluate(float t) const {
    if (t <= 0.0f) {
        if (type == Type::Steps) return StepsEase(int(a), StepPosition(int(b)), 0.0f);
        return 0.0f;
    }
    if (t >= 1.0f) return 1.0f;
    switch (type) {
    case Type::Linear: return t;
    case Type::Bezier: return CubicBezier(a, b, c, d, t);
    case Type::Steps: return StepsEase(int(a), StepPosition(int(b)), t);
    case Type::Custom: return fn ? fn(t) : t;
    default: break;
    }
    switch (mode) {
    case Mode::In: return EvalIn(*this, t);
    case Mode::Out: return 1.0f - EvalIn(*this, 1.0f - t);
    case Mode::InOut:
        return t < 0.5f ? 0.5f * EvalIn(*this, 2.0f * t) : 1.0f - 0.5f * EvalIn(*this, 2.0f - 2.0f * t);
    }
    return t;
}

} // namespace ideX
