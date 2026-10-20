#pragma once

#include "ControlState.h"

namespace ideX::ui {

// ---------------------------------------------------------------------------
// Slider: horizontal value picker. Click or drag anywhere on the track; arrow
// keys / Home / End / PageUp / PageDown when focused. The thumb follows the
// value on a spring and grows on hover / drag.
// ---------------------------------------------------------------------------
class Slider : public Widget {
public:
    IDEX_WIDGET_TYPE(Slider, Widget)

    Slider(float min = 0.0f, float max = 1.0f, float value = 0.0f);

    float min, max;
    float step = 0.0f;  // 0 = continuous
    std::function<void(float)> onChange;

    float Value() const { return value_; }
    void SetValue(float v, bool notify = true);
    float Normalized() const;

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;
    bool OnMouseDown(const MouseEvent& e) override;
    bool OnMouseMove(const MouseEvent& e) override;
    bool OnMouseUp(const MouseEvent& e) override;
    bool OnKeyDown(const KeyEvent& e) override;
    AccessibleRole GetAccessibleRole() const override { return AccessibleRole::Slider; }
    bool GetAccessibleRange(AccessibleRange& r) const override {
        r = {value_, min, max, step > 0.0f ? step : (max - min) * 0.01, (max - min) * 0.1};
        return true;
    }
    bool SetAccessibleRangeValue(double v) override {
        SetValue(float(v));
        return true;
    }

private:
    Rect TrackRect() const;
    void SetFromX(float x);

    float value_ = 0.0f;
    bool dragging_ = false;
    ControlState state_;
    Animated<float> visual_{0.0f};  // normalized thumb position
    Animated<float> grow_{0.0f};
    bool init_ = false;
};

} // namespace ideX::ui
