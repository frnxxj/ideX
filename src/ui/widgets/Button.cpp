#include "ideX/ui/widgets/Button.h"

#include "../Internal.h"

#include <algorithm>

namespace ideX::ui {

Button::Button(std::string t, ButtonVariant v) : text(std::move(t)), variant(v) {
    focusable = true;
    cursor = Cursor::Hand;
    layout.padding = EdgeInsets(14.0f, 6.0f);
}

void Button::OnUpdate(float) {
    state_.Update(*this);
    const Theme& t = GetTheme();
    Color base, hover, pressed, fg;
    switch (variant) {
    case ButtonVariant::Primary:
        base = t.accent; hover = t.accentHover; pressed = t.accentPressed; fg = t.onAccent;
        break;
    case ButtonVariant::Danger:
        base = t.danger; hover = t.danger.Lighten(0.06f); pressed = t.danger.Darken(0.08f); fg = Colors::White;
        break;
    case ButtonVariant::Ghost:
        base = t.hoverOverlay.WithAlpha(0.0f); hover = t.hoverOverlay; pressed = t.hoverOverlay.MultiplyAlpha(1.8f);
        fg = t.text;
        break;
    case ButtonVariant::Secondary:
    default:
        base = t.control; hover = t.controlHover; pressed = t.controlPressed; fg = t.text;
        break;
    }
    Color target = base;
    if (IsEnabled()) {
        if (IsPressed() && IsHovered()) target = pressed;
        else if (IsHovered()) target = hover;
    }
    if (!init_) {
        fill_.Snap(target);
        textColor_.Snap(fg);
        init_ = true;
    } else {
        fill_.Set(target, Transition(t.durationFast, Easing::OutCubic()));
        textColor_.Set(fg, Transition(t.duration, Easing::OutCubic()));
    }
}

Vec2 Button::OnMeasure(Vec2) {
    const Theme& t = GetTheme();
    float size = fontSize > 0.0f ? fontSize : t.fontSize;
    const FontPtr& font = t.Font();
    float w = 0.0f;
    if (!icon.empty()) w += MeasureText(font, size * 1.15f, icon).x;
    if (!text.empty()) w += MeasureText(font, size, text).x + (icon.empty() ? 0.0f : 7.0f);
    float h = std::max(TextLineHeight(font, size), t.controlHeight - layout.padding.VerticalSum());
    return {w, h};
}

void Button::OnPaint(DrawList& dl) {
    const Theme& t = GetTheme();
    Rect r = Bounds();
    // Squash on press (and briefly on keyboard activation).
    float squash = std::max(state_.press.Value(), keyFlash_.Value());
    float s = 1.0f - 0.04f * squash;
    bool scaled = s != 1.0f;
    if (scaled) dl.PushTransform(Transform2D::Around(r.Center(), Transform2D::Scale(s)));
    float alpha = state_.Alpha();
    if (alpha < 1.0f) dl.PushOpacity(alpha);

    CornerRadii radii = CornerRadii(t.radius).Fitted(r.w, r.h);
    BoxStyle box;
    box.Radius(radii).Fill(fill_.Value());
    float hover = state_.hover.Value();
    switch (variant) {
    case ButtonVariant::Primary:
    case ButtonVariant::Danger:
        // Soft top light + subtle depth, like a Figma "button" component.
        box.Fill(Paint::Vertical(Color::White(0.10f + 0.04f * hover), Color::White(0.0f)));
        box.Shadow({{0.0f, 1.0f}, 0.0f, 0.0f, Color::White(0.18f), true, true});
        box.Shadow({{0.0f, 2.0f + 2.0f * hover}, 6.0f + 6.0f * hover, -1.0f, fill_.Value().WithAlpha(0.25f + 0.15f * hover)});
        break;
    case ButtonVariant::Secondary:
        box.Stroke(t.border, t.borderWidth);
        box.Shadow({{0.0f, 1.0f}, 2.0f, 0.0f, t.shadow.MultiplyAlpha(0.35f)});
        break;
    case ButtonVariant::Ghost: break;
    }
    if (style.IsEmpty()) DrawBox(dl, r, box);
    else DrawBox(dl, r, style);

    // Content: icon + text, centered.
    float size = fontSize > 0.0f ? fontSize : t.fontSize;
    const FontPtr& font = t.Font();
    Rect content = ContentRect();
    float iconW = icon.empty() ? 0.0f : MeasureText(font, size * 1.15f, icon).x;
    float textW = text.empty() ? 0.0f : MeasureText(font, size, text).x;
    float total = iconW + textW + (iconW > 0.0f && textW > 0.0f ? 7.0f : 0.0f);
    float x = content.x + std::max(0.0f, (content.w - total) * 0.5f);
    if (iconW > 0.0f) {
        DrawTextIn(dl, font, size * 1.15f, {x, content.y, iconW, content.h}, icon, textColor_.Value(), TextAlign::Left);
        x += iconW + 7.0f;
    }
    if (textW > 0.0f)
        DrawTextIn(dl, font, size, {x, content.y, std::min(textW, content.Right() - x), content.h}, text, textColor_.Value(),
                   TextAlign::Left, TextVAlign::Center, false, true);

    if (alpha < 1.0f) dl.PopOpacity();
    DrawFocusRing(dl, r, radii, t, state_.focus.Value());
    if (scaled) dl.PopTransform();
}

bool Button::OnMouseDown(const MouseEvent& e) { return e.button == MouseButton::Left; }

bool Button::OnKeyDown(const KeyEvent& e) {
    if ((e.key == Key::Enter || e.key == Key::Space) && !e.repeat) {
        keyFlash_.Snap(1.0f);
        keyFlash_.Set(0.0f, GetTheme().springFast);
        if (onClick) onClick();
        return true;
    }
    return false;
}

} // namespace ideX::ui
