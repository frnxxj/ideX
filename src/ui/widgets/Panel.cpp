#include "ideX/ui/widgets/Panel.h"

namespace ideX::ui {

Panel::Panel(Variant v) : variant(v) {
    if (v != Variant::Plain) layout.padding = EdgeInsets(14.0f);
    layout.gap = 8.0f;
}

void Panel::OnPaint(DrawList& dl) {
    if (!style.IsEmpty()) {
        DrawBox(dl, Bounds(), style);
        return;
    }
    const Theme& t = GetTheme();
    BoxStyle box;
    switch (variant) {
    case Variant::Plain: return;
    case Variant::Surface:
        box.Radius(t.radiusLarge).Fill(t.surface).Stroke(t.border, t.borderWidth);
        break;
    case Variant::Card:
        box.Radius(t.radiusLarge).Fill(t.surfaceRaised).Stroke(t.border, t.borderWidth);
        AddElevation(box, 2.0f, t.shadow.WithAlpha(1.0f));
        break;
    case Variant::Glass: box = BoxStyle::Glass(t.radiusLarge + 4.0f, t.dark); break;
    case Variant::Outline: box.Radius(t.radiusLarge).Stroke(t.borderStrong, t.borderWidth); break;
    }
    DrawBox(dl, Bounds(), box);
}

float Panel::ChildClipRadius() const {
    if (!style.IsEmpty()) return Widget::ChildClipRadius();
    const Theme& t = GetTheme();
    return variant == Variant::Glass ? t.radiusLarge + 4.0f : t.radiusLarge;
}

} // namespace ideX::ui
