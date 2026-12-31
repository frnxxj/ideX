#pragma once

#include "ControlState.h"

namespace ideX::ui {

// State passed to row painters.
struct RowState {
    bool selected = false;
    bool hovered = false;
    bool focused = false;  // the list has keyboard focus
};

// ---------------------------------------------------------------------------
// VirtualList: a list of fixed-height rows that only draws the visible ones, so
// it handles millions of items. Rows are not widgets: give the item count and
// either a text callback or a painter.
//
//     auto* list = root->Add<VirtualList>();
//     list->itemCount = 100000;
//     list->itemText = [](size_t i) { return "Item " + std::to_string(i); };
//     list->onActivate = [](int i) { ... };   // double click / Enter
//
// Spring scrolling (wheel, draggable scrollbar), a selection highlight that
// glides between rows, keyboard: Up / Down / PageUp / PageDown / Home / End,
// Enter / Space activate. Table and TreeView build on it.
// ---------------------------------------------------------------------------
class VirtualList : public Widget {
public:
    IDEX_WIDGET_TYPE(VirtualList, Widget)

    VirtualList();

    size_t itemCount = 0;
    float itemHeight = 28.0f;
    float minVisibleRows = 6.0f;  // Auto height (rows shown)
    std::function<std::string(size_t)> itemText;
    std::function<void(DrawList& dl, size_t index, const Rect& row, const RowState& state)> onPaintItem;
    std::function<void(int)> onSelect;    // selection changed (-1 = none)
    std::function<void(int)> onActivate;  // Enter / Space / double click

    int Selected() const { return selected_; }
    void SetSelected(int index, bool notify = true);
    void ScrollToRow(size_t row, bool animate = true);
    double ScrollOffset() const { return scroll_.Value(); }
    double MaxScroll() const;
    // Index range painted by the last frame: [first, first + count).
    size_t FirstVisibleRow() const { return firstVisible_; }
    size_t VisibleRowCount() const { return visibleCount_; }
    // Row under a widget-local point, -1 when none.
    int RowAt(Vec2 local) const;
    Rect RowRect(size_t row) const;  // layout space, current scroll applied
    Rect RowsArea() const;           // the scrolled viewport below the header

    // --- Extension points (Table, TreeView) ------------------------------------------
    virtual size_t RowCount() const { return itemCount; }
    virtual float RowHeight() const { return itemHeight; }
    virtual float HeaderHeight() const { return 0.0f; }
    virtual void PaintRow(DrawList& dl, size_t row, const Rect& r, const RowState& state);
    virtual void PaintHeader(DrawList& /*dl*/, const Rect& /*r*/) {}
    virtual std::string RowText(size_t row) const { return itemText ? itemText(row) : std::string(); }
    virtual void OnRowActivated(size_t row);
    // Mouse on a row / the header before the default handling; return true to consume.
    virtual bool OnRowMouseDown(size_t /*row*/, Vec2 /*local*/, const MouseEvent& /*e*/) { return false; }
    virtual bool OnHeaderMouseDown(Vec2 /*local*/, const MouseEvent& /*e*/) { return false; }
    virtual bool OnHeaderMouseMove(Vec2 /*local*/, const MouseEvent& /*e*/) { return false; }
    virtual void OnHeaderMouseUp() {}

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;
    bool OnMouseDown(const MouseEvent& e) override;
    bool OnMouseMove(const MouseEvent& e) override;
    bool OnMouseUp(const MouseEvent& e) override;
    bool OnMouseWheel(const MouseEvent& e) override;
    void OnMouseLeave() override;
    bool OnKeyDown(const KeyEvent& e) override;
    AccessibleRole GetAccessibleRole() const override { return AccessibleRole::List; }
    bool GetAccessibleValue(std::string& value) const override {  // the selected row
        value = selected_ >= 0 ? RowText(size_t(selected_)) : std::string();
        return true;
    }

protected:
    void ClampScroll();
    Rect ThumbRect() const;
    ControlState state_;
    int selected_ = -1;
    int hoverRow_ = -1;

private:
    // Keep absolute positions precise even when the list is millions of rows tall.
    // Only the remaining distance to the destination goes through the float spring.
    struct Position {
        double target = 0;
        Animated<float> offset{0.0f};
        double Value() const { return target + offset.Value(); }
        double Target() const { return target; }
        bool IsAnimating() const { return offset.IsAnimating(); }
        void Snap(double y) {
            target = y;
            offset.Snap(0.0f);
        }
        void Set(double y, const Transition& transition) {
            if (target == y) return;
            const float velocity = offset.Velocity();
            offset.Snap(float(Value() - y));
            target = y;
            offset.Set(0.0f, transition);
            if (velocity != 0.0f && offset.IsAnimating()) offset.AddVelocity(velocity);
        }
    };
    Position scroll_;
    Position highlightY_;
    Animated<float> highlightA_{0.0f};
    Animated<float> barAlpha_{0.0f};
    bool draggingThumb_ = false;
    bool headerDrag_ = false;
    float dragStartMouse_ = 0.0f;
    double dragStartScroll_ = 0.0f;
    size_t firstVisible_ = 0;
    size_t visibleCount_ = 0;
    long pendingScrollRow_ = -1;  // ScrollToRow before the first layout
};

} // namespace ideX::ui
