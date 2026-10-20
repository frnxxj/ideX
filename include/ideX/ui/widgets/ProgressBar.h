#pragma once

#include "ideX/ui/Widget.h"

#include <optional>

namespace ideX::ui {

// ---------------------------------------------------------------------------
// ProgressBar: determinate (value eases on a spring) or indeterminate (a
// sweeping segment). Continuous motion only runs while the bar is visible.
// ---------------------------------------------------------------------------
class ProgressBar : public Widget {
public:
    IDEX_WIDGET_TYPE(ProgressBar, Widget)

    explicit ProgressBar(float value = 0.0f);

    bool indeterminate = false;
    float thickness = 6.0f;
    std::optional<Color> color;  // nullopt = theme accent

    float Value() const { return value_; }
    void SetValue(float v);
    AccessibleRole GetAccessibleRole() const override { return AccessibleRole::ProgressBar; }
    bool GetAccessibleRange(AccessibleRange& r) const override {
        r = {indeterminate ? 0.0 : double(value_), 0.0, 1.0, 0.0, 0.0};
        return true;
    }

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;

private:
    float value_ = 0.0f;
    Animated<float> shown_{0.0f};
    float phase_ = 0.0f;
};

// ---------------------------------------------------------------------------
// Spinner: rotating arc whose length breathes (Material-style). Runs only while visible.
// ---------------------------------------------------------------------------
class Spinner : public Widget {
public:
    IDEX_WIDGET_TYPE(Spinner, Widget)

    explicit Spinner(float size = 24.0f);

    float size;
    float thickness = 3.0f;
    std::optional<Color> color;

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;

private:
    float time_ = 0.0f;
};

} // namespace ideX::ui
