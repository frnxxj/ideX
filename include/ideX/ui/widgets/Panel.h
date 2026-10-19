#pragma once

#include "ideX/ui/Widget.h"

namespace ideX::ui {

// ---------------------------------------------------------------------------
// Panel: a container with a themed background. Setting `style` (any BoxStyle)
// replaces the themed look entirely.
// ---------------------------------------------------------------------------
class Panel : public Widget {
public:
    IDEX_WIDGET_TYPE(Panel, Widget)

    enum class Variant : u8 {
        Plain,    // no background (pure layout container)
        Surface,  // flat surface with a hairline border
        Card,     // raised surface with an elevation shadow
        Glass,    // background blur + translucent fill + noise
        Outline,  // border only
    };

    explicit Panel(Variant v = Variant::Surface);

    Variant variant;

    void OnPaint(DrawList& dl) override;
    float ChildClipRadius() const override;
    bool PaintsBackdrop() const override { return style.IsEmpty() ? variant == Variant::Glass : style.backdropBlur > 0.0f; }
};

} // namespace ideX::ui
