#pragma once

#include "ControlState.h"

namespace ideX::ui {

class RadioGroup;

// ---------------------------------------------------------------------------
// RadioButton: one choice of a RadioGroup (its nearest RadioGroup ancestor).
// The inner dot grows on a bouncy spring; the ring blends to the accent color.
// Arrow keys move the choice inside the group (focus follows), Space selects.
// ---------------------------------------------------------------------------
class RadioButton : public Widget {
public:
    IDEX_WIDGET_TYPE(RadioButton, Widget)

    explicit RadioButton(std::string text = {});

    std::string text;
    bool IsChecked() const;
    void Select();  // checks this one (unchecks the others of the group)
    RadioGroup* Group() const;
    int IndexInGroup() const;

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;
    bool OnMouseDown(const MouseEvent& e) override;
    void OnClick(const MouseEvent& e) override;
    bool OnKeyDown(const KeyEvent& e) override;
    AccessibleRole GetAccessibleRole() const override { return AccessibleRole::RadioButton; }
    std::string GetAccessibleName() const override { return accessibleName.empty() ? text : accessibleName; }
    bool GetAccessibleToggle(AccessibleToggle& s) const override {
        s = IsChecked() ? AccessibleToggle::On : AccessibleToggle::Off;
        return true;
    }
    bool AccessibleInvoke() override {
        Select();
        return true;
    }

private:
    ControlState state_;
    Animated<float> dot_{0.0f};
    Animated<float> ring_{0.0f};
    bool init_ = false;
};

// ---------------------------------------------------------------------------
// RadioGroup: container (Column by default) whose RadioButton descendants form
// one exclusive choice.
//
//     auto* g = root->Add<RadioGroup>();
//     g->AddOption("Small"); g->AddOption("Medium"); g->AddOption("Large");
//     g->SetSelected(1);
//     g->onChange = [](int i) { ... };
// ---------------------------------------------------------------------------
class RadioGroup : public Widget {
public:
    IDEX_WIDGET_TYPE(RadioGroup, Widget)

    RadioGroup();

    std::function<void(int)> onChange;

    RadioButton* AddOption(std::string text) { return Add<RadioButton>(std::move(text)); }
    int Selected() const { return selected_; }
    void SetSelected(int index, bool notify = true);
    // Radio buttons of this group in tree order (nested groups excluded).
    void CollectButtons(std::vector<RadioButton*>& out) const;
    RadioButton* Button(int index) const;
    int IndexOf(const RadioButton* button) const;

private:
    int selected_ = -1;
};

} // namespace ideX::ui
