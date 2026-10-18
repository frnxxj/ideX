#include "ideX/ui/widgets/ProgressBar.h"

#include "../Internal.h"

#include <algorithm>
#include <cmath>

namespace ideX::ui {

// ===========================================================================
// ProgressBar
// ===========================================================================
ProgressBar::ProgressBar(float value) : value_(Saturate(value)) { shown_.Snap(value_); }

void ProgressBar::SetValue(float v) {
    v = Saturate(v);
    if (v == value_) return;
    value_ = v;
    shown_.Set(v, Spring::FromResponse(0.45f, 0.9f));
    Invalidate();
}

void ProgressBar::OnUpdate(float dt) {
    if (indeterminate) {
        phase_ += dt;
        RequestFrame();  // stops automatically when the bar is hidden
    }
}

Vec2 ProgressBar::OnMeasure(Vec2 available) {
    float w = std::isfinite(available.x) && available.x > 0.0f ? std::min(available.x, 240.0f) : 200.0f;
    return {w, thickness};
}

void ProgressBar::OnPaint(DrawList& dl) {
    Widget::OnPaint(dl);
    const Theme& t = GetTheme();
    Rect c = ContentRect();
    Rect track{c.x, c.Center().y - thickness * 0.5f, c.w, thickness};
    CornerRadii pill(thickness * 0.5f);
    Color fill = color ? *color : t.accent;
    dl.FillRect(track, t.track, pill);
    Paint grad = Paint::Horizontal(fill.WithAlpha(0.75f * fill.a), fill);

    if (indeterminate) {
        const float period = 1.7f;
        float p = std::fmod(phase_, period) / period;
        Easing e = Easing::InOutCubic();
        float head = e(Saturate(p / 0.72f));
        float tail = e(Saturate((p - 0.28f) / 0.72f));
        Rect seg{track.x + track.w * tail, track.y, track.w * (head - tail), track.h};
        if (seg.w > 0.5f) {
            dl.PushClipRect(track, thickness * 0.5f);
            dl.FillRect(seg, grad, pill);
            dl.PopClipRect();
        }
        return;
    }
    float v = std::clamp(shown_.Value(), 0.0f, 1.0f);
    if (v <= 0.0f) return;
    Rect seg{track.x, track.y, std::max(thickness, track.w * v), track.h};
    dl.FillRect(seg, grad, pill);
}

// ===========================================================================
// Spinner
// ===========================================================================
Spinner::Spinner(float s) : size(s) { hitTestVisible = false; }

void Spinner::OnUpdate(float dt) {
    time_ += dt;
    RequestFrame();  // continuous, but only while visible (OnUpdate stops when hidden)
}

Vec2 Spinner::OnMeasure(Vec2) { return {size, size}; }

void Spinner::OnPaint(DrawList& dl) {
    Widget::OnPaint(dl);
    const Theme& t = GetTheme();
    Rect c = ContentRect();
    Vec2 center = c.Center();
    float radius = std::max(1.0f, std::min(c.w, c.h) * 0.5f - thickness * 0.5f);
    Color col = color ? *color : t.accent;
    dl.StrokeCircle(center, radius, col.MultiplyAlpha(0.15f), thickness);
    // The arc grows and shrinks while the whole thing rotates: tail and head ease at different times.
    const float cycle = 1.4f;
    float k = std::fmod(time_, cycle) / cycle;
    Easing e = Easing::InOutSine();
    float headF = e(Saturate(k / 0.5f));
    float tailF = e(Saturate((k - 0.5f) / 0.5f));
    float base = time_ * kTau * 0.65f + std::floor(time_ / cycle) * kTau * 0.75f;
    float start = base + tailF * kTau * 0.75f;
    float sweep = 0.08f * kTau + (headF - tailF) * kTau * 0.75f;
    dl.Arc(center, radius, start, sweep, col, thickness, LineCap::Round);
}

} // namespace ideX::ui
