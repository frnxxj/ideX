#pragma once

#include "Accessibility.h"
#include "DragDrop.h"
#include "Layout.h"
#include "Style.h"
#include "Theme.h"

#include "ideX/anim/Animated.h"
#include "ideX/anim/Timeline.h"
#include "ideX/anim/Tween.h"
#include "ideX/core/Input.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace ideX {
class DrawList;
}

namespace ideX::ui {

class Context;
class Menu;
class Widget;

// ---------------------------------------------------------------------------
// AnimationList: animations owned by a widget. They are stopped and destroyed
// together with the widget, so a tween can never write into a dead widget.
// ---------------------------------------------------------------------------
class AnimationList : NonCopyable {
public:
    // Takes ownership. Kept animations stay in the list after finishing (replayable);
    // the others are dropped automatically once they stop running.
    template <class A>
        requires std::derived_from<std::remove_cvref_t<A>, AnimNode>
    std::remove_cvref_t<A>& Add(A&& anim, bool keep = false) {
        using T = std::remove_cvref_t<A>;
        auto owned = std::make_unique<T>(std::forward<A>(anim));
        T& ref = *owned;
        items_.push_back({std::move(owned), keep});
        return ref;
    }
    void StopAll();
    void Clear() { items_.clear(); }
    size_t Size() const { return items_.size(); }
    bool AnyActive() const;
    // Drops finished one-shot animations (called by the Context once per frame).
    void Collect();

private:
    struct Item {
        std::unique_ptr<AnimNode> anim;
        bool keep = false;
    };
    std::vector<Item> items_;
};

// ---------------------------------------------------------------------------
// Widget type tags: RTTI-free type queries (work with /GR- and -fno-rtti).
//
// A widget class that should be recognisable at run time declares its type with
// IDEX_WIDGET_TYPE(Class, Base) in its public section; WidgetCast<T>() and
// Widget::FindById<T>() then work without dynamic_cast:
//
//     class Gauge : public ui::Widget {
//     public:
//         IDEX_WIDGET_TYPE(Gauge, ui::Widget)
//         ...
//     };
//     if (auto* g = ui::WidgetCast<Gauge>(widget)) ...
//
// The tag is the address of a function-local static: unique per class within the
// program (the library is linked statically). Classes without the macro still
// match the queries of their nearest declared base.
// ---------------------------------------------------------------------------
using WidgetType = const void*;

#define IDEX_WIDGET_TYPE(Class, Base)                                   \
    using IdexWidgetSelf = Class;                                       \
    static ::ideX::ui::WidgetType StaticWidgetType() {                  \
        static const char idexTypeTag = 0;                              \
        return &idexTypeTag;                                            \
    }                                                                   \
    bool IsWidgetType(::ideX::ui::WidgetType t) const override {        \
        return t == StaticWidgetType() || Base::IsWidgetType(t);        \
    }                                                                   \
    const char* TypeName() const override { return #Class; }

// ---------------------------------------------------------------------------
// Widget: a node of the retained UI tree.
//
//     auto* row = root->Add<Widget>();
//     row->layout.Row().Gap(8);
//     auto* ok = row->Add<Button>("OK");
//     ok->onClick = [] { ... };
//
// Custom widgets either subclass and override the On* hooks (drawing through
// the DrawList in OnPaint), or set the onPaint / onUpdate callbacks on a plain Widget.
// All coordinates are DIPs in the window ("layout") space; visual transforms
// (renderScale / renderOffset) are applied when painting and hit-testing.
// ---------------------------------------------------------------------------
class Widget {
public:
    Widget();
    virtual ~Widget();
    Widget(const Widget&) = delete;
    Widget& operator=(const Widget&) = delete;

    // --- Tree ------------------------------------------------------------------------
    // Creates a child. Containers may redirect children into an inner host (ChildHost()).
    template <class T, class... Args>
        requires std::derived_from<T, Widget>
    T* Add(Args&&... args) {
        auto w = std::make_unique<T>(std::forward<Args>(args)...);
        T* raw = w.get();
        ChildHost()->AddChildDirect(std::move(w), -1);
        return raw;
    }
    // Adopts an existing widget (index -1 = last).
    Widget* AddChild(std::unique_ptr<Widget> child, int index = -1);
    // Removes this widget from its parent. Deferred until the current event / frame step
    // finishes, so it is safe to call from the widget's own callbacks.
    void Remove();
    // Removes all children (deferred like Remove()).
    void ClearChildren();
    bool IsRemoved() const { return removed_; }

    Widget* Parent() const { return parent_; }
    const std::vector<std::unique_ptr<Widget>>& Children() const { return children_; }
    size_t ChildCount() const { return children_.size(); }
    Widget* Child(size_t i) const { return i < children_.size() ? children_[i].get() : nullptr; }
    int IndexInParent() const;
    bool IsAncestorOf(const Widget* w) const;
    Context* GetContext() const { return context_; }
    // First descendant (or this) with the given id.
    Widget* FindById(std::string_view id);
    // Same, and only when it is a T (T must declare IDEX_WIDGET_TYPE, see WidgetCast).
    template <class T>
    T* FindById(std::string_view id);

    // --- Type queries (see IDEX_WIDGET_TYPE) ----------------------------------------------
    using IdexWidgetSelf = Widget;
    static WidgetType StaticWidgetType() {
        static const char idexTypeTag = 0;
        return &idexTypeTag;
    }
    // True when this widget is of the class tagged `t` or derives from it.
    virtual bool IsWidgetType(WidgetType t) const { return t == StaticWidgetType(); }
    // Class name of the most derived class that declares IDEX_WIDGET_TYPE.
    virtual const char* TypeName() const { return "Widget"; }
    // Z-order among siblings (later siblings paint on top).
    void BringToFront();
    void SendToBack();

    // --- Public properties -------------------------------------------------------------
    std::string id;
    Layout layout;
    BoxStyle style;         // background look of plain widgets / panels (empty = nothing)
    bool visible = true;
    bool enabled = true;
    bool focusable = false;
    bool clipChildren = false;
    bool hitTestVisible = true;   // false: clicks pass through this widget (children still hit)
    bool hitTestChildren = true;  // false: the whole subtree is invisible to the mouse
    Cursor cursor = Cursor::Arrow;
    std::string tooltip;
    // Opened on right click (and Shift+F10 while focused) over this widget or its descendants.
    std::shared_ptr<Menu> contextMenu;
    // Name read by screen readers (empty = the role-specific text, e.g. a button label, or the tooltip).
    std::string accessibleName;

    // Visual-only properties (do not affect layout).
    float opacity = 1.0f;
    // With opacity < 1 a widget that has children is composited as one group (an offscreen
    // layer), so overlapping children do not show through each other. false = multiply the
    // opacity into every primitive instead (cheaper, but overlaps become visible). Leaf widgets
    // and subtrees that use backdrop blur (glass) always use the per-primitive path.
    bool groupOpacity = true;
    float renderScale = 1.0f;
    Vec2 renderOffset;
    Vec2 transformOrigin{0.5f, 0.5f};  // pivot of renderScale, relative to the bounds

    // Callbacks.
    std::function<void()> onClick;
    std::function<void(float dt)> onUpdate;
    // Custom drawing on top of OnPaint, below the children.
    std::function<void(DrawList& dl, const Rect& bounds)> onPaint;

    // Drag and drop (see ui/DragDrop.h).
    // Source: fill `data` and return true to start dragging this widget.
    std::function<bool(DragData& data)> onDragStart;
    // Source: the drag finished; `effect` is what the target did (None: cancelled or not accepted).
    std::function<void(const DragData& data, DropEffect effect)> onDragEnd;
    // Target: the effect a drop here would have (None = not accepted here). Called as the drag moves.
    std::function<DropEffect(const DragEvent& e)> onDragOver;
    std::function<void(const DragEvent& e)> onDrop;
    // An accent outline over this widget while it is the drop target (false: draw your own feedback
    // with IsDragOver()).
    bool dropHighlight = true;

    // Owned animations (cancelled on destruction).
    AnimationList animations;
    // Plays a one-shot tween of a member value, e.g. Animate(&opacity, 0.0f, 0.2f).
    template <Animatable T>
    Tween<T>& Animate(T* target, const T& to, float duration, const Easing& easing = Easing::OutCubic(),
                      float delay = 0.0f) {
        Tween<T>& t = animations.Add(Tween<T>(*target, to, duration, easing));
        t.Delay(delay).Bind(target);
        t.Play();
        Invalidate();
        return t;
    }

    // --- State ---------------------------------------------------------------------------
    bool IsHovered() const { return hovered_; }        // the mouse is over this widget or a descendant
    bool IsPressed() const { return pressed_; }        // mouse went down here and is still held
    bool IsFocused() const { return focused_; }
    bool IsDragOver() const { return dragOver_; }       // the drop target of the current drag
    bool IsDragged() const { return dragged_; }         // the source of the current drag
    bool IsFocusVisible() const;                       // focused through the keyboard (show a ring)
    bool IsEnabled() const;                            // this and all ancestors enabled
    bool IsVisibleInTree() const;
    void Focus();
    // Requests a redraw (state changed outside of input / animations).
    void Invalidate();
    // Requests the next frame too (see Context::RequestFrame).
    void RequestFrame();
    const Theme& GetTheme() const;

    // --- Geometry ---------------------------------------------------------------------------
    const Rect& Bounds() const { return bounds_; }   // border box, layout space
    Rect ContentRect() const { return bounds_.Inset(layout.padding); }
    Vec2 DesiredSize() const { return desired_; }
    // Visual transform of this widget alone (renderOffset / renderScale).
    Transform2D RenderTransform() const;
    bool HasRenderTransform() const { return renderScale != 1.0f || renderOffset.x != 0.0f || renderOffset.y != 0.0f; }
    // Maps this widget's layout space to the screen (all ancestors' render transforms).
    Transform2D LocalToScreen() const;
    Vec2 ScreenToLocal(Vec2 screen) const { return LocalToScreen().Inverse().Apply(screen); }
    Rect ScreenBounds() const { return LocalToScreen().ApplyBounds(bounds_); }

    // --- Layout passes (called by the Context / parent containers) ---------------------
    // Computes DesiredSize() for the given available border-box size (may be infinite).
    Vec2 Measure(Vec2 available);
    // Places the widget at `rect` (border box) and arranges its children.
    void Arrange(const Rect& rect);

    // Container that receives children created through Add<T>() (this by default).
    virtual Widget* ChildHost() { return this; }

    // --- Hooks ------------------------------------------------------------------------------
    // Event handlers return true when they handled the event (stops bubbling to parents).
    virtual void OnUpdate(float /*dt*/) {}
    // Background and own content (default: DrawBox(style)).
    virtual void OnPaint(DrawList& dl);
    // Drawn after the children (focus rings, scrollbars, ...).
    virtual void OnPaintOverlay(DrawList& /*dl*/) {}
    // Content size (inside padding) for the available content size. Default: children flow.
    virtual Vec2 OnMeasure(Vec2 available);
    // Places children inside the content box. Default: by layout.mode.
    virtual void OnArrange(const Rect& content);
    // Point-in-shape test in layout space (default: bounds).
    virtual bool HitTestSelf(Vec2 p) const { return bounds_.Contains(p); }
    // Clip applied to the children when clipChildren is set (default: bounds, style corner radius).
    virtual Rect ChildClipRect() const { return bounds_; }
    virtual float ChildClipRadius() const { return style.radius.IsUniform() ? style.radius.topLeft : 0.0f; }
    // True when OnPaint samples what is behind the widget (backdrop blur / glass). Such
    // subtrees are not put into group-opacity layers (a layer has no backdrop to sample).
    virtual bool PaintsBackdrop() const { return style.backdropBlur > 0.0f; }

    virtual bool OnMouseDown(const MouseEvent& e);
    virtual bool OnMouseUp(const MouseEvent& /*e*/) { return false; }
    virtual bool OnMouseMove(const MouseEvent& /*e*/) { return false; }
    virtual bool OnMouseWheel(const MouseEvent& /*e*/) { return false; }
    virtual void OnMouseEnter() {}
    virtual void OnMouseLeave() {}
    virtual void OnClick(const MouseEvent& e);
    virtual bool OnKeyDown(const KeyEvent& e);
    virtual bool OnKeyUp(const KeyEvent& /*e*/) { return false; }
    virtual bool OnTextInput(u32 /*codepoint*/) { return false; }
    // IME composition (see CompositionEvent); text widgets show the string at their caret.
    virtual bool OnComposition(const CompositionEvent& /*e*/) { return false; }
    // Text-input widgets: caret rectangle in screen DIPs (the platform puts the IME window there).
    virtual bool TextInputCaret(Rect& /*screenRect*/) const { return false; }
    virtual void OnFocusChanged(bool /*focused*/) {}
    // A descendant received keyboard focus (scroll views bring it into view).
    virtual void OnDescendantFocused(Widget* /*w*/) {}

    // --- Drag and drop (defaults call onDragStart / onDragEnd / onDragOver / onDrop) ------------------
    virtual bool OnDragStart(DragData& data);
    virtual void OnDragEnd(const DragData& data, DropEffect effect);
    virtual DropEffect OnDragOver(const DragEvent& e);
    virtual void OnDragLeave() {}  // stopped being the drop target without a drop
    // Returns true when the drop was taken (the source's OnDragEnd then gets the effect).
    virtual bool OnDrop(const DragEvent& e);

    // --- Accessibility (screen readers, UI Automation; see ui/Accessibility.h) ------------
    // Default role: Button for focusable widgets with onClick, Group when accessibleName is set.
    virtual AccessibleRole GetAccessibleRole() const;
    // Default: accessibleName, else the tooltip.
    virtual std::string GetAccessibleName() const;
    virtual bool GetAccessibleToggle(AccessibleToggle& /*state*/) const { return false; }
    virtual bool AccessibleToggleNext() { return false; }  // Toggle pattern
    virtual bool GetAccessibleValue(std::string& /*value*/) const { return false; }
    virtual bool SetAccessibleValue(std::string_view /*value*/) { return false; }
    virtual bool IsAccessibleValueReadOnly() const { return true; }
    virtual bool IsAccessiblePassword() const { return false; }
    virtual bool GetAccessibleRange(AccessibleRange& /*range*/) const { return false; }
    virtual bool SetAccessibleRangeValue(double /*value*/) { return false; }
    // Invoke pattern; default: OnClick when onClick is set or the role is Button.
    virtual bool AccessibleInvoke();
    virtual void OnAttached() {}   // now part of a Context's tree
    virtual void OnDetached() {}

protected:
    // Adds without ChildHost() redirection (for a container's own internal parts).
    Widget* AddChildDirect(std::unique_ptr<Widget> child, int index);
    template <class T, class... Args>
    T* AddInternal(Args&&... args) {
        auto w = std::make_unique<T>(std::forward<Args>(args)...);
        T* raw = w.get();
        AddChildDirect(std::move(w), -1);
        return raw;
    }

    // Flow helpers for custom containers.
    Vec2 MeasureChildren(Vec2 availableContent);
    void ArrangeChildren(const Rect& content);

private:
    friend class Context;

    void SetContextRecursive(Context* ctx);
    void DestroyRemovedChildren();  // erases children flagged `removed_`
    Vec2 MeasureFlow(Vec2 available, bool row);
    void ArrangeFlow(const Rect& content, bool row);
    Rect PlaceChild(Widget* child, const Rect& area, Vec2 size, Align defaultAlign);

    Context* context_ = nullptr;
    Widget* parent_ = nullptr;
    std::vector<std::unique_ptr<Widget>> children_;
    Rect bounds_;
    Vec2 desired_;
    Vec2 measureAvail_;
    u64 measurePass_ = 0;
    bool removed_ = false;
    bool hovered_ = false;
    bool pressed_ = false;
    bool focused_ = false;
    bool dragOver_ = false;
    bool dragged_ = false;
};

// Checked downcast without RTTI: `w` as a T when it is one (or derives from T), else nullptr.
template <class T>
    requires std::derived_from<T, Widget>
T* WidgetCast(Widget* w) {
    static_assert(std::is_same_v<typename T::IdexWidgetSelf, T>,
                  "WidgetCast<T>: T must declare IDEX_WIDGET_TYPE(T, Base) in its class body");
    return w && w->IsWidgetType(T::StaticWidgetType()) ? static_cast<T*>(w) : nullptr;
}
template <class T>
    requires std::derived_from<T, Widget>
const T* WidgetCast(const Widget* w) {
    return WidgetCast<T>(const_cast<Widget*>(w));
}

template <class T>
T* Widget::FindById(std::string_view wantedId) {
    return WidgetCast<T>(FindById(wantedId));
}

} // namespace ideX::ui
