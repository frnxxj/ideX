#pragma once

#include "Theme.h"
#include "Widget.h"

#include "ideX/anim/Animator.h"
#include "ideX/core/Input.h"
#include "ideX/render/DrawList.h"

#include <memory>
#include <vector>

namespace ideX::ui {

class Popup;
class Tooltip;

// Observes a Context (accessibility bridges, inspectors). Callbacks run on the UI thread.
class ContextObserver {
public:
    virtual ~ContextObserver() = default;
    virtual void OnWidgetDestroyed(Widget* /*w*/) {}
    virtual void OnFocusChanged(Widget* /*focused*/) {}  // nullptr = nothing focused
    virtual void OnContextDestroyed() {}                  // stop using the context
};

// ---------------------------------------------------------------------------
// Context: owns a UI tree and connects it to a platform and a renderer.
//
// The platform layer forwards input (positions in DIPs); the application calls
// Update(dt) and Render() each frame it redraws, and may sleep while
// NeedsRedraw() is false. Typical frame:
//
//     if (ctx.NeedsRedraw()) {
//         ctx.Update(dt);                      // input effects, OnUpdate, animations, layout
//         ... draw into ctx.BackgroundDrawList() / ForegroundDrawList() ...
//         renderer.Render({&ctx.BackgroundDrawList(), &ctx.Render(), &ctx.ForegroundDrawList()});
//     }
//
// The background and foreground lists are immediate-mode layers below and above
// the UI; they are cleared at the start of every Update().
// ---------------------------------------------------------------------------
class Context : NonCopyable {
public:
    Context();
    ~Context();

    Widget* Root();
    // Layer above the root for popups, menus and tooltips (Absolute layout, viewport sized).
    Widget* Overlay();

    void SetPlatformServices(IPlatformServices* services);  // cursor, clipboard, time
    IPlatformServices* PlatformServices() const { return platform_; }
    void SetViewport(Vec2 sizeDip, float pixelScale);
    Vec2 ViewportSize() const { return viewport_; }
    float PixelScale() const { return pixelScale_; }

    // --- Input (positions in DIPs) -------------------------------------------------------
    void OnMouseMove(Vec2 pos);
    void OnMouseLeave();
    void OnMouseButton(MouseButton b, bool down, Vec2 pos, KeyMods mods, int clickCount = 1);
    // delta in wheel "lines" (+y = away from the user / scroll up).
    void OnMouseWheel(Vec2 delta, Vec2 pos);
    void OnKey(Key key, bool down, bool repeat, KeyMods mods);
    void OnTextInput(u32 codepoint);
    // IME composition start / update / end, routed like keys (focused widget, then ancestors).
    void OnComposition(const CompositionEvent& e);
    void OnFocusLost();
    // Caret of the focused text-input widget in screen DIPs (false when none): the platform places
    // the IME composition / candidate window there.
    bool TextInputCaret(Rect& screenRect) const;

    // --- Frame ---------------------------------------------------------------------------
    void Update(float dt);       // removals, OnUpdate, animations, layout, hover, tooltips
    const DrawList& Render();    // records the whole UI (root + overlay)
    bool NeedsRedraw() const;    // input, running animations, timers or Invalidate()
    DrawList& BackgroundDrawList();
    DrawList& ForegroundDrawList();

    // Seconds until a scheduled redraw (caret blink, tooltip delay); 0 = now, infinity = none.
    // Hosts that sleep while NeedsRedraw() is false should use it as their wait timeout.
    double TimeUntilNextRedraw() const;
    void ScheduleRedraw(double secondsFromNow);
    void Invalidate() { dirty_ = true; }
    // Asks for another frame after the current one (continuous effects such as spinners).
    // Unlike a running animation it stops by itself once the widget stops asking (e.g. hidden).
    void RequestFrame() { frameRequested_ = true; }

    // --- Theme ---------------------------------------------------------------------------
    void SetTheme(const Theme& theme);
    const Theme& GetTheme() const { return theme_; }

    // --- Focus / mouse state -----------------------------------------------------------------
    void SetFocus(Widget* w, bool viaKeyboard = false);
    Widget* Focused() const { return focused_; }
    bool IsFocusVisible() const { return focusVisible_; }
    // Moves focus to the next / previous focusable widget (Tab / Shift+Tab).
    void FocusNext(bool backwards = false);
    // Directional (spatial) navigation: focuses the nearest focusable widget in that direction,
    // inside the topmost open popup when it has focusable content. Arrow keys that the focused
    // widget does not handle call it; gamepad / remote input can call it directly.
    // Returns false when there is nothing in that direction.
    enum class FocusDirection : u8 { Left, Right, Up, Down };
    bool MoveFocus(FocusDirection direction);
    // Activates the focused widget like a click (Enter / Space fallback). False when nothing is focused.
    bool ActivateFocused();
    // Routes all mouse events to `w` until released (set automatically on mouse down).
    void CaptureMouse(Widget* w);
    void ReleaseMouse();
    Widget* MouseCapture() const { return capture_; }
    Widget* HoveredWidget() const { return hoverTarget_; }
    Vec2 MousePos() const { return mousePos_; }
    bool IsMouseDown(MouseButton b = MouseButton::Left) const { return buttons_[size_t(b)]; }
    KeyMods Mods() const { return mods_; }
    // Deepest widget under `screenPos` (overlay first), or nullptr.
    Widget* HitTest(Vec2 screenPos);

    // --- Drag and drop (see ui/DragDrop.h) ---------------------------------------------------
    bool IsDragging() const { return drag_.active; }
    // The data being dragged (inside the UI or from another application), or nullptr.
    const DragData* CurrentDrag() const { return drag_.active ? &drag_.data : nullptr; }
    Widget* DropTarget() const { return drag_.target; }
    DropEffect CurrentDropEffect() const { return drag_.effect; }
    // Starts dragging `data` from `source` now (usually automatic: Widget::onDragStart). The left button
    // should be held: the drop happens on its release. Cancels a drag in progress.
    void BeginDrag(Widget* source, DragData data);
    // Ends a drag inside the UI without a drop (Escape does this).
    void CancelDrag();
    // Drags from other applications (called by the platform layer; positions in DIPs). Each returns the
    // effect the target under `pos` accepts (None = no target).
    DropEffect OnExternalDragEnter(const ExternalDragData& data, Vec2 pos, KeyMods mods);
    DropEffect OnExternalDragOver(Vec2 pos, KeyMods mods);
    void OnExternalDragLeave();
    DropEffect OnExternalDrop(Vec2 pos, KeyMods mods);

    // --- Popups -------------------------------------------------------------------------------
    // Popups are children of Overlay(); opened ones close on outside clicks / Escape.
    void RegisterPopup(Popup* popup);
    void UnregisterPopup(Popup* popup);
    void CloseAllPopups();

    void AddObserver(ContextObserver* observer);
    void RemoveObserver(ContextObserver* observer);

    Animator& GetAnimator() { return animator_; }
    double Time() const;     // seconds (platform clock when available)
    u64 FrameIndex() const { return frame_; }
    // Group-opacity layers recorded by the last Render() (see Widget::groupOpacity).
    int GroupLayerCount() const { return groupLayers_; }

    // Called by ~Widget / Widget::Remove (internal).
    void WidgetDestroyed(Widget* w);
    void QueueRemoval(Widget* w);

private:
    void FlushRemovals();
    void ForgetSubtree(Widget* w);
    void UpdateRecursive(Widget* w, float dt);
    void LayoutAll();
    void PaintRecursive(DrawList& dl, Widget* w);
    Widget* HitTestRecursive(Widget* w, Vec2 p);
    void UpdateHover(bool sendMove);
    void SetHoverChain(Widget* target);
    void UpdateTooltip(float dt);
    void UpdateCursor();
    MouseEvent MakeMouseEvent(Widget* target, MouseButton b = MouseButton::Left, int clicks = 1) const;
    bool ClosePopupsOutside(Vec2 pos);
    void CollectFocusable(Widget* w, std::vector<Widget*>& out);
    void SetPressed(Widget* w);
    void TryStartDrag();
    void UpdateDropTarget();
    DropEffect FinishDrag(bool drop);
    void PaintDragFeedback(DrawList& dl);

    std::unique_ptr<Widget> root_;
    std::unique_ptr<Widget> overlay_;
    Tooltip* tooltip_ = nullptr;
    IPlatformServices* platform_ = nullptr;
    Theme theme_;
    Animator animator_;
    bool ownsGlobalAnimator_ = false;
    DrawList uiList_;
    DrawList backgroundList_;
    DrawList foregroundList_;

    Vec2 viewport_{800.0f, 600.0f};
    float pixelScale_ = 1.0f;
    Vec2 mousePos_{-1e6f, -1e6f};
    bool mouseInside_ = false;
    bool buttons_[size_t(MouseButton::Count)] = {};
    KeyMods mods_;

    Widget* hoverTarget_ = nullptr;          // deepest hovered widget
    std::vector<Widget*> hoverChain_;        // hoverTarget_ and its ancestors
    std::vector<Widget*> scratchChain_;
    Widget* capture_ = nullptr;
    Widget* pressed_ = nullptr;
    Widget* focused_ = nullptr;
    bool focusVisible_ = false;
    std::vector<Popup*> popups_;             // open order
    std::vector<Widget*> removals_;
    std::vector<Widget*> focusScratch_;

    // Drag and drop.
    struct DragState {
        bool active = false;
        bool external = false;    // from another application
        DragData data;
        Widget* target = nullptr;
        DropEffect effect = DropEffect::None;
        Vec2 pos;                 // cursor, screen DIPs
        Vec2 grab;                // cursor relative to the source's screen bounds when the drag started
    } drag_;
    Widget* dragPress_ = nullptr;  // pressed widget that may start a drag once the mouse moves far enough
    Vec2 dragPressPos_;

    // Tooltip state.
    Widget* tooltipSource_ = nullptr;
    float tooltipTimer_ = 0.0f;
    Widget* tooltipSuppressedFor_ = nullptr;  // clicked: no tooltip until the mouse leaves it
    double tooltipWarmUntil_ = 0.0;

    bool dirty_ = true;
    u64 layoutFallbackRevision_ = 0;
    bool frameRequested_ = false;
    double wakeAt_ = -1.0;
    double time_ = 0.0;
    u64 frame_ = 0;
    int groupLayers_ = 0;
    // Its destructor tells the observers that the context is gone (runs after ~Context reset the tree).
    struct ObserverList {
        std::vector<ContextObserver*> list;
        ~ObserverList() {
            for (ContextObserver* o : std::vector<ContextObserver*>(list)) o->OnContextDestroyed();
        }
    } observers_;
};

} // namespace ideX::ui
