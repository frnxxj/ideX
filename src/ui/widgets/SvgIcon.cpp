#include "ideX/ui/widgets/SvgIcon.h"

namespace ideX::ui {

SvgIcon::SvgIcon(SvgImagePtr img, float s) : image(std::move(img)), size(s) { hitTestVisible = false; }

void SvgIcon::OnUpdate(float) {
    const Theme& t = GetTheme();
    Color target = color ? *color : t.text;
    if (hoverColor && IsHovered()) target = *hoverColor;
    if (!IsEnabled()) target = t.textDisabled;
    if (!colorInit_) {
        color_.Snap(target);
        colorInit_ = true;
    } else {
        color_.Set(target, Transition(t.duration, Easing::OutCubic()));
    }
}

Vec2 SvgIcon::OnMeasure(Vec2) {
    if (!image || !image->IsValid()) return {size, size};
    Vec2 natural = image->Size();
    if (size <= 0.0f) return natural;
    return {size * natural.x / natural.y, size};
}

void SvgIcon::OnPaint(DrawList& dl) {
    Widget::OnPaint(dl);
    if (!image || !image->IsValid()) return;
    Rect box = ContentRect();
    if (box.IsEmpty()) return;
    SvgDrawOptions o;
    o.fit = fit;
    o.opacity = opacity;
    o.currentColor = color_.Value();
    if (tint) o.tint = color_.Value();
    dl.Svg(*image, box, o);
}

} // namespace ideX::ui
