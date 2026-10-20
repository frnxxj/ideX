#pragma once

#include "ControlState.h"

namespace ideX::ui {

enum class ButtonVariant : u8 {
    Primary,    // accent fill
    Secondary,  // neutral fill with a border
    Ghost,      // no fill until hovered
    Danger,     // destructive action
};

// ---------------------------------------------------------------------------
// Button: text and/or icon, squashes on press, glows on hover, focus ring for
// keyboard users. Activated by click, Enter or Space.
//
//     auto* b = row->Add<Button>("Save", ButtonVariant::Primary);
//     b->onClick = [] { ... };
// ---------------------------------------------------------------------------
class Button : public Widget {
public:
    IDEX_WIDGET_TYPE(Button, Widget)

    explicit Button(std::string text = {}, ButtonVariant variant = ButtonVariant::Secondary);

    std::string text;
    std::string icon;  // UTF-8 glyph (e.g. from an icon font in the fallback chain), drawn before the text
    ButtonVariant variant;
    float fontSize = 0.0f;  // 0 = theme

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;
    bool OnMouseDown(const MouseEvent& e) override;
    bool OnKeyDown(const KeyEvent& e) override;
    AccessibleRole GetAccessibleRole() const override { return AccessibleRole::Button; }
    std::string GetAccessibleName() const override {
        return !accessibleName.empty() ? accessibleName : !text.empty() ? text : tooltip;
    }

protected:
    ControlState state_;
    Animated<Color> fill_{Colors::Transparent};
    Animated<Color> textColor_{Colors::Transparent};
    Animated<float> keyFlash_{0.0f};
    bool init_ = false;
};

} // namespace ideX::ui
