#include "ideX/ui/widgets/Tooltip.h"

#include "../Internal.h"

namespace ideX::ui {

Tooltip::Tooltip() {
    layout.floating = true;
    layout.padding = EdgeInsets(9.0f, 5.0f);
    hitTestVisible = false;
    visible = false;
}

void Tooltip::Show(std::string_view text, Vec2 screenPos) {
    text_ = text;
    layout.position = screenPos;
    visible = true;
    if (!shown_) {
        shown_ = true;
        appear_.Set(1.0f, Transition(0.14f, Easing::OutCubic()));
    }
    Invalidate();
}

void Tooltip::Hide() {
    if (!shown_) return;
    shown_ = false;
    appear_.Set(0.0f, Transition(0.10f, Easing::OutCubic()));
    Invalidate();
}

void Tooltip::OnUpdate(float) {
    if (!shown_ && !appear_.IsAnimating()) visible = false;
    float a = appear_.Value();
    opacity = Saturate(a);
    renderOffset = {0.0f, (1.0f - a) * 4.0f};
}

Vec2 Tooltip::OnMeasure(Vec2) {
    const Theme& t = GetTheme();
    return MeasureText(t.Font(), t.fontSizeSmall, text_, maxWidth - layout.padding.HorizontalSum());
}

void Tooltip::OnPaint(DrawList& dl) {
    const Theme& t = GetTheme();
    BoxStyle box;
    box.Radius(t.radius).Fill(t.tooltipBackground).Stroke(Color::White(t.dark ? 0.08f : 0.0f), 1.0f);
    AddElevation(box, 2.0f);
    DrawBox(dl, Bounds(), box);
    DrawTextIn(dl, t.Font(), t.fontSizeSmall, ContentRect(), text_, t.tooltipText, TextAlign::Left, TextVAlign::Top,
               true);
}

} // namespace ideX::ui
