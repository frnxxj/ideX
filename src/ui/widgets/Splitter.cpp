#include "ideX/ui/widgets/Splitter.h"

#include "../Internal.h"
#include "ideX/ui/Context.h"

#include <algorithm>
#include <cmath>

namespace ideX::ui {

// The divider: draggable, focusable, highlights on hover / drag.
class SplitterHandle final : public Widget {
public:
    IDEX_WIDGET_TYPE(SplitterHandle, Widget)

    explicit SplitterHandle(Splitter* owner) : owner_(owner) { focusable = true; }

    void OnUpdate(float) override {
        const Theme& t = GetTheme();
        state_.Update(*this);
        active_.Set(dragging_ ? 1.0f : IsHovered() ? 0.6f : 0.0f, t.springFast);
        cursor = owner_->Horizontal() ? Cursor::ResizeEW : Cursor::ResizeNS;
    }
    void OnPaint(DrawList& dl) override {
        const Theme& t = GetTheme();
        Rect r = Bounds();
        float a = active_.Value();
        bool h = owner_->Horizontal();
        // Hairline that thickens into an accent bar, with a grip in the middle.
        float thick = 1.0f + 2.0f * a;
        Rect line = h ? Rect{r.Center().x - thick * 0.5f, r.y, thick, r.h} : Rect{r.x, r.Center().y - thick * 0.5f, r.w, thick};
        dl.FillRect(line, Color::Mix(t.border, t.accent, a), CornerRadii(thick * 0.5f));
        Vec2 c = r.Center();
        Vec2 gripSize = h ? Vec2{4.0f, 28.0f} : Vec2{28.0f, 4.0f};
        dl.FillRect(Rect::FromCenter(c, gripSize), Color::Mix(t.borderStrong, t.accent, a), CornerRadii(2.0f));
        if (float f = state_.focus.Value(); f > 0.01f)
            dl.StrokeRect(Rect::FromCenter(c, gripSize + Vec2{6.0f, 6.0f}), t.focusRing.MultiplyAlpha(f), t.focusRingWidth, CornerRadii(4.0f));
    }
    bool HitTestSelf(Vec2 p) const override { return Bounds().Expanded(2.0f).Contains(p); }
    bool OnMouseDown(const MouseEvent& e) override {
        if (e.button != MouseButton::Left) return false;
        if (e.clickCount == 2) {
            owner_->SetRatio(owner_->defaultRatio);
            return true;
        }
        dragging_ = true;
        Context* ctx = GetContext();
        startMouse_ = ctx ? ctx->MousePos() : e.pos;
        startPos_ = owner_->SplitPosition(owner_->ratio_);
        return true;
    }
    bool OnMouseMove(const MouseEvent&) override {
        Context* ctx = GetContext();
        if (!dragging_ || !ctx) return false;
        Vec2 d = ctx->MousePos() - startMouse_;
        Rect c = owner_->ContentRect();
        float total = (owner_->Horizontal() ? c.w : c.h) - owner_->handleSize;
        if (total > 0.0f) owner_->SetRatio((startPos_ + (owner_->Horizontal() ? d.x : d.y)) / total, false);
        return true;
    }
    bool OnMouseUp(const MouseEvent&) override {
        dragging_ = false;
        return true;
    }
    bool OnKeyDown(const KeyEvent& e) override {
        float step = e.mods.shift ? 0.1f : 0.02f;
        bool h = owner_->Horizontal();
        switch (e.key) {
        case Key::Left: if (!h) return false; owner_->SetRatio(owner_->ratio_ - step); return true;
        case Key::Right: if (!h) return false; owner_->SetRatio(owner_->ratio_ + step); return true;
        case Key::Up: if (h) return false; owner_->SetRatio(owner_->ratio_ - step); return true;
        case Key::Down: if (h) return false; owner_->SetRatio(owner_->ratio_ + step); return true;
        case Key::Home: owner_->SetRatio(0.0f); return true;
        case Key::End: owner_->SetRatio(1.0f); return true;
        case Key::Enter: owner_->SetRatio(owner_->defaultRatio); return true;
        default: return false;
        }
    }

private:
    Splitter* owner_;
    ControlState state_;
    Animated<float> active_{0.0f};
    bool dragging_ = false;
    Vec2 startMouse_;
    float startPos_ = 0.0f;
};

Splitter::Splitter(Orientation o, float ratio) : orientation(o), defaultRatio(Saturate(ratio)) {
    first_ = AddInternal<Widget>();
    handle_ = AddInternal<SplitterHandle>(this);
    second_ = AddInternal<Widget>();
    first_->clipChildren = second_->clipChildren = true;
    first_->layout.gap = second_->layout.gap = 8.0f;
    ratio_ = Saturate(ratio);
    visual_.Snap(ratio_);
}

Widget* Splitter::Handle() const { return handle_; }

Widget* Splitter::ChildHost() { return first_->ChildCount() == 0 ? first_ : second_; }

float Splitter::ClampRatio(float r) const {
    Rect c = ContentRect();
    float total = (Horizontal() ? c.w : c.h) - handleSize;
    if (total <= 0.0f) return Saturate(r);
    float lo = std::min(minFirst / total, 1.0f), hi = std::max(1.0f - minSecond / total, lo);
    return std::clamp(r, lo, hi);
}

float Splitter::SplitPosition(float ratio) const {
    Rect c = ContentRect();
    float total = std::max(0.0f, (Horizontal() ? c.w : c.h) - handleSize);
    return std::round(total * ClampRatio(ratio));
}

void Splitter::SetRatio(float r, bool animate) {
    r = ClampRatio(Saturate(r));
    if (r == ratio_ && !animate) return;
    ratio_ = r;
    if (animate) visual_.Set(r, GetTheme().spring);
    else visual_.Snap(r);
    Invalidate();
    if (onChange) onChange(ratio_);
}

void Splitter::OnUpdate(float) {}

Vec2 Splitter::OnMeasure(Vec2 available) {
    Vec2 a = first_->Measure(available);
    Vec2 b = second_->Measure(available);
    float w = std::isfinite(available.x) ? available.x : (Horizontal() ? a.x + b.x + handleSize : std::max(a.x, b.x));
    float h = std::isfinite(available.y) ? available.y : (Horizontal() ? std::max(a.y, b.y) : a.y + b.y + handleSize);
    handle_->Measure({handleSize, handleSize});
    return {w, h};
}

void Splitter::OnArrange(const Rect& c) {
    float pos = SplitPosition(visual_.Value());
    if (Horizontal()) {
        first_->Measure({pos, c.h});
        second_->Measure({std::max(0.0f, c.w - pos - handleSize), c.h});
        first_->Arrange({c.x, c.y, pos, c.h});
        handle_->Arrange({c.x + pos, c.y, handleSize, c.h});
        second_->Arrange({c.x + pos + handleSize, c.y, std::max(0.0f, c.w - pos - handleSize), c.h});
    } else {
        first_->Measure({c.w, pos});
        second_->Measure({c.w, std::max(0.0f, c.h - pos - handleSize)});
        first_->Arrange({c.x, c.y, c.w, pos});
        handle_->Arrange({c.x, c.y + pos, c.w, handleSize});
        second_->Arrange({c.x, c.y + pos + handleSize, c.w, std::max(0.0f, c.h - pos - handleSize)});
    }
}

} // namespace ideX::ui
