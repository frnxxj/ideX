#pragma once

#include "ideX/core/Math.h"

namespace ideX {

// ---------------------------------------------------------------------------
// Spring: damped harmonic oscillator parameters (mass-spring-damper).
//
// Integration is analytic (closed-form solution of the ODE for the under-,
// critically and over-damped cases), so it is exact and stable for any dt:
// a 100 ms hitch moves the spring exactly where it would have been.
//
//     Spring s = Spring::Snappy();
//     Spring s = Spring::FromResponse(0.35f, 0.8f);  // SwiftUI-style parameters
// ---------------------------------------------------------------------------
struct Spring {
    float stiffness = 170.0f;  // k
    float damping = 26.0f;     // c
    float mass = 1.0f;         // m

    constexpr Spring() = default;
    constexpr Spring(float k, float c, float m = 1.0f) : stiffness(k), damping(c), mass(m) {}

    // Presets (damping ratio in parentheses).
    static constexpr Spring Default() { return {170.0f, 26.0f}; }  // ~critical (1.0), no overshoot
    static constexpr Spring Gentle() { return {120.0f, 14.0f}; }   // soft, slight overshoot (0.64)
    static constexpr Spring Snappy() { return {400.0f, 34.0f}; }   // fast UI feedback (0.85)
    static constexpr Spring Bouncy() { return {260.0f, 14.0f}; }   // playful overshoot (0.43)
    static constexpr Spring Stiff() { return {600.0f, 49.0f}; }    // quick and solid (1.0)
    static constexpr Spring Slow() { return {80.0f, 18.0f}; }      // relaxed (1.0)

    // `response`: period of the undamped oscillation in seconds (how fast it moves).
    // `dampingRatio`: 1 = no overshoot, < 1 bouncy, > 1 sluggish.
    static Spring FromResponse(float response, float dampingRatio = 1.0f, float mass = 1.0f);

    float AngularFrequency() const;  // undamped omega0 = sqrt(k/m)
    float DampingRatio() const;      // zeta = c / (2 sqrt(k m))

    constexpr bool operator==(const Spring&) const = default;
};

// Exact state transition of a spring over a fixed dt, as a 2x2 matrix acting on
// (displacement, velocity). Computed once per frame and applied to every component.
struct SpringStep {
    float xx = 1.0f, xv = 0.0f;  // x' = xx * x + xv * v
    float vx = 0.0f, vv = 1.0f;  // v' = vx * x + vv * v

    static SpringStep Compute(const Spring& spring, float dt);

    void Apply(float& x, float& v) const {
        float nx = xx * x + xv * v;
        float nv = vx * x + vv * v;
        x = nx;
        v = nv;
    }
};

} // namespace ideX
