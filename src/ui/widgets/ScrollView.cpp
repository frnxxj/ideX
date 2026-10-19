#include "ideX/ui/widgets/ScrollView.h"

#include "ideX/ui/Context.h"

#include <algorithm>
#include <cmath>

namespace ideX::ui {
namespace {
constexpr float kBarInset = 3.0f;
constexpr float kMinThumb = 24.0f;
} // namespace

ScrollView::ScrollView() {
    clipChildren = true;
    content_ = AddInternal<Widget>();
    content_->layout.gap = 8.0f;
}

void ScrollView::ScrollTo(Vec2 offset, bool animate) {
    offset = Vec2::Min(Vec2::Max(offset, Vec2{}), maxScroll_);
    if (!scrollX) offset.x = 0.0f;
    if (!scrollY) offset.y = 0.0f;
    if (animate) offset_.Set(offset, Spring::FromResponse(0.30f, 1.0f));
    else offset_.Snap(offset);
    Poke();
    Invalidate();
}

void ScrollView::ScrollIntoView(const Rect& r, bool animate) {
    // `r` is in layout space with the current offset applied; convert to content coordinates.
    Vec2 cur = offset_.Value();
    Rect inContent = r.Translated(cur - viewport_.Pos());
    Vec2 target = offset_.Target();
    const float margin = 8.0f;
    if (inContent.y - margin < target.y) target.y = inContent.y - margin;
    else if (inContent.Bottom() + margin > target.y + viewport_.h) target.y = inContent.Bottom() + margin - viewport_.h;
    if (inContent.x - margin < target.x) target.x = inContent.x - margin;
    else if (inContent.Right() + margin > target.x + viewport_.w) target.x = inContent.Right() + margin - viewport_.w;
    ScrollTo(target, animate);
}

void ScrollView::Poke() {
    barAlpha_.Set(1.0f, Transition(0.12f, Easing::OutCubic()));
}

void ScrollView::OnUpdate(float) {
    const Theme& t = GetTheme();
    bool hoverBar = false;
    if (Context* ctx = GetContext(); ctx && IsHovered()) {
        Vec2 m = ScreenToLocal(ctx->MousePos());
        for (int axis = 0; axis < 2; ++axis)
            if (!ThumbRect(axis).IsEmpty() && BarRect(axis).Expanded(4.0f).Contains(m)) hoverBar = true;
    }
    barHover_.Set(hoverBar || dragAxis_ >= 0 ? 1.0f : 0.0f, Transition(t.durationFast, Easing::OutCubic()));
    // Bars stay while hovered / dragging / moving, then fade out after a pause.
    bool active = IsHovered() || dragAxis_ >= 0 || offset_.IsAnimating();
    if (active) barAlpha_.Set(1.0f, Transition(0.15f, Easing::OutCubic()));
    else barAlpha_.Set(0.0f, Transition(0.35f, Easing::InOutSine()).Delay(0.8f));
}

Vec2 ScrollView::OnMeasure(Vec2 available) {
    Vec2 avail{scrollX ? kInfinity : available.x, scrollY ? kInfinity : available.y};
    Vec2 s = content_->Measure(avail);
    // Scrolling axes only ask for what fits; they never push the parent bigger.
    if (scrollX && std::isfinite(available.x)) s.x = std::min(s.x, available.x);
    if (scrollY && std::isfinite(available.y)) s.y = std::min(s.y, available.y);
    return s;
}

void ScrollView::OnArrange(const Rect& content) {
    viewport_ = content;
    Vec2 avail{scrollX ? kInfinity : content.w, scrollY ? kInfinity : content.h};
    Vec2 s = content_->Measure(avail);
    contentSize_ = Vec2::Max(s, content.Size());
    if (!scrollX) contentSize_.x = content.w;
    if (!scrollY) contentSize_.y = content.h;
    maxScroll_ = Vec2::Max(contentSize_ - content.Size(), Vec2{});
    // Content shrank: pull the target back inside the range (the spring makes it smooth).
    Vec2 target = offset_.Target();
    Vec2 clamped = Vec2::Min(Vec2::Max(target, Vec2{}), maxScroll_);
    if (clamped != target) offset_.Set(clamped, Spring::FromResponse(0.30f, 1.0f));
    Vec2 off = offset_.Value();
    content_->Arrange({content.Pos() - Vec2{std::round(off.x * 4.0f) * 0.25f, std::round(off.y * 4.0f) * 0.25f},
                       contentSize_});
}

Rect ScrollView::BarRect(int axis) const {
    const Theme& t = GetTheme();
    float w = t.scrollbarWidth + 4.0f * barHover_.Value();
    Rect b = Bounds();
    if (axis == 1) return {b.Right() - kBarInset - w, b.y + kBarInset, w, b.h - kBarInset * 2.0f};
    return {b.x + kBarInset, b.Bottom() - kBarInset - w, b.w - kBarInset * 2.0f, w};
}

Rect ScrollView::ThumbRect(int axis) const {
    bool enabledAxis = axis == 1 ? scrollY : scrollX;
    float view = axis == 1 ? viewport_.h : viewport_.w;
    float total = axis == 1 ? contentSize_.y : contentSize_.x;
    float maxS = axis == 1 ? maxScroll_.y : maxScroll_.x;
    if (!enabledAxis || maxS <= 0.5f || total <= 0.0f) return {};
    Rect bar = BarRect(axis);
    float len = axis == 1 ? bar.h : bar.w;
    float thumb = std::max(kMinThumb, len * view / total);
    float off = axis == 1 ? offset_.Value().y : offset_.Value().x;
    // Overscroll (spring overshoot) squashes the thumb instead of moving it out of the bar.
    float over = off < 0.0f ? -off : (off > maxS ? off - maxS : 0.0f);
    thumb = std::max(kMinThumb * 0.5f, thumb - over * 0.5f);
    float pos = (len - thumb) * Saturate(off / maxS);
    return axis == 1 ? Rect{bar.x, bar.y + pos, bar.w, thumb} : Rect{bar.x + pos, bar.y, thumb, bar.h};
}

void ScrollView::OnPaintOverlay(DrawList& dl) {
    float a = barAlpha_.Value();
    if (a <= 0.01f) return;
    const Theme& t = GetTheme();
    for (int axis = 0; axis < 2; ++axis) {
        Rect th = ThumbRect(axis);
        if (th.IsEmpty()) continue;
        float hover = barHover_.Value();
        if (hover > 0.01f) dl.FillRect(BarRect(axis), t.hoverOverlay.MultiplyAlpha(hover * a), CornerRadii(th.w * 0.5f));
        Color c = t.textMuted.WithAlpha((0.45f + 0.3f * hover) * a);
        dl.FillRect(th, c, CornerRadii(std::min(th.w, th.h) * 0.5f));
    }
}

bool ScrollView::OnMouseWheel(const MouseEvent& e) {
    Vec2 d = e.wheel * wheelStep;
    // Shift + wheel scrolls horizontally.
    if (e.mods.shift && scrollX && d.x == 0.0f) d = {d.y, 0.0f};
    Vec2 target = offset_.Target() - Vec2{scrollX ? d.x : 0.0f, scrollY ? d.y : 0.0f};
    Vec2 clamped = Vec2::Min(Vec2::Max(target, Vec2{}), maxScroll_);
    if (clamped == offset_.Target()) return false;  // at the edge: let an outer scroll view take it
    offset_.Set(clamped, Spring::FromResponse(0.32f, 1.0f));
    Poke();
    Invalidate();
    return true;
}

bool ScrollView::OnMouseDown(const MouseEvent& e) {
    if (e.button != MouseButton::Left) return false;
    for (int axis = 1; axis >= 0; --axis) {
        Rect th = ThumbRect(axis);
        if (th.IsEmpty() || !BarRect(axis).Expanded(4.0f).Contains(e.pos)) continue;
        if (!th.Contains(e.pos)) {
            // Click on the track: jump so the thumb centers under the mouse.
            Rect bar = BarRect(axis);
            float len = axis == 1 ? bar.h - th.h : bar.w - th.w;
            float local = (axis == 1 ? e.pos.y - bar.y - th.h * 0.5f : e.pos.x - bar.x - th.w * 0.5f);
            float maxS = axis == 1 ? maxScroll_.y : maxScroll_.x;
            Vec2 target = offset_.Target();
            (axis == 1 ? target.y : target.x) = len > 0.0f ? Saturate(local / len) * maxS : 0.0f;
            ScrollTo(target);
        }
        dragAxis_ = axis;
        dragStartMouse_ = axis == 1 ? e.pos.y : e.pos.x;
        dragStartOffset_ = axis == 1 ? offset_.Target().y : offset_.Target().x;
        return true;
    }
    return false;
}

bool ScrollView::OnMouseMove(const MouseEvent& e) {
    if (dragAxis_ < 0) return false;
    Rect th = ThumbRect(dragAxis_);
    Rect bar = BarRect(dragAxis_);
    float len = dragAxis_ == 1 ? bar.h - th.h : bar.w - th.w;
    float maxS = dragAxis_ == 1 ? maxScroll_.y : maxScroll_.x;
    float delta = (dragAxis_ == 1 ? e.pos.y : e.pos.x) - dragStartMouse_;
    float off = std::clamp(dragStartOffset_ + (len > 0.0f ? delta / len * maxS : 0.0f), 0.0f, maxS);
    Vec2 target = offset_.Target();
    (dragAxis_ == 1 ? target.y : target.x) = off;
    offset_.Set(target, Spring::FromResponse(0.10f, 1.0f));
    Invalidate();
    return true;
}

bool ScrollView::OnMouseUp(const MouseEvent&) {
    dragAxis_ = -1;
    return false;
}

void ScrollView::OnDescendantFocused(Widget* w) {
    if (content_->IsAncestorOf(w)) ScrollIntoView(w->Bounds());
}

} // namespace ideX::ui
