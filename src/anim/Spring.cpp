#include "ideX/anim/Spring.h"

#include <cmath>

namespace ideX {

Spring Spring::FromResponse(float response, float dampingRatio, float m) {
    response = std::max(response, 1e-3f);
    m = std::max(m, 1e-4f);
    float omega = kTau / response;
    return {omega * omega * m, 2.0f * dampingRatio * omega * m, m};
}

float Spring::AngularFrequency() const {
    return std::sqrt(std::max(stiffness, 0.0f) / std::max(mass, 1e-4f));
}

float Spring::DampingRatio() const {
    float km = std::max(stiffness, 0.0f) * std::max(mass, 1e-4f);
    return km > 0.0f ? damping / (2.0f * std::sqrt(km)) : 1.0f;
}

// Closed-form solution of m x'' + c x' + k x = 0 over dt, written as a matrix on (x, v).
SpringStep SpringStep::Compute(const Spring& s, float dt) {
    SpringStep r;
    if (dt <= 0.0f) return r;
    float w = s.AngularFrequency();
    if (w <= 0.0f) {  // no spring force: only (linear) damping
        float m = std::max(s.mass, 1e-4f);
        float c = std::max(s.damping, 0.0f);
        if (c <= 0.0f) { r.xv = dt; return r; }
        float e = std::exp(-c / m * dt);
        r.xv = (1.0f - e) * m / c;
        r.vv = e;
        return r;
    }
    float z = std::max(s.DampingRatio(), 0.0f);
    // Doubles keep the exponentials accurate for stiff springs and long frames.
    double wd = w, t = dt, zd = z;
    if (std::fabs(zd - 1.0) < 1e-4) {
        // Critically damped.
        double e = std::exp(-wd * t);
        r.xx = float(e * (1.0 + wd * t));
        r.xv = float(e * t);
        r.vx = float(-e * wd * wd * t);
        r.vv = float(e * (1.0 - wd * t));
    } else if (zd < 1.0) {
        // Under-damped: decaying oscillation.
        double wdmp = wd * std::sqrt(1.0 - zd * zd);
        double e = std::exp(-zd * wd * t);
        double co = std::cos(wdmp * t), si = std::sin(wdmp * t);
        r.xx = float(e * (co + zd * wd / wdmp * si));
        r.xv = float(e * si / wdmp);
        r.vx = float(-e * si * wd * wd / wdmp);
        r.vv = float(e * (co - zd * wd / wdmp * si));
    } else {
        // Over-damped: sum of two decaying exponentials.
        double sq = std::sqrt(zd * zd - 1.0);
        double r1 = -wd * (zd - sq), r2 = -wd * (zd + sq);
        double e1 = std::exp(r1 * t), e2 = std::exp(r2 * t);
        double inv = 1.0 / (r2 - r1);
        r.xx = float((r2 * e1 - r1 * e2) * inv);
        r.xv = float((e2 - e1) * inv);
        r.vx = float(r1 * r2 * (e1 - e2) * inv);
        r.vv = float((r2 * e2 - r1 * e1) * inv);
    }
    return r;
}

} // namespace ideX
