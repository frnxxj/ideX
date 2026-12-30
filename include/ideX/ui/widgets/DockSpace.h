#pragma once

#include "ideX/ui/Widget.h"

namespace ideX::ui {

// A single-window workspace. Panels stay children of the workspace while their
// tabs move between groups, so moving a panel preserves its widget state.
class DockSpace : public Widget {
public:
    IDEX_WIDGET_TYPE(DockSpace, Widget)
    enum class Side { Center, Left, Right, Top, Bottom };

    DockSpace();
    ~DockSpace() override;

    // Returns a column container. Add controls to it and call its Remove() to close it.
    Widget* AddPanel(std::string title);
    // Center groups the two tabs. An edge splits the target group, with the
    // requested fraction of its space assigned to the moving panel.
    bool Dock(Widget* panel, Widget* target, Side side, float fraction = 0.5f);
    bool Activate(Widget* panel);
    Rect TabRect(const Widget* panel) const;

    Vec2 OnMeasure(Vec2 available) override;
    void OnArrange(const Rect& content) override;
    void OnPaint(DrawList& dl) override;
    void OnPaintOverlay(DrawList& dl) override;
    bool OnMouseDown(const MouseEvent& e) override;
    bool OnMouseMove(const MouseEvent& e) override;
    bool OnMouseUp(const MouseEvent& e) override;
    bool OnKeyDown(const KeyEvent& e) override;
    void OnUpdate(float dt) override;

private:
    class Pane;
    struct Node;
    std::unique_ptr<Node> root_;
    Widget* pressedTab_ = nullptr;
    Node* divider_ = nullptr;
    Vec2 start_{}, pointer_{};
    bool dragging_ = false;
    float startRatio_ = 0;
    void Forget(Widget* panel);
    void Cancel();
    Widget* DropTarget(Vec2 p, Side& side, Rect& preview) const;
};

} // namespace ideX::ui
