#include "ideX/ui/widgets/Table.h"

#include "../Internal.h"
#include "ideX/ui/Context.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numeric>

namespace ideX::ui {
namespace {
constexpr float kCellPadX = 10.0f;
constexpr float kSeparatorGrab = 5.0f;

double TableNumber(const std::string& s) {
    char* end = nullptr;
    double v = std::strtod(s.c_str(), &end);
    return end == s.c_str() ? 0.0 : v;
}
} // namespace

Table::Table() { layout.padding = EdgeInsets(2.0f); }

Table::Column& Table::AddColumn(std::string title, float width) {
    Column c;
    c.title = std::move(title);
    c.width = width;
    columns.push_back(std::move(c));
    Invalidate();
    return columns.back();
}

void Table::EnsureOrder() {
    if (order_.size() == rows.size()) return;
    Refresh();
}

void Table::Refresh() {
    int selData = selected_ >= 0 && size_t(selected_) < order_.size() ? int(order_[size_t(selected_)]) : -1;
    order_.resize(rows.size());
    std::iota(order_.begin(), order_.end(), size_t(0));
    if (sortColumn_ >= 0 && sortColumn_ < int(columns.size())) {
        const int col = sortColumn_;
        const bool numeric = columns[size_t(col)].numeric;
        auto cell = [this, col](size_t r) -> const std::string& {
            static const std::string empty;
            return size_t(col) < rows[r].size() ? rows[r][size_t(col)] : empty;
        };
        auto less = [&](size_t a, size_t b) {
            if (compare) return compare(a, b, col);
            if (numeric) return TableNumber(cell(a)) < TableNumber(cell(b));
            return cell(a) < cell(b);
        };
        if (ascending_) std::stable_sort(order_.begin(), order_.end(), less);
        else std::stable_sort(order_.begin(), order_.end(), [&](size_t a, size_t b) { return less(b, a); });
    }
    if (selData >= 0) {
        auto it = std::find(order_.begin(), order_.end(), size_t(selData));
        selected_ = it == order_.end() ? -1 : int(it - order_.begin());
    }
    Invalidate();
}

void Table::SortBy(int column, bool ascending) {
    if (column >= int(columns.size())) column = -1;
    bool flip = column == sortColumn_ && ascending != ascending_;
    sortColumn_ = column;
    ascending_ = ascending;
    if (flip) sortArrow_.Set(ascending ? 0.0f : 1.0f, GetTheme().springBouncy);
    else sortArrow_.Snap(ascending ? 0.0f : 1.0f);
    Refresh();
    if (selected_ >= 0) ScrollToRow(size_t(selected_));
    if (onSort) onSort(column, ascending);
}

size_t Table::DataRow(size_t viewRow) const {
    return viewRow < order_.size() ? order_[viewRow] : viewRow;
}

float Table::ColumnX(int column) const {
    float x = 0.0f;
    for (int i = 0; i < column && i < int(columns.size()); ++i) x += columns[size_t(i)].width;
    return x;
}

int Table::SeparatorAt(Vec2 p) const {
    Rect c = ContentRect();
    if (p.y < c.y || p.y > c.y + headerHeight) return -1;
    float x = c.x;
    for (size_t i = 0; i < columns.size(); ++i) {
        x += columns[i].width;
        if (std::fabs(p.x - x) <= kSeparatorGrab) return int(i);
    }
    return -1;
}

std::string Table::RowText(size_t row) const {
    const auto& r = rows[DataRow(row)];
    std::string s;
    for (size_t i = 0; i < r.size(); ++i) {
        if (i) s += ", ";
        s += r[i];
    }
    return s;
}

void Table::OnUpdate(float dt) {
    EnsureOrder();
    VirtualList::OnUpdate(dt);
    cursor = (resizing_ >= 0 || hoverSeparator_ >= 0) ? Cursor::ResizeEW : Cursor::Arrow;
}

void Table::PaintHeader(DrawList& dl, const Rect& r) {
    const Theme& t = GetTheme();
    dl.FillRect(r, t.control.MultiplyAlpha(0.6f), CornerRadii(t.radius - 1.0f, t.radius - 1.0f, 0.0f, 0.0f));
    dl.FillRect({r.x, r.Bottom() - 1.0f, r.w, 1.0f}, t.border);
    dl.PushClipRect(r);
    float x = r.x;
    for (size_t i = 0; i < columns.size(); ++i) {
        const Column& col = columns[i];
        Rect cell{x, r.y, col.width, r.h};
        if (int(i) == pressedHeader_) dl.FillRect(cell, t.hoverOverlay);
        bool sorted = int(i) == sortColumn_;
        float arrowRoom = sorted ? 16.0f : 0.0f;
        Rect text = cell.Inset(EdgeInsets(kCellPadX, 0.0f, kCellPadX + arrowRoom, 0.0f));
        DrawTextIn(dl, t.BoldFont(), t.fontSizeSmall, text, col.title, sorted ? t.text : t.textMuted, col.align,
                   TextVAlign::Center, false, true);
        if (sorted) {
            // Chevron that rotates when the direction flips.
            Vec2 c{cell.Right() - kCellPadX - 5.0f, cell.Center().y};
            dl.PushTransform(Transform2D::Around(c, Transform2D::Rotation(kPi * sortArrow_.Value())));
            const Vec2 pts[] = {c + Vec2{-4.0f, 2.0f}, c + Vec2{0.0f, -2.0f}, c + Vec2{4.0f, 2.0f}};
            dl.Polyline(pts, t.accent, StrokeStyle(1.6f, LineCap::Round, LineJoin::Round));
            dl.PopTransform();
        }
        x += col.width;
        bool hot = int(i) == hoverSeparator_ || int(i) == resizing_;
        dl.FillRect({x - (hot ? 1.0f : 0.5f), r.y + 6.0f, hot ? 2.0f : 1.0f, r.h - 12.0f}, hot ? t.accent : t.border);
    }
    dl.PopClipRect();
}

void Table::PaintRow(DrawList& dl, size_t row, const Rect& r, const RowState& s) {
    const Theme& t = GetTheme();
    const auto& data = rows[DataRow(row)];
    if (row % 2 == 1) dl.FillRect(r, t.hoverOverlay.MultiplyAlpha(0.35f));
    float x = r.x;
    for (size_t i = 0; i < columns.size(); ++i) {
        const Column& col = columns[i];
        Rect cell{x, r.y, col.width, r.h};
        if (i < data.size())
            DrawTextIn(dl, t.Font(), t.fontSize, cell.Inset(EdgeInsets(kCellPadX, 0.0f)), data[i],
                       s.selected || i == 0 ? t.text : t.text.MultiplyAlpha(0.8f), col.align, TextVAlign::Center, false, true);
        x += col.width;
    }
}

bool Table::OnHeaderMouseDown(Vec2 p, const MouseEvent& e) {
    if (e.button != MouseButton::Left) return false;
    int sep = SeparatorAt(p);
    if (sep >= 0) {
        resizing_ = sep;
        resizeStartX_ = p.x;
        resizeStartW_ = columns[size_t(sep)].width;
        return true;
    }
    Rect c = ContentRect();
    float x = c.x;
    for (size_t i = 0; i < columns.size(); ++i) {
        if (p.x >= x && p.x < x + columns[i].width) {
            pressedHeader_ = columns[i].sortable ? int(i) : -1;
            break;
        }
        x += columns[i].width;
    }
    Invalidate();
    return true;
}

bool Table::OnHeaderMouseMove(Vec2 p, const MouseEvent&) {
    if (resizing_ >= 0) {
        Column& col = columns[size_t(resizing_)];
        col.width = std::max(col.minWidth, resizeStartW_ + p.x - resizeStartX_);
        Invalidate();
        return true;
    }
    int sep = SeparatorAt(p);
    if (sep != hoverSeparator_) {
        hoverSeparator_ = sep;
        Invalidate();
    }
    return false;
}

void Table::OnHeaderMouseUp() {
    if (resizing_ < 0 && pressedHeader_ >= 0) {
        bool asc = pressedHeader_ == sortColumn_ ? !ascending_ : true;
        SortBy(pressedHeader_, asc);
    }
    resizing_ = -1;
    pressedHeader_ = -1;
    Invalidate();
}

bool Table::OnKeyDown(const KeyEvent& e) {
    // Ctrl+1..9 sorts by that column (again: reverses).
    if (e.mods.ctrl && e.key >= Key::Num1 && e.key <= Key::Num9) {
        int col = int(e.key) - int(Key::Num1);
        if (col < int(columns.size()) && columns[size_t(col)].sortable) SortBy(col, col == sortColumn_ ? !ascending_ : true);
        return true;
    }
    return VirtualList::OnKeyDown(e);
}

} // namespace ideX::ui
