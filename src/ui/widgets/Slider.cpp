#include "ideX/ui/widgets/Slider.h"

#include "../Internal.h"

#include <algorithm>
#include <cmath>

namespace ideX::ui {
namespace {
constexpr float kThumb = 8.0f;
constexpr float kTrackH = 4.0f;
} // namespace

Slider::Slider(float mn, float mx, float value) : min(mn), max(mx) {
    focusable = true;
    cursor = Cursor::Hand;
    value_ = std::clamp(value, std::min(mn, mx), std::max(mn, mx));
    visual_.Snap(Normalized());
}

float Slider::Normalized() const { return max != min ? Saturate((value_ - min) / (max - min)) : 0.0f; }

void Slider::SetValue(float v, bool notify) {
    float lo = std::min(min, max), hi = std::max(min, max);
    v = std::clamp(v, lo, hi);
    if (step > 0.0f && v != max && v != min) v = std::clamp(min + std::round((v - min) / step) * step, lo, hi);
    if (v == value_) return;
    value_ = v;
    const Theme& t = GetTheme();
    visual_.Set(Normalized(), dragging_ ? Transition(Spring::FromResponse(0.12f, 1.0f)) : Transition(t.spring));
    Invalidate();
    if (notify && onChange) onChange(value_);
}

Rect Slider::TrackRect() const {
    Rect c = ContentRect();
    float pad = kThumb + 2.0f;
    return {c.x + pad, c.Center().y - kTrackH * 0.5f, std::max(0.0f, c.w - pad * 2.0f), kTrackH};
}

void Slider::SetFromX(float x) {
    Rect tr = TrackRect();
    float n = tr.w > 0.0f ? Saturate((x - tr.x) / tr.w) : 0.0f;
    SetValue(min + n * (max - min));
}

void Slider::OnUpdate(float) {
    state_.Update(*this);
    grow_.Set(dragging_ ? 1.0f : (IsHovered() && IsEnabled() ? 0.5f : 0.0f), GetTheme().springFast);
    if (!init_) {
        visual_.Snap(Normalized());
        init_ = true;
    }
}

Vec2 Slider::OnMeasure(Vec2 available) {
    float w = std::isfinite(available.x) && available.x > 0.0f ? std::min(available.x, 240.0f) : 200.0f;
    return {w, kThumb * 2.0f + 8.0f};
}

void Slider::OnPaint(DrawList& dl) {
    Widget::OnPaint(dl);
    const Theme& t = GetTheme();
    float alpha = state_.Alpha();
    if (alpha < 1.0f) dl.PushOpacity(alpha);
    Rect tr = TrackRect();
    CornerRadii pill(kTrackH * 0.5f);
    float n = std::clamp(visual_.Value(), -0.05f, 1.05f);
    float thumbX = tr.x + tr.w * Saturate(n);
    Vec2 c{thumbX, tr.Center().y};

    dl.FillRect(tr, t.track, pill);
    Rect filled{tr.x, tr.y, thumbX - tr.x, tr.h};
    if (filled.w > 0.0f) dl.FillRect(filled, Paint::Horizontal(t.accent.WithAlpha(0.85f), t.accent), pill);

    float g = grow_.Value();
    float r = kThumb + 2.0f * g;
    // Halo while dragging / focused.
    float halo = std::max(g * 0.8f, state_.focus.Value());
    if (halo > 0.01f) dl.FillCircle(c, r + 6.0f, t.accent.WithAlpha(0.16f * halo));
    dl.Shadow(Rect::FromCenter(c, {r * 2.0f, r * 2.0f}), CornerRadii(r), {{0.0f, 1.5f}, 4.0f, 0.0f, Color::Black(0.35f)});
    dl.FillCircle(c, r, Colors::White);
    dl.StrokeCircle(c, r - 1.0f, t.accent.WithAlpha(0.9f), 2.0f);
    if (alpha < 1.0f) dl.PopOpacity();
}

bool Slider::OnMouseDown(const MouseEvent& e) {
    if (e.button != MouseButton::Left) return false;
    dragging_ = true;
    SetFromX(e.pos.x);
    return true;
}

bool Slider::OnMouseMove(const MouseEvent& e) {
    if (!dragging_) return false;
    SetFromX(e.pos.x);
    return true;
}

bool Slider::OnMouseUp(const MouseEvent& e) {
    if (e.button == MouseButton::Left) dragging_ = false;
    return true;
}

bool Slider::OnKeyDown(const KeyEvent& e) {
    float range = max - min;
    float s = step > 0.0f ? std::copysign(step, range) : range * 0.01f;
    // The final interval can be shorter than a full step.
    float previous = value_ - s;
    if (step > 0.0f && value_ == max)
        previous = min + (std::ceil(std::fabs(range) / step) - 1.0f) * s;
    switch (e.key) {
    case Key::Left:
    case Key::Down: SetValue(previous); return true;
    case Key::Right:
    case Key::Up: SetValue(value_ + s); return true;
    case Key::PageDown: SetValue(value_ - range * 0.1f); return true;
    case Key::PageUp: SetValue(value_ + range * 0.1f); return true;
    case Key::Home: SetValue(min); return true;
    case Key::End: SetValue(max); return true;
    default: return false;
    }
}

} // namespace ideX::ui
