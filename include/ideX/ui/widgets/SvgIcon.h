#pragma once

#include "ideX/render/Svg.h"
#include "ideX/ui/Widget.h"

#include <optional>

namespace ideX::ui {

// ---------------------------------------------------------------------------
// SvgIcon: a vector icon or illustration (SvgImage) drawn into its content box.
//
//     auto* icon = row->Add<SvgIcon>(SvgImage::FromMemory(kGearSvg), 20.0f);
//     icon->color = theme.accent;           // animates to the new color
//
// By default the whole image is tinted with one color (single-color icon sets): `color`, else the
// theme's text color, dimmed when disabled. Color changes animate with the theme's duration.
// With `tint = false` the image keeps its own colors (illustrations); the animated color then only
// replaces `currentColor`. Geometry is tessellated once per scale and cached in the SvgImage, so an
// icon shared by many widgets costs no parsing or flattening per frame.
// ---------------------------------------------------------------------------
class SvgIcon : public Widget {
public:
    IDEX_WIDGET_TYPE(SvgIcon, Widget)

    explicit SvgIcon(SvgImagePtr image = nullptr, float size = 0.0f);

    SvgImagePtr image;
    float size = 0.0f;                // height in DIPs (width follows the aspect ratio); 0 = image size
    std::optional<Color> color;       // nullopt = theme text color
    std::optional<Color> hoverColor;  // while hovered (set hitTestVisible = true to receive hover)
    bool tint = true;                 // false: original colors
    SvgFit fit = SvgFit::Contain;
    float opacity = 1.0f;

    // The color currently drawn (mid-animation while it changes).
    Color CurrentColor() const { return color_.Value(); }

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;

private:
    Animated<Color> color_{Colors::Transparent};
    bool colorInit_ = false;
};

} // namespace ideX::ui
