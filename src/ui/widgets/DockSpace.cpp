#include "ideX/ui/widgets/DockSpace.h"

#include "../Internal.h"
#include "ideX/ui/Context.h"

#include <algorithm>
#include <cmath>

namespace ideX::ui {

class DockSpace::Pane final : public Widget {
public:
    IDEX_WIDGET_TYPE(Pane, Widget)
    DockSpace* owner = nullptr;
    ~Pane() override {
        if (owner) owner->Forget(this);
    }
};

struct DockSpace::Node {
    std::unique_ptr<Node> first, second;
    std::vector<Widget*> tabs;
    Widget* active = nullptr;
    Rect bounds, handle;
    bool horizontal = true;
    float ratio = 0.5f;
    float header = 0;

    Node* Find(const Widget* panel) {
        if (!first) return std::find(tabs.begin(), tabs.end(), panel) != tabs.end() ? this : nullptr;
        if (auto* found = first->Find(panel)) return found;
        return second->Find(panel);
    }

    Node* At(Vec2 p) {
        if (!bounds.Contains(p)) return nullptr;
        if (!first || handle.Contains(p)) return this;
        return (horizontal ? p.x < handle.x : p.y < handle.y) ? first->At(p) : second->At(p);
    }

    Rect Tab(size_t i) const {
        const float width = bounds.w / float(tabs.size());
        return {bounds.x + float(i) * width, bounds.y, width, header};
    }

    void Select(Widget* panel) {
        active = panel;
        for (auto* tab : tabs) tab->visible = tab == active;
    }

    bool Erase(Widget* panel) {
        if (!first) {
            if (!std::erase(tabs, panel)) return false;
            if (panel == active) Select(tabs.empty() ? nullptr : tabs.front());
            return true;
        }
        if (!first->Erase(panel) && !second->Erase(panel)) return false;
        // Collapse an empty leaf. Move the surviving subtree out before replacing this node.
        if (!first->first && first->tabs.empty()) {
            auto survivor = std::move(second);
            *this = std::move(*survivor);
        } else if (!second->first && second->tabs.empty()) {
            auto survivor = std::move(first);
            *this = std::move(*survivor);
        }
        return true;
    }

    void Arrange(Rect r, float bar) {
        bounds = r;
        if (!first) {
            header = std::min(bar, r.h);
            if (active) {
                Rect body{r.x, r.y + header, r.w, r.h - header};
                active->Measure(body.Size());
                active->Arrange(body);
            }
            return;
        }
        const float extent = horizontal ? r.w : r.h;
        const float grip = std::min(6.0f, extent);
        const float room = extent - grip;
        const float minimum = std::min(64.0f, room * 0.5f);
        const float a = std::clamp(room * ratio, minimum, room - minimum);
        if (horizontal) {
            handle = {r.x + a, r.y, grip, r.h};
            first->Arrange({r.x, r.y, a, r.h}, bar);
            second->Arrange({handle.Right(), r.y, room - a, r.h}, bar);
        } else {
            handle = {r.x, r.y + a, r.w, grip};
            first->Arrange({r.x, r.y, r.w, a}, bar);
            second->Arrange({r.x, handle.Bottom(), r.w, room - a}, bar);
        }
    }

    void Paint(DrawList& dl, const Theme& t, const Node* resizing) const {
        if (first) {
            first->Paint(dl, t, resizing);
            second->Paint(dl, t, resizing);
            dl.FillRect(handle, this == resizing ? t.accent : t.border, CornerRadii(2));
            return;
        }
        if (bounds.IsEmpty()) return;
        for (size_t i = 0; i < tabs.size(); ++i) {
            const Rect r = Tab(i);
            const bool selected = tabs[i] == active;
            dl.FillRect(r, selected ? t.surfaceRaised : t.control);
            if (selected) dl.FillRect({r.x, r.y, r.w, std::min(2.0f, r.h)}, t.accent);
            if (r.w > 16)
                DrawTextIn(dl, t.Font(), t.fontSize, r.Inset(EdgeInsets(8, 0)), tabs[i]->accessibleName,
                           selected ? t.text : t.textMuted, TextAlign::Center, TextVAlign::Center, false, true);
        }
    }
};

DockSpace::DockSpace() : root_(std::make_unique<Node>()) {
    focusable = true;
    clipChildren = true;
}

DockSpace::~DockSpace() {
    // Widget destroys the children after this class's members have gone away.
    for (const auto& child : Children())
        if (auto* pane = WidgetCast<Pane>(child.get())) pane->owner = nullptr;
}

Widget* DockSpace::AddPanel(std::string title) {
    auto* panel = AddInternal<Pane>();
    panel->owner = this;
    panel->accessibleName = std::move(title);
    panel->clipChildren = true;
    panel->layout.Column().Gap(6);
    Node* leaf = root_.get();
    while (leaf->first) leaf = leaf->first.get();
    leaf->tabs.push_back(panel);
    leaf->Select(leaf->active ? leaf->active : panel);
    Invalidate();
    return panel;
}

void DockSpace::Forget(Widget* panel) {
    Cancel();
    root_->Erase(panel);
    Invalidate();
}

bool DockSpace::Activate(Widget* panel) {
    auto* group = root_->Find(panel);
    if (!group || panel->IsRemoved()) return false;
    auto* old = group->active;
    group->Select(panel);
    if (old && old != panel && GetContext()) {
        auto* focused = GetContext()->Focused();
        if (old == focused || old->IsAncestorOf(focused)) Focus();
    }
    Invalidate();
    return true;
}

bool DockSpace::Dock(Widget* panel, Widget* target, Side side, float fraction) {
    auto* source = root_->Find(panel);
    auto* destination = root_->Find(target);
    if (!source || !destination || panel == target || panel->IsRemoved() || target->IsRemoved() ||
        !std::isfinite(fraction)) return false;
    Cancel();
    if (source == destination && side == Side::Center) return Activate(panel);
    root_->Erase(panel);
    destination = root_->Find(target);  // removing an empty group may have collapsed its parent
    if (side == Side::Center) {
        destination->tabs.push_back(panel);
        return Activate(panel);
    }
    auto existing = std::make_unique<Node>(std::move(*destination));
    auto incoming = std::make_unique<Node>();
    incoming->tabs.push_back(panel);
    incoming->Select(panel);
    const bool before = side == Side::Left || side == Side::Top;
    fraction = std::clamp(fraction, 0.05f, 0.95f);
    *destination = Node{};
    destination->horizontal = side == Side::Left || side == Side::Right;
    destination->ratio = before ? fraction : 1.0f - fraction;
    destination->first = before ? std::move(incoming) : std::move(existing);
    destination->second = before ? std::move(existing) : std::move(incoming);
    Invalidate();
    return true;
}

Rect DockSpace::TabRect(const Widget* panel) const {
    auto* node = root_->Find(panel);
    if (!node) return {};
    return node->Tab(size_t(std::find(node->tabs.begin(), node->tabs.end(), panel) - node->tabs.begin()));
}

Vec2 DockSpace::OnMeasure(Vec2 available) {
    return {std::isfinite(available.x) ? available.x : 480.0f, std::isfinite(available.y) ? available.y : 300.0f};
}

void DockSpace::OnArrange(const Rect& content) {
    root_->Arrange({content.x, content.y, std::max(0.0f, content.w), std::max(0.0f, content.h)}, GetTheme().controlHeight);
}

void DockSpace::OnPaint(DrawList& dl) {
    Widget::OnPaint(dl);
    root_->Paint(dl, GetTheme(), divider_);
}

Widget* DockSpace::DropTarget(Vec2 p, Side& side, Rect& preview) const {
    Node* leaf = root_->At(p);
    if (!leaf || leaf->first || !leaf->active) return nullptr;
    Widget* target = leaf->active;
    if (target == pressedTab_) {
        if (leaf->tabs.size() == 1) return nullptr;
        target = leaf->tabs[0] == pressedTab_ ? leaf->tabs[1] : leaf->tabs[0];
    }
    preview = leaf->bounds;
    side = Side::Center;
    const float x = (p.x - preview.x) / preview.w;
    const float y = (p.y - preview.y) / preview.h;
    const float dx = std::min(x, 1 - x), dy = std::min(y, 1 - y);
    if (dx < 0.25f && dx < dy) {
        side = x < 0.5f ? Side::Left : Side::Right;
        preview.w *= 0.5f;
        if (side == Side::Right) preview.x += preview.w;
    } else if (dy < 0.25f) {
        side = y < 0.5f ? Side::Top : Side::Bottom;
        preview.h *= 0.5f;
        if (side == Side::Bottom) preview.y += preview.h;
    }
    return target;
}

void DockSpace::OnPaintOverlay(DrawList& dl) {
    if (!dragging_) return;
    Side side;
    Rect preview;
    if (!DropTarget(pointer_, side, preview)) return;
    const Theme& t = GetTheme();
    dl.FillRect(preview, t.accent.WithAlpha(0.20f), CornerRadii(t.radius));
    dl.StrokeRect(preview, t.accent, 2, CornerRadii(t.radius));
}

void DockSpace::Cancel() {
    pressedTab_ = nullptr;
    divider_ = nullptr;
    dragging_ = false;
    cursor = Cursor::Arrow;
    Invalidate();
}

void DockSpace::OnUpdate(float) {
    if ((pressedTab_ || divider_) && GetContext() && GetContext()->MouseCapture() != this) Cancel();
}

bool DockSpace::OnMouseDown(const MouseEvent& e) {
    if (e.button != MouseButton::Left) return false;
    Cancel();
    auto* node = root_->At(e.pos);
    if (!node) return false;
    start_ = pointer_ = e.pos;
    if (node->first) {
        divider_ = node;
        startRatio_ = node->ratio;
        if (e.clickCount == 2) node->ratio = 0.5f;
        return true;
    }
    for (size_t i = 0; i < node->tabs.size(); ++i) {
        if (node->Tab(i).Contains(e.pos)) {
            pressedTab_ = node->tabs[i];
            Focus();
            return Activate(pressedTab_);
        }
    }
    return false;
}

bool DockSpace::OnMouseMove(const MouseEvent& e) {
    pointer_ = e.pos;
    if (divider_) {
        const auto& r = divider_->bounds;
        const bool h = divider_->horizontal;
        const float span = h ? r.w - divider_->handle.w : r.h - divider_->handle.h;
        const Vec2 delta = pointer_ - start_;
        if (span > 0) divider_->ratio = std::clamp(startRatio_ + (h ? delta.x : delta.y) / span, 0.05f, 0.95f);
        Invalidate();
        return true;
    }
    if (pressedTab_) {
        if (Vec2::Distance(pointer_, start_) >= GetTheme().dragThreshold) dragging_ = true;
        cursor = dragging_ ? Cursor::ResizeAll : Cursor::Hand;
        Invalidate();
        return true;
    }
    const auto* node = root_->At(e.pos);
    cursor = Cursor::Arrow;
    if (node && node->first) cursor = node->horizontal ? Cursor::ResizeEW : Cursor::ResizeNS;
    else if (node && e.pos.y < node->bounds.y + node->header) cursor = Cursor::Hand;
    return false;
}

bool DockSpace::OnMouseUp(const MouseEvent& e) {
    if (e.button != MouseButton::Left || (!pressedTab_ && !divider_)) return false;
    if (dragging_) {
        Side side;
        Rect preview;
        if (auto* target = DropTarget(e.pos, side, preview)) Dock(pressedTab_, target, side);
    }
    Cancel();
    return true;
}

bool DockSpace::OnKeyDown(const KeyEvent& e) {
    if (e.key != Key::Escape || (!pressedTab_ && !divider_)) return false;
    if (divider_) divider_->ratio = startRatio_;
    Cancel();
    return true;
}

} // namespace ideX::ui
