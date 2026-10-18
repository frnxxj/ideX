#include "ideX/ui/widgets/Label.h"

#include "../Internal.h"

namespace ideX::ui {

Label::Label(std::string t, Role r) : text(std::move(t)), role(r) { hitTestVisible = false; }

float Label::ResolvedFontSize() const {
    if (fontSize > 0.0f) return fontSize;
    const Theme& t = GetTheme();
    switch (role) {
    case Role::Small: return t.fontSizeSmall;
    case Role::Large: return t.fontSizeLarge;
    case Role::Title: return t.fontSizeTitle;
    default: return t.fontSize;
    }
}

const FontPtr& Label::ResolvedFont() const {
    if (font) return font;
    const Theme& t = GetTheme();
    return role == Role::Title || role == Role::Large ? t.BoldFont() : t.Font();
}

void Label::OnUpdate(float) {
    const Theme& t = GetTheme();
    Color target = color ? *color : (role == Role::Muted || role == Role::Small ? t.textMuted : t.text);
    if (!IsEnabled()) target = t.textDisabled;
    if (!colorInit_) {
        color_.Snap(target);
        colorInit_ = true;
    } else {
        color_.Set(target, Transition(t.duration, Easing::OutCubic()));
    }
}

Vec2 Label::OnMeasure(Vec2 available) {
    Vec2 s = MeasureText(ResolvedFont(), ResolvedFontSize(), text, wrap ? available.x : 0.0f);
    if (ellipsis && available.x < s.x) s.x = available.x;
    return s;
}

void Label::OnPaint(DrawList& dl) {
    Widget::OnPaint(dl);
    DrawTextIn(dl, ResolvedFont(), ResolvedFontSize(), ContentRect(), text, color_.Value(), align, valign, wrap, ellipsis);
}

} // namespace ideX::ui
