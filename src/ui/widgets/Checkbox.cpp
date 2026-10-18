#include "ideX/ui/widgets/Checkbox.h"

#include "../Internal.h"

#include <algorithm>

namespace ideX::ui {
namespace {
constexpr float kBox = 18.0f;
constexpr float kTextGap = 8.0f;
} // namespace

Checkbox::Checkbox(std::string t, bool checked) : text(std::move(t)), checked_(checked) {
    focusable = true;
    cursor = Cursor::Hand;
    check_.Snap(checked ? 1.0f : 0.0f);
    fill_.Snap(checked ? 1.0f : 0.0f);
}

void Checkbox::SetChecked(bool checked, bool notify) {
    if (checked == checked_) return;
    checked_ = checked;
    const Theme& t = GetTheme();
    if (checked) {
        // Fill first, then draw the mark.
        fill_.Set(1.0f, Transition(0.12f, Easing::OutCubic()));
        check_.Set(1.0f, Transition(0.24f, Easing::OutCubic()).Delay(0.06f));
        pop_.Snap(1.0f);
        pop_.Set(0.0f, t.springBouncy);
    } else {
        check_.Set(0.0f, Transition(0.12f, Easing::InCubic()));
        fill_.Set(0.0f, Transition(0.16f, Easing::OutCubic()).Delay(0.06f));
    }
    Invalidate();
    if (notify && onChange) onChange(checked_);
}

void Checkbox::OnUpdate(float) { state_.Update(*this); }

Vec2 Checkbox::OnMeasure(Vec2) {
    const Theme& t = GetTheme();
    Vec2 ts = text.empty() ? Vec2{} : MeasureText(t.Font(), t.fontSize, text);
    return {kBox + (text.empty() ? 0.0f : kTextGap + ts.x), std::max(kBox + 4.0f, ts.y)};
}

void Checkbox::OnPaint(DrawList& dl) {
    Widget::OnPaint(dl);
    const Theme& t = GetTheme();
    Rect content = ContentRect();
    Rect box{content.x, content.y + (content.h - kBox) * 0.5f, kBox, kBox};
    float alpha = state_.Alpha();
    if (alpha < 1.0f) dl.PushOpacity(alpha);

    float scale = 1.0f - 0.08f * state_.press.Value() + 0.10f * pop_.Value();
    dl.PushTransform(Transform2D::Around(box.Center(), Transform2D::Scale(scale)));
    float f = Saturate(fill_.Value());
    float hover = state_.hover.Value();
    CornerRadii radii(5.0f);
    // Hover halo.
    if (hover > 0.01f) dl.FillRect(box.Expanded(4.0f), t.hoverOverlay.MultiplyAlpha(hover), CornerRadii(8.0f));
    Color fillColor = Color::Mix(t.control, t.accent, f);
    dl.FillRect(box, fillColor, radii);
    Color border = Color::Mix(Color::Mix(t.borderStrong, t.textMuted, hover * 0.5f), t.accent, f);
    dl.StrokeRect(box, border, 1.5f, radii, StrokeAlign::Inside);
    if (check_.Value() > 0.001f) {
        const Vec2 pts[] = {
            {box.x + box.w * 0.25f, box.y + box.h * 0.53f},
            {box.x + box.w * 0.43f, box.y + box.h * 0.71f},
            {box.x + box.w * 0.77f, box.y + box.h * 0.32f},
        };
        StrokeStyle s(2.0f, LineCap::Round, LineJoin::Round);
        s.Trim(0.0f, Saturate(check_.Value()));
        dl.Polyline(pts, t.onAccent, s);
    }
    dl.PopTransform();
    DrawFocusRing(dl, box, radii, t, state_.focus.Value());

    if (!text.empty()) {
        Rect tr{box.Right() + kTextGap, content.y, std::max(0.0f, content.Right() - box.Right() - kTextGap), content.h};
        DrawTextIn(dl, t.Font(), t.fontSize, tr, text, IsEnabled() ? t.text : t.textDisabled);
    }
    if (alpha < 1.0f) dl.PopOpacity();
}

bool Checkbox::OnMouseDown(const MouseEvent& e) { return e.button == MouseButton::Left; }

void Checkbox::OnClick(const MouseEvent&) {
    Toggle();
    if (onClick) onClick();
}

bool Checkbox::OnKeyDown(const KeyEvent& e) {
    if ((e.key == Key::Space || e.key == Key::Enter) && !e.repeat) {
        Toggle();
        return true;
    }
    return false;
}

} // namespace ideX::ui
