#pragma once

#include "ideX/ui/Widget.h"

namespace ideX::ui {

// ---------------------------------------------------------------------------
// Tooltip: small text bubble. The Context shows one automatically for widgets
// with a non-empty `tooltip` string (after Theme::tooltipDelay, fading in/out);
// it can also be used directly inside the overlay layer.
// ---------------------------------------------------------------------------
class Tooltip : public Widget {
public:
    IDEX_WIDGET_TYPE(Tooltip, Widget)

    Tooltip();

    void Show(std::string_view text, Vec2 screenPos);
    void Hide();
    bool IsShown() const { return shown_; }
    const std::string& Text() const { return text_; }

    float maxWidth = 320.0f;

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;

private:
    std::string text_;
    Animated<float> appear_{0.0f};
    bool shown_ = false;
};

} // namespace ideX::ui
