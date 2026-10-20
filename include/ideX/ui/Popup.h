#pragma once

#include "Widget.h"

#include <functional>

namespace ideX::ui {

enum class Placement : u8 { Below, Above, Right, Left, AtPoint };

// ---------------------------------------------------------------------------
// Popup: a floating surface in the Context's overlay layer (dropdowns, menus,
// pickers). Opens with a spring (fade + scale + slide), closes on outside clicks
// and Escape, flips to the other side when it does not fit the viewport.
//
//     auto* menu = ctx.Overlay()->Add<Popup>();
//     menu->Add<Button>("Rename");
//     menu->Open(button->ScreenBounds());
// ---------------------------------------------------------------------------
class Popup : public Widget {
public:
    IDEX_WIDGET_TYPE(Popup, Widget)

    Popup();
    ~Popup() override;

    // Opens next to `anchor` (screen rect).
    void Open(const Rect& anchor, Placement placement = Placement::Below, float gap = 6.0f);
    void OpenAt(Vec2 screenPos) { Open({screenPos, {0.0f, 0.0f}}, Placement::AtPoint, 0.0f); }
    void Close();
    bool IsOpen() const { return open_; }
    // 0..1 open animation progress (may overshoot slightly).
    float Appear() const { return appear_; }

    // Clicks on the owner do not close the popup (the owner toggles it itself).
    Widget* owner = nullptr;
    bool closeOnOutsideClick = true;
    bool closeOnEscape = true;
    bool matchAnchorWidth = false;  // at least as wide as the anchor
    std::function<void()> onClose;

    // Position for a popup of `size` inside the viewport (used by the overlay layer).
    virtual Vec2 ComputePosition(Vec2 size, Vec2 viewport);

    void OnUpdate(float dt) override;
    void OnPaint(DrawList& dl) override;
    bool OnMouseDown(const MouseEvent& e) override;
    bool OnKeyDown(const KeyEvent& e) override;

private:
    Animated<float> appear_{0.0f};
    Rect anchor_;
    Placement placement_ = Placement::Below;
    float gap_ = 6.0f;
    bool open_ = false;
    bool flipped_ = false;
};

} // namespace ideX::ui
