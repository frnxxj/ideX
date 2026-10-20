#pragma once

#include "ControlState.h"

namespace ideX::ui {

// ---------------------------------------------------------------------------
// Checkbox: the check mark is drawn with an animated stroke trim, the box fills
// with the accent color and pops slightly when toggled.
// ---------------------------------------------------------------------------
class Checkbox : public Widget {
public:
    IDEX_WIDGET_TYPE(Checkbox, Widget)

    explicit Checkbox(std::string text = {}, bool checked = false);

    std::string text;
    std::function<void(bool)> onChange;

    bool IsChecked() const { return checked_; }
    void SetChecked(bool checked, bool notify = true);
    void Toggle() { SetChecked(!checked_); }

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;
    bool OnMouseDown(const MouseEvent& e) override;
    void OnClick(const MouseEvent& e) override;
    bool OnKeyDown(const KeyEvent& e) override;
    AccessibleRole GetAccessibleRole() const override { return AccessibleRole::CheckBox; }
    std::string GetAccessibleName() const override { return accessibleName.empty() ? text : accessibleName; }
    bool GetAccessibleToggle(AccessibleToggle& s) const override {
        s = checked_ ? AccessibleToggle::On : AccessibleToggle::Off;
        return true;
    }
    bool AccessibleToggleNext() override {
        Toggle();
        return true;
    }

private:
    bool checked_ = false;
    ControlState state_;
    Animated<float> check_{0.0f};  // trim of the check stroke
    Animated<float> fill_{0.0f};   // box fill
    Animated<float> pop_{0.0f};
};

} // namespace ideX::ui
