#pragma once

#include "ControlState.h"

namespace ideX::ui {

// ---------------------------------------------------------------------------
// Toggle (switch): the knob travels on a bouncy spring and stretches while pressed.
// ---------------------------------------------------------------------------
class Toggle : public Widget {
public:
    IDEX_WIDGET_TYPE(Toggle, Widget)

    explicit Toggle(std::string text = {}, bool on = false);

    std::string text;
    std::function<void(bool)> onChange;

    bool IsOn() const { return on_; }
    void SetOn(bool on, bool notify = true);

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;
    bool OnMouseDown(const MouseEvent& e) override;
    void OnClick(const MouseEvent& e) override;
    bool OnKeyDown(const KeyEvent& e) override;
    AccessibleRole GetAccessibleRole() const override { return AccessibleRole::CheckBox; }
    std::string GetAccessibleName() const override { return accessibleName.empty() ? text : accessibleName; }
    bool GetAccessibleToggle(AccessibleToggle& s) const override {
        s = on_ ? AccessibleToggle::On : AccessibleToggle::Off;
        return true;
    }
    bool AccessibleToggleNext() override {
        SetOn(!on_);
        return true;
    }

private:
    bool on_ = false;
    ControlState state_;
    Animated<float> pos_{0.0f};
    Animated<float> stretch_{0.0f};
};

} // namespace ideX::ui
