#pragma once

#include "VirtualList.h"

#include <memory>
#include <vector>

namespace ideX::ui {

class TreeView;

// A node of a TreeView. Owned by its parent node.
class TreeNode : NonCopyable {
public:
    explicit TreeNode(std::string text = {}) : text(std::move(text)) {}

    std::string text;
    std::string icon;          // optional UTF-8 glyph drawn before the text
    void* userData = nullptr;

    TreeNode* Add(std::string childText);
    void Clear();
    TreeNode* Parent() const { return parent_; }
    const std::vector<std::unique_ptr<TreeNode>>& Children() const { return children_; }
    bool HasChildren() const { return !children_.empty(); }
    bool IsExpanded() const { return expanded_; }
    int Depth() const;

private:
    friend class TreeView;
    TreeView* owner_ = nullptr;
    TreeNode* parent_ = nullptr;
    std::vector<std::unique_ptr<TreeNode>> children_;
    bool expanded_ = false;
    Animated<float> chevron_{0.0f};  // 0 = collapsed, 1 = expanded (rotates the arrow)
    Animated<float> reveal_{1.0f};   // fade-in of the children after expanding
};

// ---------------------------------------------------------------------------
// TreeView: hierarchical, virtualized list (only the visible rows are drawn).
//
//     auto* tree = root->Add<TreeView>();
//     TreeNode* src = tree->AddNode("src");
//     src->Add("main.cpp");
//     tree->SetExpanded(src, true);
//     tree->onNodeActivate = [](TreeNode* n) { ... };
//
// Keyboard: Up / Down move, Right expands (or enters the first child), Left
// collapses (or goes to the parent), Enter / Space / double click activate and
// toggle. Clicking the chevron toggles. Arrows rotate on a spring and the rows of
// a freshly expanded node fade in.
// ---------------------------------------------------------------------------
class TreeView : public VirtualList {
public:
    IDEX_WIDGET_TYPE(TreeView, VirtualList)

    TreeView();
    ~TreeView() override;

    float indent = 18.0f;
    float rowHeight = 28.0f;
    std::function<void(TreeNode*)> onNodeSelect;
    std::function<void(TreeNode*)> onNodeActivate;
    std::function<void(TreeNode*, bool expanded)> onExpand;

    TreeNode* RootNode() { return &root_; }  // invisible; its children are the top level
    TreeNode* AddNode(std::string text) { return root_.Add(std::move(text)); }
    void SetExpanded(TreeNode* node, bool expanded);
    // Collapsing all moves a hidden selection to its top-level ancestor and notifies once.
    void ExpandAll(bool expanded = true);
    TreeNode* SelectedNode() const { return selectedNode_; }
    void SelectNode(TreeNode* node, bool notify = true);
    // Visible row of a node (-1 when hidden by a collapsed ancestor).
    int RowOf(const TreeNode* node);
    TreeNode* NodeAt(size_t row);

    size_t RowCount() const override { EnsureRows(); return rows_.size(); }
    float RowHeight() const override { return rowHeight; }
    void PaintRow(DrawList& dl, size_t row, const Rect& r, const RowState& state) override;
    std::string RowText(size_t row) const override;
    void OnRowActivated(size_t row) override;
    bool OnRowMouseDown(size_t row, Vec2 local, const MouseEvent& e) override;
    void OnUpdate(float dt) override;
    bool OnKeyDown(const KeyEvent& e) override;
    AccessibleRole GetAccessibleRole() const override { return AccessibleRole::Tree; }

private:
    friend class TreeNode;
    void StructureChanged();
    void EnsureRows() const;
    void Flatten();
    void SyncFromList();
    void FlattenNode(const TreeNode* n) const;
    Rect ChevronRect(size_t row) const;

    TreeNode root_;
    mutable std::vector<TreeNode*> rows_;
    mutable bool rowsDirty_ = true;
    bool selectionDirty_ = false;
    TreeNode* selectedNode_ = nullptr;
};

} // namespace ideX::ui
