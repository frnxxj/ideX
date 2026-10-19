#pragma once

#include "ideX/ui/Widget.h"

namespace ideX::ui {

// ---------------------------------------------------------------------------
// ScrollView: clips and scrolls its content (children added through Add<T>()
// go into Content()). Wheel input moves a target offset that the view follows
// on a spring; scrollbars appear while hovering / scrolling and fade out after,
// grow when hovered and can be dragged. Keyboard focus moving inside scrolls the
// focused widget into view.
// ---------------------------------------------------------------------------
class ScrollView : public Widget {
public:
    IDEX_WIDGET_TYPE(ScrollView, Widget)

    ScrollView();

    Widget* Content() { return content_; }
    Widget* ChildHost() override { return content_; }

    bool scrollX = false;
    bool scrollY = true;
    float wheelStep = 56.0f;  // DIPs per wheel line

    Vec2 ScrollOffset() const { return offset_.Value(); }
    Vec2 ScrollTarget() const { return offset_.Target(); }
    Vec2 MaxScroll() const { return maxScroll_; }
    void ScrollTo(Vec2 offset, bool animate = true);
    // Scrolls the minimum amount so that `r` (layout space) becomes visible.
    void ScrollIntoView(const Rect& r, bool animate = true);

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnArrange(const Rect& content) override;
    void OnPaintOverlay(DrawList& dl) override;
    bool OnMouseWheel(const MouseEvent& e) override;
    bool OnMouseDown(const MouseEvent& e) override;
    bool OnMouseMove(const MouseEvent& e) override;
    bool OnMouseUp(const MouseEvent& e) override;
    void OnDescendantFocused(Widget* w) override;
    Rect ChildClipRect() const override { return ContentRect(); }

private:
    Rect ThumbRect(int axis) const;  // 0 = x, 1 = y; empty when that axis does not scroll
    Rect BarRect(int axis) const;
    void Poke();                     // show the scrollbars, then fade them out

    Widget* content_ = nullptr;
    Vec2 maxScroll_;
    Vec2 contentSize_;
    Rect viewport_;
    Animated<Vec2> offset_{Vec2{}};
    Animated<float> barAlpha_{0.0f};
    Animated<float> barHover_{0.0f};
    int dragAxis_ = -1;
    float dragStartMouse_ = 0.0f;
    float dragStartOffset_ = 0.0f;
};

} // namespace ideX::ui
