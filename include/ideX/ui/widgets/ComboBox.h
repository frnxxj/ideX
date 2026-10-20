#pragma once

#include "ControlState.h"

#include <vector>

namespace ideX::ui {

class Popup;
class ScrollView;

// ---------------------------------------------------------------------------
// ComboBox: drop-down list. The list opens in a Popup on the overlay layer with
// a spring (and flips upwards near the bottom of the window). Keyboard: Space /
// Enter / Alt+Down open; Up / Down move; Enter picks; Escape closes.
// ---------------------------------------------------------------------------
class ComboBox : public Widget {
public:
    IDEX_WIDGET_TYPE(ComboBox, Widget)

    explicit ComboBox(std::vector<std::string> items = {}, int selected = 0);
    ~ComboBox() override;

    std::vector<std::string> items;
    std::string placeholder = "Select...";
    std::function<void(int)> onChange;
    float maxPopupHeight = 280.0f;

    int Selected() const { return selected_; }
    void SetSelected(int index, bool notify = true);
    const std::string* SelectedText() const;

    void Open();
    void Close();
    bool IsOpen() const;

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;
    bool OnMouseDown(const MouseEvent& e) override;
    bool OnKeyDown(const KeyEvent& e) override;
    AccessibleRole GetAccessibleRole() const override { return AccessibleRole::ComboBox; }
    bool GetAccessibleValue(std::string& value) const override {
        const std::string* s = SelectedText();
        value = s ? *s : std::string();
        return true;
    }

private:
    friend class ComboItem;
    void Pick(int index);
    void SetHighlight(int index);

    int selected_ = -1;
    int highlight_ = -1;
    Popup* popup_ = nullptr;
    ScrollView* list_ = nullptr;
    ControlState state_;
    Animated<float> chevron_{0.0f};
    Animated<Color> fill_{Colors::Transparent};
    bool init_ = false;
};

} // namespace ideX::ui
