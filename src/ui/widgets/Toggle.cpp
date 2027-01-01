#include "ideX/ui/widgets/Toggle.h"

#include "../Internal.h"

#include <algorithm>

namespace ideX::ui {
namespace {
constexpr float kTrackW = 40.0f;
constexpr float kToggleTrackH = 22.0f;
constexpr float kInset = 3.0f;
constexpr float kToggleTextGap = 10.0f;
} // namespace

Toggle::Toggle(std::string t, bool on) : text(std::move(t)), on_(on) {
    focusable = true;
    cursor = Cursor::Hand;
    pos_.Snap(on ? 1.0f : 0.0f);
}

void Toggle::SetOn(bool on, bool notify) {
    if (on == on_) return;
    on_ = on;
    pos_.Set(on ? 1.0f : 0.0f, Spring::FromResponse(0.38f, 0.62f));
    Invalidate();
    if (notify && onChange) onChange(on_);
}

void Toggle::OnUpdate(float) {
    state_.Update(*this);
    stretch_.Set(IsPressed() ? 1.0f : 0.0f, GetTheme().springFast);
}

Vec2 Toggle::OnMeasure(Vec2) {
    const Theme& t = GetTheme();
    Vec2 ts = text.empty() ? Vec2{} : MeasureText(t.Font(), t.fontSize, text);
    return {kTrackW + (text.empty() ? 0.0f : kToggleTextGap + ts.x), std::max(kToggleTrackH + 4.0f, ts.y)};
}

void Toggle::OnPaint(DrawList& dl) {
    Widget::OnPaint(dl);
    const Theme& t = GetTheme();
    Rect content = ContentRect();
    const float scale = std::min({1.0f, content.w / kTrackW, content.h / kToggleTrackH});
    if (scale <= 0.0f) return;
    const float height = kToggleTrackH * scale, inset = kInset * scale;
    Rect track{content.x, content.y + (content.h - height) * 0.5f, kTrackW * scale, height};
    float alpha = state_.Alpha();
    if (alpha < 1.0f) dl.PushOpacity(alpha);

    float p = pos_.Value();
    float on = Saturate(p);
    float hover = state_.hover.Value();
    CornerRadii pill(height * 0.5f);
    Color trackColor = Color::Mix(t.track, t.accent, on);
    if (hover > 0.0f) trackColor = Color::Mix(trackColor, on > 0.5f ? t.accentHover : t.controlHover, hover * 0.6f);
    dl.FillRect(track, trackColor, pill);
    dl.Shadow(track, pill, {{0.0f, 1.0f}, 3.0f, 0.0f, Color::Black(0.25f * (1.0f - on)), true, true});

    // Knob: stretches towards the travel direction while pressed.
    float knobH = height - inset * 2.0f;
    float knobW = knobH + 6.0f * scale * Saturate(stretch_.Value());
    float travel = track.w - inset * 2.0f - knobW;
    Rect knob{track.x + inset + travel * on, track.y + inset, knobW, knobH};
    dl.Shadow(knob, CornerRadii(knobH * 0.5f), {{0.0f, 1.5f}, 4.0f, 0.0f, Color::Black(0.30f)});
    dl.FillRect(knob, Colors::White, CornerRadii(knobH * 0.5f));
    DrawFocusRing(dl, track, pill, t, state_.focus.Value());

    if (!text.empty()) {
        Rect tr{track.Right() + kToggleTextGap, content.y, std::max(0.0f, content.Right() - track.Right() - kToggleTextGap), content.h};
        DrawTextIn(dl, t.Font(), t.fontSize, tr, text, IsEnabled() ? t.text : t.textDisabled);
    }
    if (alpha < 1.0f) dl.PopOpacity();
}

bool Toggle::OnMouseDown(const MouseEvent& e) { return e.button == MouseButton::Left; }

void Toggle::OnClick(const MouseEvent&) {
    SetOn(!on_);
    if (onClick) onClick();
}

bool Toggle::OnKeyDown(const KeyEvent& e) {
    if ((e.key == Key::Space || e.key == Key::Enter) && !e.repeat) {
        SetOn(!on_);
        return true;
    }
    if (e.key == Key::Left || e.key == Key::Right) {
        SetOn(e.key == Key::Right);
        return true;
    }
    return false;
}

} // namespace ideX::ui
