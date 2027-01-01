#include "ideX/ui/Context.h"

#include "Internal.h"
#include "ideX/ui/Popup.h"
#include "ideX/ui/widgets/Menu.h"
#include "ideX/ui/widgets/Tooltip.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ideX::ui {
namespace {

// Animator::Global() is ticked by exactly one context: the first one created, then (when it is
// destroyed) the oldest live one. Contexts are created and used on one thread.
Context* g_globalAnimatorOwner = nullptr;
std::vector<Context*>& LiveContexts() {
    static std::vector<Context*> contexts;
    return contexts;
}

// Overlay root: popups place themselves around their anchors, everything else at
// layout.position, kept inside the viewport.
class OverlayLayer final : public Widget {
public:
    OverlayLayer() {
        layout.mode = LayoutMode::Absolute;
        hitTestVisible = false;
    }
    Vec2 OnMeasure(Vec2 available) override {
        for (auto& c : Children())
            if (c->visible && !c->IsRemoved()) c->Measure(available);
        return available;
    }
    void OnArrange(const Rect& content) override {
        for (auto& cp : Children()) {
            Widget* c = cp.get();
            if (!c->visible || c->IsRemoved()) continue;
            Vec2 s = c->Measure(content.Size());
            Vec2 pos;
            if (auto* popup = WidgetCast<Popup>(c)) {
                pos = popup->ComputePosition(s, content.Size());
            } else {
                pos = c->layout.position;
                pos.x = std::clamp(pos.x, 0.0f, std::max(0.0f, content.w - s.x));
                pos.y = std::clamp(pos.y, 0.0f, std::max(0.0f, content.h - s.y));
            }
            c->Arrange({content.Pos() + pos, s});
        }
    }
};

bool IsInSubtree(const Widget* root, const Widget* w) { return w && (w == root || root->IsAncestorOf(w)); }

Widget* TooltipSourceOf(Widget* w) {
    for (; w; w = w->Parent())
        if (!w->tooltip.empty()) return w;
    return nullptr;
}

// --- Group opacity helpers -------------------------------------------------------------
// Room around the subtree bounds for shadows, glows and focus rings drawn outside the boxes.
constexpr float kGroupLayerPad = 48.0f;

bool IsPaintedChild(const Widget* c) { return c->visible && !c->IsRemoved() && c->opacity > 0.001f; }

bool HasPaintedChildren(const Widget* w) {
    for (auto& c : w->Children())
        if (IsPaintedChild(c.get())) return true;
    return false;
}

bool SubtreePaintsBackdrop(const Widget* w) {
    if (w->PaintsBackdrop()) return true;
    for (auto& c : w->Children())
        if (IsPaintedChild(c.get()) && SubtreePaintsBackdrop(c.get())) return true;
    return false;
}

// Visual bounds of a subtree in the layout space of `w` (w's own render transform not applied).
Rect SubtreeVisualBounds(const Widget* w) {
    Rect r = w->Bounds().Expanded(std::max(w->style.VisualExtent(), kGroupLayerPad));
    Rect kids;
    bool any = false;
    for (auto& cp : w->Children()) {
        const Widget* c = cp.get();
        if (!IsPaintedChild(c)) continue;
        Rect cb = SubtreeVisualBounds(c);
        if (c->HasRenderTransform()) cb = c->RenderTransform().ApplyBounds(cb);
        kids = any ? kids.Union(cb) : cb;
        any = true;
    }
    if (any) {
        if (w->clipChildren) kids = kids.Intersect(w->ChildClipRect());
        r = r.Union(kids);
    }
    return r;
}

} // namespace

// ===========================================================================
// Construction
// ===========================================================================
Context::Context() : theme_(Theme::Dark()) {
    root_ = std::make_unique<Widget>();
    root_->SetContextRecursive(this);
    overlay_ = std::make_unique<OverlayLayer>();
    overlay_->SetContextRecursive(this);
    tooltip_ = overlay_->Add<Tooltip>();
    LiveContexts().push_back(this);
    if (!g_globalAnimatorOwner) {
        g_globalAnimatorOwner = this;
        ownsGlobalAnimator_ = true;
    }
}

Context::~Context() {
    Animator::Scope scope(animator_);
    popups_.clear();
    root_.reset();
    overlay_.reset();
    std::vector<Context*>& live = LiveContexts();
    std::erase(live, this);
    if (ownsGlobalAnimator_) {
        // Hand Animator::Global() to the oldest remaining context so global animations keep running.
        g_globalAnimatorOwner = live.empty() ? nullptr : live.front();
        if (g_globalAnimatorOwner) {
            g_globalAnimatorOwner->ownsGlobalAnimator_ = true;
            g_globalAnimatorOwner->Invalidate();
        }
    }
}

Widget* Context::Root() { return root_.get(); }
Widget* Context::Overlay() { return overlay_.get(); }

void Context::SetPlatformServices(IPlatformServices* services) { platform_ = services; }

void Context::SetViewport(Vec2 sizeDip, float pixelScale) {
    if (sizeDip != viewport_ || pixelScale != pixelScale_) dirty_ = true;
    viewport_ = sizeDip;
    pixelScale_ = pixelScale > 0.0f ? pixelScale : 1.0f;
}

void Context::SetTheme(const Theme& theme) {
    theme_ = theme;
    dirty_ = true;
}

double Context::Time() const { return platform_ ? platform_->TimeSeconds() : time_; }

DrawList& Context::BackgroundDrawList() { return backgroundList_; }
DrawList& Context::ForegroundDrawList() { return foregroundList_; }

// ===========================================================================
// Redraw scheduling
// ===========================================================================
bool Context::NeedsRedraw() const {
    if (dirty_ || frameRequested_ || animator_.HasActive() || layoutFallbackRevision_ != Font::FallbackRevision())
        return true;
    if (ownsGlobalAnimator_ && Animator::Global().HasActive()) return true;
    if (wakeAt_ >= 0.0) return !platform_ || Time() >= wakeAt_;
    return false;
}

double Context::TimeUntilNextRedraw() const {
    if (NeedsRedraw()) return 0.0;
    if (wakeAt_ < 0.0) return std::numeric_limits<double>::infinity();
    return std::max(0.0, wakeAt_ - Time());
}

void Context::ScheduleRedraw(double secondsFromNow) {
    double t = Time() + std::max(0.0, secondsFromNow);
    if (wakeAt_ < 0.0 || t < wakeAt_) wakeAt_ = t;
}

// ===========================================================================
// Widget lifetime bookkeeping
// ===========================================================================
void Context::WidgetDestroyed(Widget* w) {
    for (ContextObserver* o : observers_.list) o->OnWidgetDestroyed(w);
    if (hoverTarget_ == w) hoverTarget_ = nullptr;
    std::erase(hoverChain_, w);
    if (capture_ == w) capture_ = nullptr;
    if (pressed_ == w) pressed_ = nullptr;
    if (focused_ == w) focused_ = nullptr;
    if (tooltipSource_ == w) tooltipSource_ = nullptr;
    if (tooltipSuppressedFor_ == w) tooltipSuppressedFor_ = nullptr;
    if (tooltip_ == w) tooltip_ = nullptr;
    if (dragPress_ == w) dragPress_ = nullptr;
    if (drag_.target == w) {
        drag_.target = nullptr;
        drag_.effect = DropEffect::None;
    }
    if (drag_.data.source == w) drag_.data.source = nullptr;  // the drag goes on without a ghost
    std::erase(removals_, w);
    std::erase_if(popups_, [w](Popup* p) { return static_cast<Widget*>(p) == w; });
    for (Popup* p : popups_)
        if (p->owner == w) p->owner = nullptr;  // e.g. the widget a dialog returns the focus to
    dirty_ = true;
}

void Context::QueueRemoval(Widget* w) {
    removals_.push_back(w);
    ForgetSubtree(w);
    dirty_ = true;
}

// Drops every reference into a subtree that is about to disappear.
void Context::ForgetSubtree(Widget* w) {
    if (IsInSubtree(w, capture_)) capture_ = nullptr;
    if (IsInSubtree(w, pressed_)) SetPressed(nullptr);
    if (IsInSubtree(w, focused_)) SetFocus(nullptr);
    if (IsInSubtree(w, tooltipSource_)) tooltipSource_ = nullptr;
    if (IsInSubtree(w, tooltipSuppressedFor_)) tooltipSuppressedFor_ = nullptr;
    if (IsInSubtree(w, hoverTarget_)) SetHoverChain(w->Parent());
    if (IsInSubtree(w, dragPress_)) dragPress_ = nullptr;
    if (IsInSubtree(w, drag_.target)) {
        drag_.target->dragOver_ = false;
        drag_.target = nullptr;
        drag_.effect = DropEffect::None;
    }
    std::erase_if(popups_, [w](Popup* p) { return IsInSubtree(w, p); });
}

void Context::FlushRemovals() {
    while (!removals_.empty()) {
        Widget* w = removals_.back();
        removals_.pop_back();
        if (Widget* p = w->Parent()) p->DestroyRemovedChildren();
    }
}

// ===========================================================================
// Hit testing and hover
// ===========================================================================
Widget* Context::HitTestRecursive(Widget* w, Vec2 p) {
    if (!w->visible || w->removed_ || w->opacity <= 0.0f) return nullptr;
    Vec2 lp = w->HasRenderTransform() ? w->RenderTransform().Inverse().Apply(p) : p;
    bool inside = w->HitTestSelf(lp);
    if (w->clipChildren && !w->ChildClipRect().Contains(lp)) {
        return inside && w->hitTestVisible ? w : nullptr;
    }
    if (!w->hitTestChildren) return inside && w->hitTestVisible ? w : nullptr;
    for (size_t i = w->children_.size(); i-- > 0;) {
        if (Widget* hit = HitTestRecursive(w->children_[i].get(), lp)) return hit;
    }
    return inside && w->hitTestVisible ? w : nullptr;
}

Widget* Context::HitTest(Vec2 screenPos) {
    if (Widget* hit = HitTestRecursive(overlay_.get(), screenPos)) return hit;
    return HitTestRecursive(root_.get(), screenPos);
}

void Context::SetHoverChain(Widget* target) {
    scratchChain_.clear();
    for (Widget* w = target; w; w = w->parent_) scratchChain_.push_back(w);
    // Leave: deepest first.
    for (Widget* w : hoverChain_) {
        if (std::find(scratchChain_.begin(), scratchChain_.end(), w) == scratchChain_.end()) {
            w->hovered_ = false;
            w->OnMouseLeave();
            dirty_ = true;
        }
    }
    // Enter: outermost first.
    for (size_t i = scratchChain_.size(); i-- > 0;) {
        Widget* w = scratchChain_[i];
        if (!w->hovered_) {
            w->hovered_ = true;
            w->OnMouseEnter();
            dirty_ = true;
        }
    }
    hoverChain_.swap(scratchChain_);
    hoverTarget_ = target;
}

void Context::UpdateHover(bool sendMove) {
    if (drag_.active) {  // nothing is hovered while something is dragged
        if (hoverTarget_) SetHoverChain(nullptr);
        return;
    }
    Widget* target = mouseInside_ ? HitTest(mousePos_) : nullptr;
    // While the mouse is captured only the capturing widget (and its subtree) can be hovered.
    if (capture_ && !IsInSubtree(capture_, target)) target = nullptr;
    if (capture_ && !target && capture_->HitTestSelf(capture_->ScreenToLocal(mousePos_))) target = capture_;
    if (target != hoverTarget_) SetHoverChain(target);
    if (!sendMove) return;
    if (capture_) {
        MouseEvent e = MakeMouseEvent(capture_);
        capture_->OnMouseMove(e);
        return;
    }
    for (Widget* w = target; w; w = w->parent_) {
        if (!w->IsEnabled()) continue;
        MouseEvent e = MakeMouseEvent(w);
        if (w->OnMouseMove(e)) break;
    }
}

void Context::UpdateCursor() {
    if (!platform_) return;
    if (drag_.active) {
        // External drags: the OS draws the cursor.
        if (!drag_.external) platform_->SetCursor(drag_.effect != DropEffect::None ? Cursor::Arrow : Cursor::NotAllowed);
        return;
    }
    Widget* src = capture_ ? capture_ : hoverTarget_;
    Cursor c = Cursor::Arrow;
    if (src && src->IsEnabled()) {
        for (Widget* w = src; w; w = w->parent_) {
            if (w->cursor != Cursor::Arrow) {
                c = w->cursor;
                break;
            }
        }
    }
    platform_->SetCursor(c);
}

MouseEvent Context::MakeMouseEvent(Widget* target, MouseButton b, int clicks) const {
    MouseEvent e;
    e.pos = target ? target->ScreenToLocal(mousePos_) : mousePos_;
    e.button = b;
    e.clickCount = clicks;
    e.mods = mods_;
    return e;
}

// ===========================================================================
// Input
// ===========================================================================
void Context::OnMouseMove(Vec2 pos) {
    Animator::Scope scope(animator_);
    if (tooltipSuppressedFor_ && !tooltipSuppressedFor_->ScreenBounds().Contains(pos)) tooltipSuppressedFor_ = nullptr;
    Vec2 delta = mouseInside_ ? pos - mousePos_ : Vec2{};
    mousePos_ = pos;
    mouseInside_ = true;
    dirty_ = true;
    // Drag and drop: a press that moved far enough turns into a drag; while dragging, moves only steer it.
    if (dragPress_ && buttons_[size_t(MouseButton::Left)] && Vec2::Distance(pos, dragPressPos_) >= theme_.dragThreshold)
        TryStartDrag();
    if (drag_.active && !drag_.external) {
        drag_.pos = pos;
        UpdateDropTarget();
        UpdateCursor();
        FlushRemovals();
        return;
    }
    // Hover and move dispatch (captured widgets get every move, with the delta).
    Widget* target = HitTest(mousePos_);
    if (capture_ && !IsInSubtree(capture_, target)) target = nullptr;
    if (target != hoverTarget_) SetHoverChain(target);
    if (capture_) {
        MouseEvent e = MakeMouseEvent(capture_);
        e.delta = delta;
        capture_->OnMouseMove(e);
    } else {
        for (Widget* w = target; w; w = w->parent_) {
            if (!w->IsEnabled()) continue;
            MouseEvent e = MakeMouseEvent(w);
            e.delta = delta;
            if (w->OnMouseMove(e)) break;
        }
    }
    UpdateCursor();
    FlushRemovals();
}

void Context::OnMouseLeave() {
    Animator::Scope scope(animator_);
    mouseInside_ = false;
    dirty_ = true;
    if (drag_.active && !drag_.external) {  // dragged outside: no target until the mouse comes back
        UpdateDropTarget();
        UpdateCursor();
        FlushRemovals();
        return;
    }
    if (!capture_) SetHoverChain(nullptr);
    if (tooltip_) tooltip_->Hide();
    tooltipSource_ = nullptr;
    FlushRemovals();
}

void Context::SetPressed(Widget* w) {
    if (pressed_) pressed_->pressed_ = false;
    pressed_ = w;
    if (w) w->pressed_ = true;
}

bool Context::ClosePopupsOutside(Vec2 pos) {
    bool closed = false;
    for (size_t i = popups_.size(); i-- > 0;) {
        if (i >= popups_.size()) continue;
        Popup* p = popups_[i];
        if (!p->IsOpen()) continue;
        if (p->ScreenBounds().Contains(pos)) break;
        if (p->owner && p->owner->ScreenBounds().Contains(pos)) break;
        if (!p->closeOnOutsideClick) break;
        p->Close();
        closed = true;
    }
    return closed;
}

void Context::OnMouseButton(MouseButton b, bool down, Vec2 pos, KeyMods mods, int clickCount) {
    Animator::Scope scope(animator_);
    mods_ = mods;
    mousePos_ = pos;
    mouseInside_ = true;
    buttons_[size_t(b)] = down;
    dirty_ = true;

    if (drag_.active && !drag_.external) {
        // Releasing the left button drops; other buttons are ignored while dragging.
        if (!down && b == MouseButton::Left) {
            drag_.pos = pos;
            UpdateDropTarget();
            FinishDrag(true);
        }
        UpdateCursor();
        FlushRemovals();
        return;
    }
    if (b == MouseButton::Left) {
        dragPress_ = nullptr;
        dragPressPos_ = pos;
    }

    if (down) {
        if (tooltip_) tooltip_->Hide();
        ClosePopupsOutside(pos);
        Widget* target = HitTest(pos);
        if (b == MouseButton::Left) dragPress_ = target;  // may start a drag (see OnMouseMove)
        if (!capture_) SetHoverChain(target);
        // The clicked widget shows no tooltip until the mouse really leaves it (robust to the
        // spurious leave / enter pairs some platforms send around mouse capture).
        tooltipSuppressedFor_ = TooltipSourceOf(hoverTarget_);

        if (b == MouseButton::Left) {
            // Focus follows the click: nearest focusable ancestor, or nothing.
            Widget* focusTarget = nullptr;
            for (Widget* w = target; w; w = w->parent_) {
                if (w->focusable && w->IsEnabled()) {
                    focusTarget = w;
                    break;
                }
            }
            // A click on a non-focusable part of the open popup that holds the focus (a dialog's
            // backdrop, a menu's padding) keeps it there: modal focus traps stay intact.
            bool keep = false;
            if (!focusTarget && focused_)
                for (Popup* p : popups_)
                    if (p->IsOpen() && IsInSubtree(p, target) && IsInSubtree(p, focused_)) keep = true;
            if (!keep) SetFocus(focusTarget, false);
        }
        if (capture_) {
            MouseEvent e = MakeMouseEvent(capture_, b, clickCount);
            capture_->OnMouseDown(e);
        } else {
            bool handled = false;
            for (Widget* w = target; w; w = w->parent_) {
                if (!w->IsEnabled()) continue;
                MouseEvent e = MakeMouseEvent(w, b, clickCount);
                if (w->OnMouseDown(e)) {
                    // Implicit capture: the handler gets moves and the release.
                    if (!w->removed_) {
                        capture_ = w;
                        if (b == MouseButton::Left) SetPressed(w);
                    }
                    handled = true;
                    break;
                }
            }
            // Unhandled right click: the nearest context menu.
            if (!handled && b == MouseButton::Right) {
                for (Widget* w = target; w; w = w->parent_) {
                    if (w->contextMenu && w->IsEnabled()) {
                        OpenContextMenu(*this, w->contextMenu, pos, w);
                        break;
                    }
                }
            }
        }
    } else {
        if (capture_) {
            Widget* w = capture_;
            MouseEvent e = MakeMouseEvent(w, b, clickCount);
            w->OnMouseUp(e);
            if (b == MouseButton::Left && pressed_ == w && capture_ == w) {
                Widget* under = HitTest(pos);
                bool inside = IsInSubtree(w, under);
                SetPressed(nullptr);
                if (inside && w->IsEnabled() && !w->removed_) w->OnClick(MakeMouseEvent(w, b, clickCount));
            }
            bool anyDown = false;
            for (bool d : buttons_) anyDown |= d;
            if (!anyDown) capture_ = nullptr;
        } else {
            Widget* target = HitTest(pos);
            for (Widget* w = target; w; w = w->parent_) {
                if (!w->IsEnabled()) continue;
                if (w->OnMouseUp(MakeMouseEvent(w, b, clickCount))) break;
            }
        }
        UpdateHover(false);
    }
    UpdateCursor();
    FlushRemovals();
}

void Context::OnMouseWheel(Vec2 delta, Vec2 pos) {
    Animator::Scope scope(animator_);
    mousePos_ = pos;
    mouseInside_ = true;
    dirty_ = true;
    if (tooltip_) tooltip_->Hide();
    tooltipSuppressedFor_ = TooltipSourceOf(HitTest(pos));
    Widget* target = capture_ ? capture_ : HitTest(pos);
    for (Widget* w = target; w; w = w->parent_) {
        if (!w->IsEnabled()) continue;
        MouseEvent e = MakeMouseEvent(w);
        e.wheel = delta;
        if (w->OnMouseWheel(e)) break;
    }
    FlushRemovals();
}

void Context::OnKey(Key key, bool down, bool repeat, KeyMods mods) {
    Animator::Scope scope(animator_);
    mods_ = mods;
    dirty_ = true;
    if (drag_.active && !drag_.external) {
        // While dragging, keys do not reach the widgets: Escape cancels, modifiers may change the effect.
        if (down && key == Key::Escape) FinishDrag(false);
        else UpdateDropTarget();
        UpdateCursor();
        FlushRemovals();
        return;
    }
    KeyEvent e;
    e.key = key;
    e.repeat = repeat;
    e.mods = mods;
    bool handled = false;
    for (Widget* w = focused_; w; w = w->parent_) {
        if (!w->IsEnabled()) continue;
        if (down ? w->OnKeyDown(e) : w->OnKeyUp(e)) {
            handled = true;
            break;
        }
    }
    if (down && !handled) {
        const bool plain = !mods.ctrl && !mods.alt && !mods.super;
        if (key == Key::Tab && !mods.ctrl && !mods.alt) {
            FocusNext(mods.shift);
        } else if (plain && !mods.shift && focused_ &&
                   (key == Key::Left || key == Key::Right || key == Key::Up || key == Key::Down)) {
            // Arrows the focused widget did not use move the focus spatially.
            MoveFocus(key == Key::Left ? FocusDirection::Left
                      : key == Key::Right ? FocusDirection::Right
                      : key == Key::Up ? FocusDirection::Up
                                       : FocusDirection::Down);
        } else if (plain && !repeat && focused_ && (key == Key::Enter || key == Key::Space)) {
            ActivateFocused();  // widgets without their own key handling activate like a click
        } else if (key == Key::F10 && mods.shift) {
            // Keyboard context menu of the focused widget (or its nearest ancestor with one).
            for (Widget* w = focused_; w; w = w->parent_) {
                if (w->contextMenu && w->IsEnabled()) {
                    Rect r = focused_->ScreenBounds();
                    OpenContextMenu(*this, w->contextMenu, {r.x + 8.0f, r.Bottom()}, focused_);
                    break;
                }
            }
        } else if (key == Key::Escape) {
            for (size_t i = popups_.size(); i-- > 0;) {
                if (popups_[i]->IsOpen() && popups_[i]->closeOnEscape) {
                    popups_[i]->Close();
                    break;
                }
            }
        }
    }
    FlushRemovals();
}

void Context::OnTextInput(u32 codepoint) {
    if (codepoint < 32 || codepoint == 127) return;  // control characters come through OnKey
    Animator::Scope scope(animator_);
    dirty_ = true;
    for (Widget* w = focused_; w; w = w->parent_) {
        if (!w->IsEnabled()) continue;
        if (w->OnTextInput(codepoint)) break;
    }
    FlushRemovals();
}

void Context::OnComposition(const CompositionEvent& e) {
    Animator::Scope scope(animator_);
    dirty_ = true;
    for (Widget* w = focused_; w; w = w->parent_) {
        if (!w->IsEnabled()) continue;
        if (w->OnComposition(e)) break;
    }
    FlushRemovals();
}

bool Context::TextInputCaret(Rect& screenRect) const {
    return focused_ && !focused_->removed_ && focused_->IsEnabled() && focused_->TextInputCaret(screenRect);
}

void Context::OnFocusLost() {
    Animator::Scope scope(animator_);
    dirty_ = true;
    if (drag_.active && !drag_.external) FinishDrag(false);
    dragPress_ = nullptr;
    capture_ = nullptr;
    SetPressed(nullptr);
    for (bool& b : buttons_) b = false;
    mods_ = {};
    if (tooltip_) tooltip_->Hide();
    FlushRemovals();
}

// ===========================================================================
// Focus
// ===========================================================================
void Context::SetFocus(Widget* w, bool viaKeyboard) {
    if (w && (w->removed_ || !w->IsEnabled())) w = nullptr;
    focusVisible_ = w && viaKeyboard;
    if (w == focused_) return;
    Widget* old = focused_;
    focused_ = w;
    dirty_ = true;
    if (old) {
        old->focused_ = false;
        old->OnFocusChanged(false);
    }
    if (w && focused_ == w) {
        w->focused_ = true;
        w->OnFocusChanged(true);
        if (viaKeyboard)
            for (Widget* p = w->parent_; p; p = p->parent_) p->OnDescendantFocused(w);
    }
    if (focused_ == w)
        for (ContextObserver* o : observers_.list) o->OnFocusChanged(w);
}

void Context::CollectFocusable(Widget* w, std::vector<Widget*>& out) {
    if (!w->visible || w->removed_ || !w->enabled) return;
    if (w->focusable) out.push_back(w);
    for (auto& c : w->children_) CollectFocusable(c.get(), out);
}

void Context::FocusNext(bool backwards) {
    focusScratch_.clear();
    // An open popup keeps Tab navigation inside itself when it has focusable content.
    for (size_t i = popups_.size(); i-- > 0 && focusScratch_.empty();)
        if (popups_[i]->IsOpen()) CollectFocusable(popups_[i], focusScratch_);
    if (focusScratch_.empty()) CollectFocusable(root_.get(), focusScratch_);
    if (focusScratch_.empty()) return;
    auto it = std::find(focusScratch_.begin(), focusScratch_.end(), focused_);
    int n = int(focusScratch_.size());
    int index;
    if (it == focusScratch_.end()) index = backwards ? n - 1 : 0;
    else index = (int(it - focusScratch_.begin()) + (backwards ? n - 1 : 1)) % n;
    SetFocus(focusScratch_[size_t(index)], true);
}

bool Context::MoveFocus(FocusDirection dir) {
    focusScratch_.clear();
    for (size_t i = popups_.size(); i-- > 0 && focusScratch_.empty();)
        if (popups_[i]->IsOpen()) CollectFocusable(popups_[i], focusScratch_);
    if (focusScratch_.empty()) CollectFocusable(root_.get(), focusScratch_);
    if (focusScratch_.empty()) return false;
    if (!focused_ || std::find(focusScratch_.begin(), focusScratch_.end(), focused_) == focusScratch_.end()) {
        SetFocus(focusScratch_.front(), true);  // nothing focused in scope yet: start at the first widget
        return true;
    }
    const Rect cur = focused_->ScreenBounds();
    const Vec2 axis = dir == FocusDirection::Left ? Vec2{-1.0f, 0.0f}
                    : dir == FocusDirection::Right ? Vec2{1.0f, 0.0f}
                    : dir == FocusDirection::Up ? Vec2{0.0f, -1.0f}
                                                : Vec2{0.0f, 1.0f};
    const bool horizontal = axis.y == 0.0f;
    Widget* best = nullptr;
    float bestScore = kInfinity;
    for (Widget* w : focusScratch_) {
        if (w == focused_ || focused_->IsAncestorOf(w) || w->IsAncestorOf(focused_)) continue;
        Rect r = w->ScreenBounds();
        if (r.IsEmpty()) continue;
        // Must lie in that direction: its near edge past our center (a wide widget below that also
        // reaches further right is "below", not "right").
        float primary = horizontal ? (r.Center().x - cur.Center().x) * axis.x : (r.Center().y - cur.Center().y) * axis.y;
        bool beyond = dir == FocusDirection::Right ? r.x >= cur.Center().x
                    : dir == FocusDirection::Left ? r.Right() <= cur.Center().x
                    : dir == FocusDirection::Down ? r.y >= cur.Center().y
                                                  : r.Bottom() <= cur.Center().y;
        if (primary <= 0.5f || !beyond) continue;
        // Distance between the facing edges, plus misalignment on the other axis (0 when they overlap).
        float gap = dir == FocusDirection::Right ? r.x - cur.Right()
                  : dir == FocusDirection::Left ? cur.x - r.Right()
                  : dir == FocusDirection::Down ? r.y - cur.Bottom()
                                                : cur.y - r.Bottom();
        float lo = horizontal ? std::max(r.y, cur.y) : std::max(r.x, cur.x);
        float hi = horizontal ? std::min(r.Bottom(), cur.Bottom()) : std::min(r.Right(), cur.Right());
        float misalign = std::max(0.0f, lo - hi);
        // Candidates overlapping our row / column ("in the beam") always win over diagonal ones.
        float score = std::max(0.0f, gap) + misalign * 2.5f + (lo < hi ? 0.0f : 100000.0f);
        if (score < bestScore) {
            bestScore = score;
            best = w;
        }
    }
    if (!best) return false;
    SetFocus(best, true);
    return true;
}

bool Context::ActivateFocused() {
    if (!focused_ || !focused_->IsEnabled()) return false;
    Rect r = focused_->Bounds();
    MouseEvent e;
    e.pos = r.Center();
    e.mods = mods_;
    focused_->OnClick(e);
    FlushRemovals();
    return true;
}

void Context::AddObserver(ContextObserver* observer) {
    if (observer && std::find(observers_.list.begin(), observers_.list.end(), observer) == observers_.list.end())
        observers_.list.push_back(observer);
}

void Context::RemoveObserver(ContextObserver* observer) { std::erase(observers_.list, observer); }

void Context::CaptureMouse(Widget* w) { capture_ = w; }
void Context::ReleaseMouse() { capture_ = nullptr; }

// ===========================================================================
// Drag and drop
// ===========================================================================
void Context::TryStartDrag() {
    Widget* start = dragPress_;
    dragPress_ = nullptr;  // one attempt per press
    // Nearest drag source from the pressed widget up, but not above the widget that took the press: it
    // owns the gesture (a slider inside a draggable card keeps sliding).
    Widget* stop = capture_ && IsInSubtree(capture_, start) ? capture_->parent_ : nullptr;
    for (Widget* w = start; w && w != stop; w = w->parent_) {
        if (w->removed_ || !w->IsEnabled()) continue;
        DragData data;
        if (w->OnDragStart(data)) {
            BeginDrag(w, std::move(data));
            // Grabbed where the button went down, so the ghost moves with the mouse without a jump.
            if (drag_.active && drag_.data.source == w) drag_.grab = dragPressPos_ - w->ScreenBounds().Pos();
            return;
        }
    }
}

void Context::BeginDrag(Widget* source, DragData data) {
    Animator::Scope scope(animator_);
    if (drag_.active) FinishDrag(false);
    if (source && (source->removed_ || source->context_ != this)) source = nullptr;
    drag_ = DragState{};
    drag_.active = true;
    drag_.data = std::move(data);
    drag_.data.source = source;
    drag_.pos = mousePos_;
    if (source) {
        drag_.grab = mousePos_ - source->ScreenBounds().Pos();
        source->dragged_ = true;
    }
    dragPress_ = nullptr;
    // The press becomes the drag: no click on release, and the pressed widget lets go of the mouse.
    SetPressed(nullptr);
    capture_ = nullptr;
    if (tooltip_) tooltip_->Hide();
    tooltipSource_ = nullptr;
    SetHoverChain(nullptr);
    UpdateDropTarget();
    UpdateCursor();
    dirty_ = true;
}

void Context::CancelDrag() {
    Animator::Scope scope(animator_);
    FinishDrag(false);
    FlushRemovals();
}

void Context::UpdateDropTarget() {
    if (!drag_.active) return;
    Widget* hit = drag_.external || mouseInside_ ? HitTest(drag_.pos) : nullptr;
    Widget* target = nullptr;
    DropEffect effect = DropEffect::None;
    for (Widget* w = hit; w; w = w->parent_) {
        if (w->removed_ || !w->IsEnabled()) continue;
        DragEvent e{drag_.data, w->ScreenToLocal(drag_.pos), mods_, drag_.external};
        DropEffect r = w->OnDragOver(e);
        if (r != DropEffect::None) {
            target = w;
            effect = r;
            break;
        }
    }
    if (target != drag_.target) {
        if (Widget* old = drag_.target) {
            old->dragOver_ = false;
            old->OnDragLeave();
        }
        drag_.target = target;
        if (target) target->dragOver_ = true;
        dirty_ = true;
    }
    if (effect != drag_.effect) dirty_ = true;
    drag_.effect = effect;
}

DropEffect Context::FinishDrag(bool drop) {
    if (!drag_.active) return DropEffect::None;
    DropEffect result = DropEffect::None;
    Widget* target = drag_.target;
    if (drop && target && drag_.effect != DropEffect::None) {
        DragEvent e{drag_.data, target->ScreenToLocal(drag_.pos), mods_, drag_.external};
        if (target->OnDrop(e)) result = drag_.effect;
    }
    // OnDrop may have removed widgets (deferred; ForgetSubtree cleared the target if it was one of them).
    if (Widget* t = drag_.target) {
        t->dragOver_ = false;
        if (result == DropEffect::None) t->OnDragLeave();
    }
    DragData data = std::move(drag_.data);
    drag_ = DragState{};
    if (Widget* source = data.source) {
        source->dragged_ = false;
        source->OnDragEnd(data, result);
    }
    dirty_ = true;
    UpdateHover(false);
    UpdateCursor();
    return result;
}

DropEffect Context::OnExternalDragEnter(const ExternalDragData& data, Vec2 pos, KeyMods mods) {
    Animator::Scope scope(animator_);
    if (drag_.active) FinishDrag(false);
    drag_ = DragState{};
    drag_.active = true;
    drag_.external = true;
    drag_.data.type = std::string(data.files.empty() ? kDragText : kDragFiles);
    drag_.data.files = data.files;
    drag_.data.text = data.text;
    drag_.pos = mousePos_ = pos;
    mouseInside_ = true;
    mods_ = mods;
    dirty_ = true;
    if (tooltip_) tooltip_->Hide();
    tooltipSource_ = nullptr;
    SetHoverChain(nullptr);
    UpdateDropTarget();
    FlushRemovals();
    return drag_.effect;
}

DropEffect Context::OnExternalDragOver(Vec2 pos, KeyMods mods) {
    if (!drag_.active || !drag_.external) return DropEffect::None;
    Animator::Scope scope(animator_);
    drag_.pos = mousePos_ = pos;
    mods_ = mods;
    UpdateDropTarget();
    FlushRemovals();
    return drag_.effect;
}

void Context::OnExternalDragLeave() {
    if (!drag_.active || !drag_.external) return;
    Animator::Scope scope(animator_);
    mouseInside_ = false;
    FinishDrag(false);
    FlushRemovals();
}

DropEffect Context::OnExternalDrop(Vec2 pos, KeyMods mods) {
    if (!drag_.active || !drag_.external) return DropEffect::None;
    Animator::Scope scope(animator_);
    drag_.pos = mousePos_ = pos;
    mods_ = mods;
    UpdateDropTarget();
    DropEffect result = FinishDrag(true);
    FlushRemovals();
    return result;
}

void Context::PaintDragFeedback(DrawList& dl) {
    // Drop highlight: accent outline with the target's corner radius (panels round their corners by variant).
    if (Widget* t = drag_.target; t && t->dropHighlight && !t->removed_) {
        const Rect r = t->ScreenBounds();
        dl.FillRect(r, theme_.accent.WithAlpha(0.08f), t->ChildClipRadius());
        dl.StrokeRect(r.Expanded(-1.0f), theme_.accent, 2.0f, std::max(0.0f, t->ChildClipRadius() - 1.0f));
    }
    if (drag_.external) return;  // the OS shows what is dragged from other applications
    const DragData& d = drag_.data;
    if (d.preview) {
        d.preview(dl, drag_.pos);
        return;
    }
    Widget* src = d.source;
    if (!d.ghost || !src || src->removed_ || !src->visible) return;
    // Ghost: the source subtree painted again, translucent, where the cursor holds it. It is painted as it
    // looks when not dragged (full opacity, IsDragged() false), whatever the source does to show its slot.
    const Rect screen = src->ScreenBounds();
    const Vec2 at = drag_.pos - drag_.grab;
    dl.Shadow({at, screen.Size()}, src->ChildClipRadius(), {.offset = {0.0f, 8.0f}, .blur = 24.0f, .color = Color::Black(0.3f)});
    const Transform2D parentToScreen = src->parent_ ? src->parent_->LocalToScreen() : Transform2D{};
    dl.PushTransform(Transform2D::Translation(at - screen.Pos()) * parentToScreen);
    LayerDesc layer;
    layer.opacity = 0.85f;
    layer.bounds = src->HasRenderTransform() ? src->RenderTransform().ApplyBounds(SubtreeVisualBounds(src))
                                             : SubtreeVisualBounds(src);
    dl.PushLayer(layer);
    const float opacity = src->opacity;
    src->opacity = 1.0f;
    src->dragged_ = false;
    PaintRecursive(dl, src);
    src->dragged_ = true;
    src->opacity = opacity;
    dl.PopLayer();
    dl.PopTransform();
}

// ===========================================================================
// Popups
// ===========================================================================
void Context::RegisterPopup(Popup* popup) {
    if (std::find(popups_.begin(), popups_.end(), popup) == popups_.end()) popups_.push_back(popup);
}

void Context::UnregisterPopup(Popup* popup) { std::erase(popups_, popup); }

void Context::CloseAllPopups() {
    std::vector<Popup*> open = popups_;
    for (Popup* p : open) p->Close();
}

// ===========================================================================
// Frame
// ===========================================================================
void Context::UpdateRecursive(Widget* w, float dt) {
    if (!w->visible || w->removed_) return;
    w->OnUpdate(dt);
    if (w->onUpdate) w->onUpdate(dt);
    w->animations.Collect();
    // Index loop: OnUpdate may add children.
    for (size_t i = 0; i < w->children_.size(); ++i) UpdateRecursive(w->children_[i].get(), dt);
}

void Context::LayoutAll() {
    layoutFallbackRevision_ = Font::FallbackRevision();
    BeginLayoutPass();
    Rect viewport{0.0f, 0.0f, viewport_.x, viewport_.y};
    root_->Measure(viewport_);
    root_->Arrange(viewport);
    overlay_->Measure(viewport_);
    overlay_->Arrange(viewport);
}

void Context::Update(float dt) {
    Animator::Scope scope(animator_);
    ++frame_;
    dt = std::max(0.0f, dt);
    time_ += dt;
    backgroundList_.Reset(pixelScale_);
    foregroundList_.Reset(pixelScale_);
    FlushRemovals();
    frameRequested_ = false;  // widgets that still need frames ask again in OnUpdate

    UpdateRecursive(root_.get(), dt);
    UpdateRecursive(overlay_.get(), dt);
    animator_.Tick(dt);
    if (ownsGlobalAnimator_) Animator::Global().Tick(dt);

    UpdateTooltip(dt);  // before layout, so a newly shown tooltip is measured this frame
    LayoutAll();
    UpdateDropTarget();  // layout or animations may have moved the drop target
    // Layout or animations may have moved widgets under a still mouse.
    UpdateHover(false);
    UpdateCursor();
    FlushRemovals();
}

void Context::UpdateTooltip(float dt) {
    if (!tooltip_) return;
    Widget* src = nullptr;
    bool anyDown = false;
    for (bool d : buttons_) anyDown |= d;
    if (mouseInside_ && !capture_ && !anyDown) {
        src = TooltipSourceOf(hoverTarget_);
    }
    if (src != tooltipSource_) {
        tooltipSource_ = src;
        tooltipTimer_ = 0.0f;
        if (tooltip_->IsShown()) {
            tooltipWarmUntil_ = Time() + 0.6;
            tooltip_->Hide();
        }
    }
    if (!src || src == tooltipSuppressedFor_) {
        tooltip_->Hide();
        return;
    }
    if (tooltip_->IsShown()) {
        if (tooltip_->Text() != src->tooltip) tooltip_->Show(src->tooltip, tooltip_->layout.position);
        return;
    }
    float delay = Time() < tooltipWarmUntil_ ? 0.06f : theme_.tooltipDelay;
    tooltipTimer_ += dt;
    if (tooltipTimer_ >= delay) {
        tooltip_->Show(src->tooltip, mousePos_ + Vec2{10.0f, 20.0f});
        tooltip_->BringToFront();
    } else {
        ScheduleRedraw(delay - tooltipTimer_);
    }
}

void Context::PaintRecursive(DrawList& dl, Widget* w) {
    if (!w->visible || w->removed_ || w->opacity <= 0.001f) return;
    bool transformed = w->HasRenderTransform();
    if (transformed) dl.PushTransform(w->RenderTransform());

    bool culled = !dl.IsVisible(w->bounds_.Expanded(w->style.VisualExtent() + 1.0f));
    if (culled && w->clipChildren) {
        if (transformed) dl.PopTransform();
        return;
    }
    // Opacity: a widget with children fades as one composited group (offscreen layer), so its
    // overlapping parts do not show through each other; leaves multiply it into their primitives.
    bool fade = w->opacity < 0.999f;
    bool group = fade && w->groupOpacity && HasPaintedChildren(w) && !SubtreePaintsBackdrop(w);
    if (group) {
        LayerDesc layer;
        layer.opacity = w->opacity;
        layer.bounds = SubtreeVisualBounds(w);
        dl.PushLayer(layer);
        ++groupLayers_;
    } else if (fade) {
        dl.PushOpacity(w->opacity);
    }
    if (!culled) {
        w->OnPaint(dl);
        if (w->onPaint) w->onPaint(dl, w->bounds_);
    }
    if (!w->children_.empty()) {
        if (w->clipChildren) {
            if (w->style.radius.IsUniform()) dl.PushClipRect(w->ChildClipRect(), w->ChildClipRadius());
            else dl.PushClipCorners(w->ChildClipRect(), w->style.radius);
        }
        for (size_t i = 0; i < w->children_.size(); ++i) PaintRecursive(dl, w->children_[i].get());
        if (w->clipChildren) dl.PopClipRect();
    }
    if (!culled) w->OnPaintOverlay(dl);
    if (group) dl.PopLayer();
    else if (fade) dl.PopOpacity();
    if (transformed) dl.PopTransform();
}

const DrawList& Context::Render() {
    Animator::Scope scope(animator_);
    uiList_.Reset(pixelScale_);
    groupLayers_ = 0;
    PaintRecursive(uiList_, root_.get());
    PaintRecursive(uiList_, overlay_.get());
    if (drag_.active) PaintDragFeedback(uiList_);
    dirty_ = false;
    if (wakeAt_ >= 0.0 && (!platform_ || Time() >= wakeAt_)) wakeAt_ = -1.0;
    return uiList_;
}

} // namespace ideX::ui
