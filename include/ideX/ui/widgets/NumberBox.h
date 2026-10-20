#pragma once

#include "ControlState.h"

#include <limits>

namespace ideX::ui {

class TextBox;

// ---------------------------------------------------------------------------
// NumberBox: numeric input, drag value and spin box in one control.
//   - drag horizontally on the field to change the value (Shift = x10, Ctrl = /10)
//   - click (without dragging) to type a value; Enter or leaving the field commits,
//     Escape reverts, invalid text reverts
//   - spin buttons on the right (press and hold repeats)
//   - keyboard: Up / Down step (Shift = x10), PageUp / PageDown step x10, wheel while editing
// The value is clamped to [min, max] and snapped to `step` when `snap` is set.
//
//     auto* n = row->Add<NumberBox>(50.0, 0.0, 100.0, 1.0);
//     n->suffix = " %";
//     n->onChange = [](double v) { ... };
// ---------------------------------------------------------------------------
class NumberBox : public Widget {
public:
    IDEX_WIDGET_TYPE(NumberBox, Widget)

    explicit NumberBox(double value = 0.0, double min = -std::numeric_limits<double>::infinity(),
                       double max = std::numeric_limits<double>::infinity(), double step = 1.0);

    double min, max, step;
    int decimals = -1;        // digits after the point; -1 = from `step`
    bool snap = false;        // round to multiples of `step` (from `min` when finite)
    bool showSpinButtons = true;
    float dragPixelsPerStep = 4.0f;
    std::string prefix, suffix;
    std::function<void(double)> onChange;

    double Value() const { return value_; }
    void SetValue(double v, bool notify = true);
    void StepBy(double steps);  // value += steps * step
    std::string FormatValue(double v) const;
    bool IsEditing() const;
    bool IsDragging() const { return dragging_; }
    TextBox* Editor() const { return edit_; }

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnArrange(const Rect& content) override;
    void OnPaint(DrawList& dl) override;
    void OnPaintOverlay(DrawList& dl) override;
    bool OnMouseDown(const MouseEvent& e) override;
    bool OnMouseMove(const MouseEvent& e) override;
    bool OnMouseUp(const MouseEvent& e) override;
    bool OnMouseWheel(const MouseEvent& e) override;
    bool OnKeyDown(const KeyEvent& e) override;
    AccessibleRole GetAccessibleRole() const override { return AccessibleRole::Spinner; }
    bool GetAccessibleRange(AccessibleRange& r) const override {
        r = {value_, min, max, step, step * 10.0};
        return true;
    }
    bool SetAccessibleRangeValue(double v) override {
        SetValue(v);
        return true;
    }

private:
    Rect SpinRect(int dir) const;  // +1 = up, -1 = down
    void BeginEdit();
    void Commit();
    void Revert();
    void SyncText();

    double value_ = 0.0;
    TextBox* edit_ = nullptr;
    std::string synced_;  // editor text last written by the control (anything else was typed)
    std::string syncedPrefix_, syncedSuffix_;  // format used for synced_
    int syncedDecimals_ = -2;
    ControlState state_;
    bool pressCandidate_ = false;  // pressed on the field, not dragging yet
    bool dragging_ = false;
    float dragStartX_ = 0.0f;
    double dragStartValue_ = 0.0;
    int spinPressed_ = 0;          // +1 / -1 while a spin button is held
    float spinRepeat_ = 0.0f;
    Animated<float> nudge_{0.0f};  // value text bumps in the direction of the change
    Animated<float> glow_{0.0f};
    Animated<float> spinUp_{0.0f};
    Animated<float> spinDown_{0.0f};
};

} // namespace ideX::ui
