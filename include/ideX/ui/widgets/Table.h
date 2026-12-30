#pragma once

#include "VirtualList.h"

#include <vector>

namespace ideX::ui {

// ---------------------------------------------------------------------------
// Table: a virtualized grid of text cells with a header. Drag the separators
// between header cells to resize columns; click a header to sort by it (click
// again to reverse). Sorting reorders a view permutation, the data stays as is.
//
//     auto* t = root->Add<Table>();
//     t->AddColumn("Name", 160);
//     t->AddColumn("Size", 80).Numeric();
//     t->rows = {{"a.txt", "12"}, {"b.png", "3400"}};
//     t->onActivate = [t](int viewRow) { auto& row = t->RowData(viewRow); ... };
// ---------------------------------------------------------------------------
class Table : public VirtualList {
public:
    IDEX_WIDGET_TYPE(Table, VirtualList)

    struct Column {
        std::string title;
        float width = 120.0f;
        float minWidth = 40.0f;
        bool sortable = true;
        // Finite numbers first. Empty, partial and non-finite values stay last in input order.
        bool numeric = false;     // sort by numeric value, right-aligned
        TextAlign align = TextAlign::Left;
        Column& Numeric(bool on = true) { numeric = on; align = on ? TextAlign::Right : TextAlign::Left; return *this; }
        Column& Sortable(bool on) { sortable = on; return *this; }
        Column& MinWidth(float w) { minWidth = w; return *this; }
    };

    Table();

    std::vector<Column> columns;
    std::vector<std::vector<std::string>> rows;  // rows[dataRow][column]
    float rowHeight = 30.0f;
    float headerHeight = 32.0f;
    // Custom comparison (data rows a, b on `column`); default: text or numeric.
    std::function<bool(size_t a, size_t b, int column)> compare;
    std::function<void(int column, bool ascending)> onSort;

    Column& AddColumn(std::string title, float width = 120.0f);
    // Sorts by `column` (-1 = data order). Keeps the selected data row selected.
    void SortBy(int column, bool ascending = true);
    int SortColumn() const { return sortColumn_; }
    bool SortAscending() const { return ascending_; }
    // Re-applies the sort after `rows` changed.
    void Refresh();
    // View row (as shown, after sorting) -> data row index.
    size_t DataRow(size_t viewRow) const;
    const std::vector<std::string>& RowData(size_t viewRow) const { return rows[DataRow(viewRow)]; }
    // Horizontal position of a column's left edge inside the content box.
    float ColumnX(int column) const;
    // Column whose right separator is under the local point (-1 = none).
    int SeparatorAt(Vec2 local) const;

    size_t RowCount() const override { return rows.size(); }
    float RowHeight() const override { return rowHeight; }
    float HeaderHeight() const override { return headerHeight; }
    void PaintRow(DrawList& dl, size_t row, const Rect& r, const RowState& state) override;
    void PaintHeader(DrawList& dl, const Rect& r) override;
    std::string RowText(size_t row) const override;
    bool OnHeaderMouseDown(Vec2 local, const MouseEvent& e) override;
    bool OnHeaderMouseMove(Vec2 local, const MouseEvent& e) override;
    void OnHeaderMouseUp() override;
    void OnUpdate(float dt) override;
    bool OnKeyDown(const KeyEvent& e) override;
    AccessibleRole GetAccessibleRole() const override { return AccessibleRole::Table; }

private:
    void EnsureOrder();
    std::vector<size_t> order_;
    int sortColumn_ = -1;
    bool ascending_ = true;
    int resizing_ = -1;
    int pressedHeader_ = -1;
    float resizeStartX_ = 0.0f;
    float resizeStartW_ = 0.0f;
    int hoverSeparator_ = -1;
    Animated<float> sortArrow_{0.0f};  // flips between ascending (0) and descending (1)
};

} // namespace ideX::ui
