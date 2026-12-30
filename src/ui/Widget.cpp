#include "ideX/ui/Widget.h"

#include "ideX/ui/Context.h"

#include "Internal.h"

#include <algorithm>
#include <cmath>
#include <deque>

namespace ideX::ui {

// ===========================================================================
// AnimationList
// ===========================================================================
void AnimationList::StopAll() {
    for (Item& it : items_) it.anim->Stop();
}

bool AnimationList::AnyActive() const {
    for (const Item& it : items_)
        if (it.anim->IsActive()) return true;
    return false;
}

void AnimationList::Collect() {
    if (items_.empty()) return;
    std::erase_if(items_, [](const Item& it) { return !it.keep && !it.anim->IsActive(); });
}

// ===========================================================================
// Widget: tree
// ===========================================================================
Widget::Widget() = default;

Widget::~Widget() {
    // Children go first, while this widget is still fully alive.
    while (!children_.empty()) {
        std::unique_ptr<Widget> last = std::move(children_.back());
        children_.pop_back();
        last.reset();
    }
    animations.Clear();
    if (context_) context_->WidgetDestroyed(this);
}

Widget* Widget::AddChild(std::unique_ptr<Widget> child, int index) {
    return ChildHost()->AddChildDirect(std::move(child), index);
}

Widget* Widget::AddChildDirect(std::unique_ptr<Widget> child, int index) {
    if (!child) return nullptr;
    Widget* raw = child.get();
    raw->parent_ = this;
    raw->removed_ = false;
    if (index < 0 || size_t(index) >= children_.size())
        children_.push_back(std::move(child));
    else
        children_.insert(children_.begin() + index, std::move(child));
    if (context_) {
        raw->SetContextRecursive(context_);
        context_->Invalidate();
    }
    return raw;
}

void Widget::SetContextRecursive(Context* ctx) {
    context_ = ctx;
    for (auto& c : children_) c->SetContextRecursive(ctx);
    if (ctx) OnAttached();
}

void Widget::Remove() {
    if (removed_ || !parent_) return;
    removed_ = true;
    if (context_) {
        context_->QueueRemoval(this);
    } else {
        parent_->DestroyRemovedChildren();
    }
}

void Widget::ClearChildren() {
    Widget* host = ChildHost();
    // Snapshot: with no context, Remove() destroys immediately and edits the vector.
    std::vector<Widget*> list;
    list.reserve(host->children_.size());
    for (auto& c : host->children_) list.push_back(c.get());
    for (Widget* c : list) c->Remove();
}

void Widget::DestroyRemovedChildren() {
    std::vector<std::unique_ptr<Widget>> dead;
    for (auto& c : children_)
        if (c && c->removed_) dead.push_back(std::move(c));
    if (dead.empty()) return;
    std::erase_if(children_, [](const std::unique_ptr<Widget>& c) { return !c; });
    for (auto& d : dead) {
        if (d->context_) d->OnDetached();
        d.reset();
    }
}

int Widget::IndexInParent() const {
    if (!parent_) return -1;
    for (size_t i = 0; i < parent_->children_.size(); ++i)
        if (parent_->children_[i].get() == this) return int(i);
    return -1;
}

bool Widget::IsAncestorOf(const Widget* w) const {
    for (const Widget* p = w ? w->parent_ : nullptr; p; p = p->parent_)
        if (p == this) return true;
    return false;
}

Widget* Widget::FindById(std::string_view wantedId) {
    if (id == wantedId) return this;
    for (auto& c : children_)
        if (Widget* f = c->FindById(wantedId)) return f;
    return nullptr;
}

void Widget::BringToFront() {
    if (!parent_) return;
    auto& v = parent_->children_;
    int i = IndexInParent();
    if (i < 0 || size_t(i) + 1 == v.size()) return;
    std::rotate(v.begin() + i, v.begin() + i + 1, v.end());
    Invalidate();
}

void Widget::SendToBack() {
    if (!parent_) return;
    auto& v = parent_->children_;
    int i = IndexInParent();
    if (i <= 0) return;
    std::rotate(v.begin(), v.begin() + i, v.begin() + i + 1);
    Invalidate();
}

// ===========================================================================
// Widget: state
// ===========================================================================
bool Widget::IsFocusVisible() const { return focused_ && context_ && context_->IsFocusVisible(); }

bool Widget::IsEnabled() const {
    for (const Widget* w = this; w; w = w->parent_)
        if (!w->enabled) return false;
    return true;
}

bool Widget::IsVisibleInTree() const {
    for (const Widget* w = this; w; w = w->parent_)
        if (!w->visible || w->removed_) return false;
    return true;
}

void Widget::Focus() {
    if (context_) context_->SetFocus(this, false);
}

void Widget::Invalidate() {
    if (context_) context_->Invalidate();
}

void Widget::RequestFrame() {
    if (context_) context_->RequestFrame();
}

const Theme& Widget::GetTheme() const {
    if (context_) return context_->GetTheme();
    static const Theme fallback = Theme::Dark();
    return fallback;
}

Transform2D Widget::RenderTransform() const {
    if (!HasRenderTransform()) return {};
    Vec2 pivot = bounds_.Pos() + bounds_.Size() * transformOrigin;
    return Transform2D::Translation(renderOffset) * Transform2D::Around(pivot, Transform2D::Scale(renderScale));
}

Transform2D Widget::LocalToScreen() const {
    Transform2D t;
    for (const Widget* w = this; w; w = w->parent_)
        if (w->HasRenderTransform()) t = w->RenderTransform() * t;
    return t;
}

// ===========================================================================
// Widget: default hooks
// ===========================================================================
void Widget::OnPaint(DrawList& dl) {
    if (!style.IsEmpty()) DrawBox(dl, bounds_, style);
}

bool Widget::OnMouseDown(const MouseEvent& e) {
    // Clickable widgets claim the press so that OnClick fires on release.
    return e.button == MouseButton::Left && static_cast<bool>(onClick);
}

void Widget::OnClick(const MouseEvent&) {
    if (onClick) onClick();
}

bool Widget::OnDragStart(DragData& data) { return onDragStart && onDragStart(data); }

void Widget::OnDragEnd(const DragData& data, DropEffect effect) {
    if (onDragEnd) onDragEnd(data, effect);
}

DropEffect Widget::OnDragOver(const DragEvent& e) { return onDragOver ? onDragOver(e) : DropEffect::None; }

bool Widget::OnDrop(const DragEvent& e) {
    if (!onDrop) return false;
    onDrop(e);
    return true;
}

bool Widget::OnKeyDown(const KeyEvent& e) {
    if (onClick && focused_ && (e.key == Key::Enter || e.key == Key::Space) && !e.repeat) {
        onClick();
        return true;
    }
    return false;
}

// ===========================================================================
// Accessibility defaults
// ===========================================================================
AccessibleRole Widget::GetAccessibleRole() const {
    if (focusable && onClick) return AccessibleRole::Button;
    if (!accessibleName.empty()) return AccessibleRole::Group;
    return AccessibleRole::None;
}

std::string Widget::GetAccessibleName() const { return accessibleName.empty() ? tooltip : accessibleName; }

bool Widget::AccessibleInvoke() {
    if (!onClick && GetAccessibleRole() != AccessibleRole::Button) return false;
    MouseEvent e;
    e.pos = bounds_.Center();
    OnClick(e);
    return true;
}

// ===========================================================================
// Layout
// ===========================================================================
namespace {

bool IsFinite(float v) { return v < kInfinity && v > -kInfinity; }

// Resolves a fixed length (Px / Percent of the available space). Auto and Fill are
// content-sized during measuring; the parent stretches or distributes them on arrange.
bool ResolveFixed(const Length& len, float available, float& out) {
    switch (len.unit) {
    case Length::Unit::Px: out = len.value; return true;
    case Length::Unit::Percent:
        if (!IsFinite(available)) return false;
        out = available * len.value * 0.01f;
        return true;
    default: return false;
    }
}

float ClampF(float v, float lo, float hi) { return std::max(lo, std::min(v, hi)); }

u64 g_layoutPass = 1;

// Flow item scratch data (kept in a reused buffer to avoid per-frame allocations).
struct FlowItem {
    Widget* w;
    float main, cross;
    float marginMainBefore, marginMainAfter, marginCrossBefore, marginCrossAfter;
    float weight;  // > 0 for Fill on the main axis
    bool stretch;
    bool mainFixed;
};
// A deque keeps references to inner buffers stable while nested layouts grow the pool.
thread_local std::deque<std::vector<FlowItem>> t_flowPool;
thread_local size_t t_flowDepth = 0;

struct FlowScratch {
    std::vector<FlowItem>& items;
    FlowScratch() : items(Acquire()) { items.clear(); }
    ~FlowScratch() { --t_flowDepth; }
    static std::vector<FlowItem>& Acquire() {
        if (t_flowPool.size() <= t_flowDepth) t_flowPool.resize(t_flowDepth + 1);
        return t_flowPool[t_flowDepth++];
    }
};

bool InFlow(const Widget* w, const Widget* parent) {
    return w->visible && !w->IsRemoved() && !w->layout.floating && parent->layout.mode != LayoutMode::Absolute;
}

} // namespace

// Exposed for Context: a new layout pass invalidates measure caches.
void BeginLayoutPass() { ++g_layoutPass; }

Vec2 Widget::Measure(Vec2 available) {
    const Layout& L = layout;
    available.x = std::max(0.0f, available.x);
    available.y = std::max(0.0f, available.y);
    // Parents often measure the same child twice with the same constraints in one pass.
    if (measurePass_ == g_layoutPass && measureAvail_ == available) return desired_;
    measurePass_ = g_layoutPass;
    measureAvail_ = available;
    float w = 0.0f, h = 0.0f;
    bool fixedW = ResolveFixed(L.width, available.x, w);
    bool fixedH = ResolveFixed(L.height, available.y, h);

    Vec2 contentAvail;
    contentAvail.x = (fixedW ? w : std::min(available.x, L.maxWidth)) - L.padding.HorizontalSum();
    contentAvail.y = (fixedH ? h : std::min(available.y, L.maxHeight)) - L.padding.VerticalSum();
    contentAvail = Vec2::Max(contentAvail, Vec2{0.0f, 0.0f});

    Vec2 content = OnMeasure(contentAvail);
    if (!fixedW) w = content.x + L.padding.HorizontalSum();
    if (!fixedH) h = content.y + L.padding.VerticalSum();
    desired_ = {ClampF(w, L.minWidth, L.maxWidth), ClampF(h, L.minHeight, L.maxHeight)};
    return desired_;
}

void Widget::Arrange(const Rect& rect) {
    bounds_ = rect;
    OnArrange(ContentRect());
}

Vec2 Widget::OnMeasure(Vec2 available) { return MeasureChildren(available); }

void Widget::OnArrange(const Rect& content) { ArrangeChildren(content); }

Vec2 Widget::MeasureChildren(Vec2 available) {
    switch (layout.mode) {
    case LayoutMode::Row: return MeasureFlow(available, true);
    case LayoutMode::Column: return MeasureFlow(available, false);
    case LayoutMode::Stack:
    case LayoutMode::Absolute: {
        Vec2 size;
        bool absolute = layout.mode == LayoutMode::Absolute;
        for (auto& cp : children_) {
            Widget* c = cp.get();
            if (!c->visible || c->removed_) continue;
            const EdgeInsets& m = c->layout.margin;
            Vec2 s = c->Measure(available - m.Sum());
            bool floating = absolute || c->layout.floating;
            Vec2 extent = s + m.Sum() + (floating ? c->layout.position : Vec2{});
            if (floating && !absolute) continue;  // out of flow in a Stack
            size = Vec2::Max(size, extent);
        }
        return size;
    }
    }
    return {};
}

Vec2 Widget::MeasureFlow(Vec2 available, bool row) {
    float sumMain = 0.0f, maxCross = 0.0f;
    int count = 0;
    for (auto& cp : children_) {
        Widget* c = cp.get();
        if (!c->visible || c->removed_) continue;
        const EdgeInsets& m = c->layout.margin;
        Vec2 s = c->Measure(available - m.Sum());
        if (c->layout.floating) continue;
        float mainSize = row ? s.x + m.HorizontalSum() : s.y + m.VerticalSum();
        float crossSize = row ? s.y + m.VerticalSum() : s.x + m.HorizontalSum();
        sumMain += mainSize;
        maxCross = std::max(maxCross, crossSize);
        ++count;
    }
    if (count > 1) sumMain += layout.gap * float(count - 1);
    return row ? Vec2{sumMain, maxCross} : Vec2{maxCross, sumMain};
}

void Widget::ArrangeChildren(const Rect& content) {
    switch (layout.mode) {
    case LayoutMode::Row: ArrangeFlow(content, true); break;
    case LayoutMode::Column: ArrangeFlow(content, false); break;
    case LayoutMode::Stack:
        for (auto& cp : children_) {
            Widget* c = cp.get();
            if (!c->visible || c->removed_ || c->layout.floating) continue;
            Vec2 s = c->Measure(content.Size() - c->layout.margin.Sum());
            c->Arrange(PlaceChild(c, content, s, layout.align));
        }
        break;
    case LayoutMode::Absolute: break;
    }
    // Floating children (and every child of an Absolute container).
    for (auto& cp : children_) {
        Widget* c = cp.get();
        if (!c->visible || c->removed_) continue;
        if (!(c->layout.floating || layout.mode == LayoutMode::Absolute)) continue;
        const EdgeInsets& m = c->layout.margin;
        Vec2 s = c->Measure(content.Size() - m.Sum());
        if (c->layout.width.IsFill()) s.x = ClampF(content.w - m.HorizontalSum() - c->layout.position.x, c->layout.minWidth, c->layout.maxWidth);
        if (c->layout.height.IsFill()) s.y = ClampF(content.h - m.VerticalSum() - c->layout.position.y, c->layout.minHeight, c->layout.maxHeight);
        c->Arrange({content.Pos() + c->layout.position + Vec2{m.left, m.top}, s});
    }
}

// Places a child inside `area` on both axes according to alignment (Stack mode).
Rect Widget::PlaceChild(Widget* c, const Rect& area, Vec2 size, Align defaultAlign) {
    const Layout& L = c->layout;
    Align a = defaultAlign;
    switch (L.alignSelf) {
    case AlignSelf::Start: a = Align::Start; break;
    case AlignSelf::Center: a = Align::Center; break;
    case AlignSelf::End: a = Align::End; break;
    case AlignSelf::Stretch: a = Align::Stretch; break;
    case AlignSelf::Auto: break;
    }
    Rect inner = area.Inset(L.margin);
    auto axis = [&](float start, float avail, float s, const Length& len, float mn, float mx, float& outPos, float& outSize) {
        bool stretch = len.IsFill() || (len.IsAuto() && a == Align::Stretch);
        outSize = stretch ? ClampF(avail, mn, mx) : s;
        float free = avail - outSize;
        switch (a) {
        case Align::Center: outPos = start + free * 0.5f; break;
        case Align::End: outPos = start + free; break;
        default: outPos = start; break;
        }
    };
    Rect r;
    axis(inner.x, inner.w, size.x, L.width, L.minWidth, L.maxWidth, r.x, r.w);
    axis(inner.y, inner.h, size.y, L.height, L.minHeight, L.maxHeight, r.y, r.h);
    return r;
}

void Widget::ArrangeFlow(const Rect& content, bool row) {
    FlowScratch scratch;
    std::vector<FlowItem>& items = scratch.items;
    const float contentMain = row ? content.w : content.h;
    const float contentCross = row ? content.h : content.w;

    // Pass 1: cross sizes for stretched items, main-axis basis for everyone.
    for (auto& cp : children_) {
        Widget* c = cp.get();
        if (!InFlow(c, this)) continue;
        const Layout& L = c->layout;
        FlowItem it{};
        it.w = c;
        it.marginMainBefore = row ? L.margin.left : L.margin.top;
        it.marginMainAfter = row ? L.margin.right : L.margin.bottom;
        it.marginCrossBefore = row ? L.margin.top : L.margin.left;
        it.marginCrossAfter = row ? L.margin.bottom : L.margin.right;
        const Length& mainLen = row ? L.width : L.height;
        const Length& crossLen = row ? L.height : L.width;
        Align a = layout.align;
        switch (L.alignSelf) {
        case AlignSelf::Start: a = Align::Start; break;
        case AlignSelf::Center: a = Align::Center; break;
        case AlignSelf::End: a = Align::End; break;
        case AlignSelf::Stretch: a = Align::Stretch; break;
        case AlignSelf::Auto: break;
        }
        it.stretch = crossLen.IsFill() || (crossLen.IsAuto() && a == Align::Stretch);
        float crossAvail = std::max(0.0f, contentCross - it.marginCrossBefore - it.marginCrossAfter);
        float mainAvail = std::max(0.0f, contentMain - it.marginMainBefore - it.marginMainAfter);
        float crossMin = row ? L.minHeight : L.minWidth, crossMax = row ? L.maxHeight : L.maxWidth;
        if (it.stretch) it.cross = ClampF(crossAvail, crossMin, crossMax);
        float availCross = it.stretch ? it.cross : crossAvail;
        Vec2 s = c->Measure(row ? Vec2{mainAvail, availCross} : Vec2{availCross, mainAvail});
        it.main = row ? s.x : s.y;
        if (!it.stretch) it.cross = row ? s.y : s.x;
        it.weight = (mainLen.IsFill() && IsFinite(contentMain)) ? std::max(0.0f, mainLen.value) : 0.0f;
        it.mainFixed = it.weight <= 0.0f;
        items.push_back(it);
    }
    if (items.empty()) return;

    // Pass 2: distribute the free space among Fill items (star sizing with min/max).
    const float gaps = layout.gap * float(items.size() - 1);
    for (int iteration = 0; iteration < 3; ++iteration) {
        float used = gaps, weights = 0.0f;
        for (const FlowItem& it : items) {
            used += it.marginMainBefore + it.marginMainAfter;
            if (it.mainFixed) used += it.main;
            else weights += it.weight;
        }
        if (weights <= 0.0f) break;
        float free = std::max(0.0f, contentMain - used);
        bool clamped = false;
        for (FlowItem& it : items) {
            if (it.mainFixed) continue;
            const Layout& L = it.w->layout;
            float mn = row ? L.minWidth : L.minHeight, mx = row ? L.maxWidth : L.maxHeight;
            float s = free * it.weight / weights;
            float cs = ClampF(s, mn, mx);
            it.main = cs;
            if (cs != s) {
                it.mainFixed = true;  // frozen at its limit, redistribute the rest
                clamped = true;
            }
        }
        if (!clamped) break;
    }

    // Pass 3: non-stretched items whose main size changed get their cross size re-measured
    // (wrapping text gets taller when it gets narrower).
    float total = gaps;
    for (FlowItem& it : items) {
        if (it.weight > 0.0f && !it.stretch) {
            float crossAvail = std::max(0.0f, contentCross - it.marginCrossBefore - it.marginCrossAfter);
            Vec2 s = it.w->Measure(row ? Vec2{it.main, crossAvail} : Vec2{crossAvail, it.main});
            it.cross = row ? s.y : s.x;
        }
        total += it.main + it.marginMainBefore + it.marginMainAfter;
    }

    // Justify along the main axis.
    float free = IsFinite(contentMain) ? contentMain - total : 0.0f;
    float pen = 0.0f, between = layout.gap;
    if (free > 0.0f) {
        size_t n = items.size();
        switch (layout.justify) {
        case Justify::Start: break;
        case Justify::Center: pen = free * 0.5f; break;
        case Justify::End: pen = free; break;
        case Justify::SpaceBetween:
            if (n > 1) between += free / float(n - 1);
            else pen = 0.0f;
            break;
        case Justify::SpaceAround:
            between += free / float(n);
            pen = free / float(n) * 0.5f;
            break;
        case Justify::SpaceEvenly:
            between += free / float(n + 1);
            pen = free / float(n + 1);
            break;
        }
    }

    const float mainStart = row ? content.x : content.y;
    const float crossStart = row ? content.y : content.x;
    for (const FlowItem& it : items) {
        const Layout& L = it.w->layout;
        Align a = layout.align;
        switch (L.alignSelf) {
        case AlignSelf::Start: a = Align::Start; break;
        case AlignSelf::Center: a = Align::Center; break;
        case AlignSelf::End: a = Align::End; break;
        case AlignSelf::Stretch: a = Align::Stretch; break;
        case AlignSelf::Auto: break;
        }
        float crossSpace = contentCross - it.marginCrossBefore - it.marginCrossAfter;
        float crossPos = crossStart + it.marginCrossBefore;
        if (!it.stretch && IsFinite(crossSpace)) {
            if (a == Align::Center) crossPos += (crossSpace - it.cross) * 0.5f;
            else if (a == Align::End) crossPos += crossSpace - it.cross;
        }
        pen += it.marginMainBefore;
        float mainPos = mainStart + pen;
        Rect r = row ? Rect{mainPos, crossPos, it.main, it.cross} : Rect{crossPos, mainPos, it.cross, it.main};
        it.w->Arrange(r);
        pen += it.main + it.marginMainAfter + between;
    }
}

} // namespace ideX::ui
