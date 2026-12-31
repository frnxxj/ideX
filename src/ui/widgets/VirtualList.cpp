#include "ideX/ui/widgets/VirtualList.h"

#include "../Internal.h"
#include "ideX/ui/Context.h"

#include <algorithm>
#include <cmath>

namespace ideX::ui {
namespace {
constexpr float kListBarW = 6.0f;
constexpr float kListMinThumb = 24.0f;
} // namespace

VirtualList::VirtualList() {
    focusable = true;
    clipChildren = true;
    layout.padding = EdgeInsets(4.0f);
}

void VirtualList::SetSelected(int index, bool notify) {
    int n = int(RowCount());
    index = n == 0 ? -1 : std::clamp(index, -1, n - 1);
    if (index == selected_) return;
    selected_ = index;
    if (index >= 0) {
        const Theme& t = GetTheme();
        double y = double(index) * RowHeight();
        if (highlightA_.Value() < 0.01f) highlightY_.Snap(y);
        else highlightY_.Set(y, t.springFast);
        ScrollToRow(size_t(index));
    }
    Invalidate();
    if (notify && onSelect) onSelect(selected_);
}

Rect VirtualList::RowsArea() const {
    Rect c = ContentRect();
    float h = HeaderHeight();
    return {c.x, c.y + h, c.w, std::max(0.0f, c.h - h)};
}

double VirtualList::MaxScroll() const { return std::max(0.0, double(RowCount()) * RowHeight() - RowsArea().h); }

void VirtualList::ClampScroll() {
    double t = std::clamp(scroll_.Target(), 0.0, MaxScroll());
    if (t != scroll_.Target()) scroll_.Set(t, GetTheme().spring);
}

void VirtualList::ScrollToRow(size_t row, bool animate) {
    Rect area = RowsArea();
    if (area.h <= 0.0f) {
        pendingScrollRow_ = long(row);  // not laid out yet: apply after the first layout
        return;
    }
    pendingScrollRow_ = -1;
    float rh = RowHeight();
    double y = double(row) * rh;
    double target = scroll_.Target();
    if (y < target) target = y;
    else if (y + rh > target + area.h) target = y + rh - area.h;
    target = std::clamp(target, 0.0, MaxScroll());
    if (animate) scroll_.Set(target, Spring::FromResponse(0.28f, 1.0f));
    else scroll_.Snap(target);
    Invalidate();
}

int VirtualList::RowAt(Vec2 p) const {
    Rect area = RowsArea();
    if (!area.Contains(p)) return -1;
    float rh = RowHeight();
    if (rh <= 0.0f) return -1;
    long row = long(std::floor((p.y - area.y + scroll_.Value()) / rh));
    return row >= 0 && row < long(RowCount()) ? int(row) : -1;
}

Rect VirtualList::RowRect(size_t row) const {
    Rect area = RowsArea();
    float rh = RowHeight();
    return {area.x, float(area.y + double(row) * rh - scroll_.Value()), area.w, rh};
}

Rect VirtualList::ThumbRect() const {
    Rect area = RowsArea();
    float content = float(RowCount()) * RowHeight();
    if (content <= area.h + 0.5f || area.h <= kListMinThumb) return {};
    float thumbH = std::max(kListMinThumb, area.h * area.h / content);
    float p = MaxScroll() > 0.0f ? float(std::clamp(scroll_.Value() / MaxScroll(), 0.0, 1.0)) : 0.0f;
    return {area.Right() - kListBarW - 1.0f, area.y + (area.h - thumbH) * p, kListBarW, thumbH};
}

void VirtualList::OnUpdate(float) {
    const Theme& t = GetTheme();
    state_.Update(*this);
    if (selected_ >= int(RowCount())) selected_ = RowCount() ? int(RowCount()) - 1 : -1;
    highlightA_.Set(selected_ >= 0 ? 1.0f : 0.0f, Transition(t.durationFast, Easing::OutCubic()));
    if (selected_ >= 0 && !highlightY_.IsAnimating() && highlightY_.Value() != double(selected_) * RowHeight())
        highlightY_.Snap(double(selected_) * RowHeight());  // row height changed
    bool active = IsHovered() || draggingThumb_ || scroll_.IsAnimating();
    if (active) barAlpha_.Set(1.0f, Transition(0.15f, Easing::OutCubic()));
    else barAlpha_.Set(0.0f, Transition(0.35f, Easing::InOutSine()).Delay(0.8f));
    if (pendingScrollRow_ >= 0 && RowsArea().h > 0.0f) ScrollToRow(size_t(pendingScrollRow_), false);
    ClampScroll();
}

Vec2 VirtualList::OnMeasure(Vec2 available) {
    float w = std::isfinite(available.x) && available.x > 0.0f ? available.x : 240.0f;
    return {w, HeaderHeight() + RowHeight() * minVisibleRows};
}

void VirtualList::PaintRow(DrawList& dl, size_t row, const Rect& r, const RowState& s) {
    if (onPaintItem) {
        onPaintItem(dl, row, r, s);
        return;
    }
    const Theme& t = GetTheme();
    DrawTextIn(dl, t.Font(), t.fontSize, r.Inset(EdgeInsets(10.0f, 0.0f)), RowText(row),
               s.selected ? t.text : t.text.MultiplyAlpha(0.9f), TextAlign::Left, TextVAlign::Center, false, true);
}

void VirtualList::OnPaint(DrawList& dl) {
    const Theme& t = GetTheme();
    Rect r = Bounds();
    float alpha = state_.Alpha();
    if (alpha < 1.0f) dl.PushOpacity(alpha);
    CornerRadii radii(t.radius);
    if (style.IsEmpty()) {
        BoxStyle box;
        box.Radius(radii).Fill(t.surface).Stroke(t.border, t.borderWidth);
        DrawBox(dl, r, box);
    } else {
        DrawBox(dl, r, style);
    }
    if (float h = HeaderHeight(); h > 0.0f) {
        Rect c = ContentRect();
        PaintHeader(dl, {c.x, c.y, c.w, h});
    }

    Rect area = RowsArea();
    float rh = RowHeight();
    size_t n = RowCount();
    dl.PushClipRect(area);
    double scroll = scroll_.Value();
    size_t first = rh > 0.0f ? size_t(std::max(0.0, std::floor(scroll / rh))) : 0;
    size_t last = rh > 0.0f ? std::min(n, size_t(std::max(0.0, std::ceil((scroll + area.h) / rh))) + 1) : 0;
    firstVisible_ = std::min(first, n);
    visibleCount_ = last > first ? last - first : 0;

    // Gliding selection pill (drawn under the rows).
    float ha = highlightA_.Value();
    if (ha > 0.01f && selected_ >= 0) {
        Rect hr{area.x, float(area.y + highlightY_.Value() - scroll), area.w, rh};
        dl.FillRect(hr.Inset(EdgeInsets(1.0f, 1.0f)), t.accent.WithAlpha((IsFocused() ? 0.22f : 0.14f) * ha), CornerRadii(t.radius - 1.0f));
        if (IsFocused())
            dl.FillRect({hr.x + 2.0f, hr.Center().y - rh * 0.25f, 3.0f, rh * 0.5f}, t.accent.WithAlpha(ha), CornerRadii(1.5f));
    }
    for (size_t i = firstVisible_; i < firstVisible_ + visibleCount_; ++i) {
        Rect rr = RowRect(i);
        RowState s;
        s.selected = int(i) == selected_;
        s.hovered = int(i) == hoverRow_;
        s.focused = IsFocused();
        if (s.hovered && !s.selected) dl.FillRect(rr.Inset(EdgeInsets(1.0f, 1.0f)), t.hoverOverlay, CornerRadii(t.radius - 1.0f));
        PaintRow(dl, i, rr, s);
    }
    dl.PopClipRect();

    Rect thumb = ThumbRect();
    float ba = barAlpha_.Value();
    if (!thumb.IsEmpty() && ba > 0.01f)
        dl.FillRect(thumb, t.textMuted.WithAlpha((draggingThumb_ ? 0.6f : 0.35f) * ba), CornerRadii(kListBarW * 0.5f));
    DrawFocusRing(dl, r, radii, t, state_.focus.Value());
    if (alpha < 1.0f) dl.PopOpacity();
}

bool VirtualList::OnMouseDown(const MouseEvent& e) {
    if (e.button != MouseButton::Left) return false;
    Rect thumb = ThumbRect();
    if (!thumb.IsEmpty() && thumb.Expanded(Vec2{4.0f, 0.0f}).Contains(e.pos)) {
        draggingThumb_ = true;
        dragStartMouse_ = e.pos.y;
        dragStartScroll_ = scroll_.Value();
        return true;
    }
    Rect c = ContentRect();
    if (HeaderHeight() > 0.0f && e.pos.y < c.y + HeaderHeight()) {
        headerDrag_ = OnHeaderMouseDown(e.pos, e);
        return true;
    }
    int row = RowAt(e.pos);
    if (row >= 0 && OnRowMouseDown(size_t(row), e.pos, e)) return true;
    if (row >= 0) {
        SetSelected(row);
        if (e.clickCount == 2) OnRowActivated(size_t(row));
    }
    return true;
}

bool VirtualList::OnMouseMove(const MouseEvent& e) {
    if (draggingThumb_) {
        Rect area = RowsArea();
        float thumbH = ThumbRect().h;
        float travel = area.h - thumbH;
        if (travel > 0.0f) scroll_.Snap(std::clamp(dragStartScroll_ + (e.pos.y - dragStartMouse_) / travel * MaxScroll(), 0.0, MaxScroll()));
        Invalidate();
        return true;
    }
    if (headerDrag_) return OnHeaderMouseMove(e.pos, e);
    if (HeaderHeight() > 0.0f) OnHeaderMouseMove(e.pos, e);  // also when leaving the header (hover state)
    int row = RowAt(e.pos);
    if (row != hoverRow_) {
        hoverRow_ = row;
        Invalidate();
    }
    return false;
}

bool VirtualList::OnMouseUp(const MouseEvent&) {
    draggingThumb_ = false;
    if (headerDrag_) OnHeaderMouseUp();
    headerDrag_ = false;
    return true;
}

void VirtualList::OnMouseLeave() {
    hoverRow_ = -1;
    Invalidate();
}

bool VirtualList::OnMouseWheel(const MouseEvent& e) {
    if (e.wheel.y == 0.0f || MaxScroll() <= 0.0f) return false;
    double target = std::clamp(scroll_.Target() - e.wheel.y * RowHeight() * 3.0f, 0.0, MaxScroll());
    if (target == scroll_.Target()) return false;
    scroll_.Set(target, Spring::FromResponse(0.30f, 1.0f));
    hoverRow_ = -1;
    Invalidate();
    return true;
}

void VirtualList::OnRowActivated(size_t row) {
    if (onActivate) onActivate(int(row));
}

bool VirtualList::OnKeyDown(const KeyEvent& e) {
    int n = int(RowCount());
    if (n == 0) return false;
    float rh = RowHeight();
    int page = rh > 0.0f ? std::max(1, int(RowsArea().h / rh) - 1) : 1;
    int cur = selected_;
    switch (e.key) {
    case Key::Up: SetSelected(cur < 0 ? 0 : std::max(0, cur - 1)); return true;
    case Key::Down: SetSelected(cur < 0 ? 0 : std::min(n - 1, cur + 1)); return true;
    case Key::PageUp: SetSelected(std::max(0, cur - page)); return true;
    case Key::PageDown: SetSelected(std::min(n - 1, std::max(0, cur) + page)); return true;
    case Key::Home: SetSelected(0); return true;
    case Key::End: SetSelected(n - 1); return true;
    case Key::Enter:
    case Key::Space:
        if (e.repeat || cur < 0) return cur >= 0;
        OnRowActivated(size_t(cur));
        return true;
    default: return false;
    }
}

} // namespace ideX::ui
