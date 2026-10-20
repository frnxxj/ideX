#pragma once

#include "ideX/ui/Widget.h"

namespace ideX::ui {

// ---------------------------------------------------------------------------
// Window: floating panel with a title bar, inside any container (it is out of
// the parent's flow, positioned by layout.position). Drag by the title bar,
// resize by the bottom-right corner, click anywhere to bring it to the front.
// Opens and closes with a spring; the front-most window gets a deeper shadow.
//
//     auto* w = root->Add<Window>("Inspector", Vec2{60, 60}, Vec2{320, 260});
//     w->Add<Label>("Hello");   // goes into the body
// ---------------------------------------------------------------------------
class Window : public Widget {
public:
    IDEX_WIDGET_TYPE(Window, Widget)

    explicit Window(std::string title = {}, Vec2 position = {40.0f, 40.0f}, Vec2 size = {320.0f, 240.0f});

    std::string title;
    bool closable = true;
    bool draggable = true;
    bool resizable = true;
    bool glass = false;  // frosted-glass background
    Vec2 minSize{160.0f, 100.0f};
    // Called after the close animation; default behaviour just hides the window.
    std::function<void()> onClose;

    Widget* Body() { return body_; }
    Widget* ChildHost() override { return body_; }

    void Show();
    void Close();
    bool IsOpen() const { return open_; }
    bool IsFrontmost() const;

    void OnUpdate(float dt) override;
    void OnPaint(DrawList& dl) override;
    bool OnMouseDown(const MouseEvent& e) override;
    bool OnMouseMove(const MouseEvent& e) override;
    bool OnMouseUp(const MouseEvent& e) override;
    float ChildClipRadius() const override;
    AccessibleRole GetAccessibleRole() const override { return AccessibleRole::Window; }
    std::string GetAccessibleName() const override { return accessibleName.empty() ? title : accessibleName; }
    bool PaintsBackdrop() const override { return style.IsEmpty() ? glass : style.backdropBlur > 0.0f; }

    static constexpr float kTitleHeight = 38.0f;

private:
    Rect TitleRect() const;
    Rect CloseRect() const;
    Rect GripRect() const;

    Widget* body_ = nullptr;
    enum class Drag : u8 { None, Move, Resize, Close } drag_ = Drag::None;
    Vec2 dragStartMouse_;
    Vec2 dragStartPos_;
    Vec2 dragStartSize_;
    bool open_ = true;
    Animated<float> appear_{0.0f};
    Animated<float> active_{0.0f};
    Animated<float> closeHover_{0.0f};
    Animated<float> lift_{0.0f};
};

} // namespace ideX::ui
