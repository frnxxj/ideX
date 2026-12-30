#include "ideX/ui/widgets/TreeView.h"

#include "../Internal.h"
#include "ideX/ui/Context.h"

#include <algorithm>

namespace ideX::ui {
namespace {
constexpr float kTreeChevronW = 16.0f;

bool TreeContains(const TreeNode* root, const TreeNode* n) {
    for (const auto& c : root->Children())
        if (c.get() == n || TreeContains(c.get(), n)) return true;
    return false;
}
} // namespace

TreeNode* TreeNode::Add(std::string childText) {
    auto n = std::make_unique<TreeNode>(std::move(childText));
    n->parent_ = this;
    n->owner_ = owner_;
    children_.push_back(std::move(n));
    if (owner_) owner_->StructureChanged();
    return children_.back().get();
}

void TreeNode::Clear() {
    if (children_.empty()) return;
    if (owner_) {
        if (owner_->selectedNode_ && TreeContains(this, owner_->selectedNode_)) {
            owner_->selectedNode_ = nullptr;
            owner_->selected_ = -1;
        }
        owner_->StructureChanged();
    }
    children_.clear();
}

int TreeNode::Depth() const {
    int d = -1;  // the invisible root has depth -1
    for (const TreeNode* p = parent_; p; p = p->parent_) ++d;
    return d;
}

TreeView::TreeView() { root_.owner_ = this; }
TreeView::~TreeView() = default;

void TreeView::StructureChanged() {
    if (!rowsDirty_) Invalidate();
    rowsDirty_ = selectionDirty_ = true;
}

void TreeView::FlattenNode(const TreeNode* n) const {
    for (auto& c : n->children_) {
        rows_.push_back(c.get());
        if (c->expanded_) FlattenNode(c.get());
    }
}

void TreeView::EnsureRows() const {
    if (!rowsDirty_) return;
    rows_.clear();
    FlattenNode(&root_);
    rowsDirty_ = false;
}

void TreeView::Flatten() {
    EnsureRows();
    if (!selectionDirty_) return;
    selectionDirty_ = false;
    auto it = selectedNode_ ? std::find(rows_.begin(), rows_.end(), selectedNode_) : rows_.end();
    selected_ = it == rows_.end() ? -1 : int(it - rows_.begin());
}

int TreeView::RowOf(const TreeNode* node) {
    Flatten();
    auto it = std::find(rows_.begin(), rows_.end(), node);
    return it == rows_.end() ? -1 : int(it - rows_.begin());
}

TreeNode* TreeView::NodeAt(size_t row) {
    Flatten();
    return row < rows_.size() ? rows_[row] : nullptr;
}

void TreeView::SetExpanded(TreeNode* node, bool expanded) {
    if (!node || node == &root_ || node->expanded_ == expanded) return;
    StructureChanged();
    node->expanded_ = expanded;
    const Theme& t = GetTheme();
    node->chevron_.Set(expanded ? 1.0f : 0.0f, t.springBouncy);
    if (expanded) {
        node->reveal_.Snap(0.0f);
        node->reveal_.Set(1.0f, Transition(t.duration, Easing::OutCubic()));
    } else if (selectedNode_ && TreeContains(node, selectedNode_)) {
        selectedNode_ = node;  // the selection was hidden: move it to the collapsed node
        if (onNodeSelect) onNodeSelect(node);
    }
    Flatten();
    Invalidate();
    if (onExpand) onExpand(node, expanded);
}

void TreeView::ExpandAll(bool expanded) {
    auto walk = [&](auto&& self, TreeNode* n) -> void {
        for (auto& c : n->children_) {
            if (c->HasChildren()) {
                c->expanded_ = expanded;
                c->chevron_.Snap(expanded ? 1.0f : 0.0f);
            }
            self(self, c.get());
        }
    };
    walk(walk, &root_);
    TreeNode* previous = selectedNode_;
    if (!expanded)
        while (selectedNode_ && selectedNode_->parent_ && selectedNode_->parent_ != &root_)
            selectedNode_ = selectedNode_->parent_;
    StructureChanged();
    Flatten();
    Invalidate();
    if (previous != selectedNode_ && onNodeSelect) onNodeSelect(selectedNode_);
}

void TreeView::SelectNode(TreeNode* node, bool notify) {
    // Make it visible first.
    for (TreeNode* p = node ? node->parent_ : nullptr; p && p != &root_; p = p->parent_)
        if (!p->expanded_) SetExpanded(p, true);
    selectedNode_ = node;
    int row = RowOf(node);
    selected_ = -2;  // force VirtualList to re-apply (scroll into view, move the highlight)
    SetSelected(row, false);
    if (notify && onNodeSelect) onNodeSelect(selectedNode_);
}

Rect TreeView::ChevronRect(size_t row) const {
    Rect r = RowRect(row);
    float x = r.x + 6.0f + float(rows_[row]->Depth()) * indent;
    return {x, r.y, kTreeChevronW, r.h};
}

std::string TreeView::RowText(size_t row) const {
    EnsureRows();
    return row < rows_.size() ? rows_[row]->text : std::string();
}

void TreeView::PaintRow(DrawList& dl, size_t row, const Rect& r, const RowState& s) {
    const Theme& t = GetTheme();
    TreeNode* n = rows_[row];
    float reveal = n->parent_ ? Saturate(n->parent_->reveal_.Value()) : 1.0f;
    bool fade = reveal < 0.999f;
    if (fade) dl.PushOpacity(reveal);
    Rect chev = ChevronRect(row);
    // Indentation guides.
    const int depth = n->Depth();
    for (int d = 0; d < depth; ++d) {
        float gx = r.x + 6.0f + float(d) * indent + kTreeChevronW * 0.5f;
        dl.FillRect({gx, r.y, 1.0f, r.h}, t.border.MultiplyAlpha(0.7f));
    }
    if (n->HasChildren()) {
        Vec2 c = chev.Center();
        float angle = n->chevron_.Value() * kPi * 0.5f;
        dl.PushTransform(Transform2D::Around(c, Transform2D::Rotation(angle)));
        const Vec2 pts[] = {c + Vec2{-2.0f, -4.0f}, c + Vec2{2.0f, 0.0f}, c + Vec2{-2.0f, 4.0f}};
        dl.Polyline(pts, s.selected ? t.text : t.textMuted, StrokeStyle(1.6f, LineCap::Round, LineJoin::Round));
        dl.PopTransform();
    }
    float x = chev.Right() + 4.0f;
    const FontPtr& font = t.Font();
    if (!n->icon.empty()) {
        Vec2 is = MeasureText(font, t.fontSize, n->icon);
        DrawTextIn(dl, font, t.fontSize, {x, r.y, is.x, r.h}, n->icon, t.accent.MultiplyAlpha(0.9f));
        x += is.x + 6.0f;
    }
    DrawTextIn(dl, font, t.fontSize, {x, r.y, std::max(0.0f, r.Right() - x - 8.0f), r.h}, n->text,
               s.selected ? t.text : t.text.MultiplyAlpha(0.88f), TextAlign::Left, TextVAlign::Center, false, true);
    if (fade) dl.PopOpacity();
}

void TreeView::SyncFromList() {
    // The list changed the selected row (keys, clicks): follow it with the node pointer.
    TreeNode* now = selected_ >= 0 && size_t(selected_) < rows_.size() ? rows_[size_t(selected_)] : nullptr;
    if (now && now != selectedNode_) {
        selectedNode_ = now;
        if (onNodeSelect) onNodeSelect(now);
    }
}

void TreeView::OnUpdate(float dt) {
    Flatten();
    SyncFromList();
    VirtualList::OnUpdate(dt);
}

void TreeView::OnRowActivated(size_t row) {
    Flatten();
    if (row >= rows_.size()) return;
    TreeNode* n = rows_[row];
    SyncFromList();
    if (n->HasChildren()) SetExpanded(n, !n->expanded_);
    if (onNodeActivate) onNodeActivate(n);
}

bool TreeView::OnRowMouseDown(size_t row, Vec2 local, const MouseEvent& e) {
    Flatten();
    if (row >= rows_.size()) return false;
    TreeNode* n = rows_[row];
    if (n->HasChildren() && ChevronRect(row).Expanded(Vec2{3.0f, 0.0f}).Contains(local)) {
        SelectNode(n);
        SetExpanded(n, !n->expanded_);
        return true;
    }
    (void)e;
    return false;
}

bool TreeView::OnKeyDown(const KeyEvent& e) {
    Flatten();
    TreeNode* n = selected_ >= 0 && size_t(selected_) < rows_.size() ? rows_[size_t(selected_)] : nullptr;
    switch (e.key) {
    case Key::Right:
        if (!n) return false;
        if (n->HasChildren() && !n->expanded_) SetExpanded(n, true);
        else if (n->HasChildren()) SelectNode(n->children_.front().get());
        return true;
    case Key::Left:
        if (!n) return false;
        if (n->expanded_) SetExpanded(n, false);
        else if (n->parent_ && n->parent_ != &root_) SelectNode(n->parent_);
        return true;
    default: {
        bool handled = VirtualList::OnKeyDown(e);
        SyncFromList();
        return handled;
    }
    }
}

} // namespace ideX::ui
