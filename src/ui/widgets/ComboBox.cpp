#include "ideX/ui/widgets/ComboBox.h"

#include "../Internal.h"
#include "ideX/ui/Context.h"
#include "ideX/ui/Popup.h"
#include "ideX/ui/widgets/ScrollView.h"

#include <algorithm>
#include <cmath>

namespace ideX::ui {

// One row of the drop-down list.
class ComboItem final : public Widget {
public:
    IDEX_WIDGET_TYPE(ComboItem, Widget)

    ComboItem(ComboBox* owner, int index) : owner_(owner), index_(index) {
        cursor = Cursor::Hand;
        layout.padding = EdgeInsets(10.0f, 5.0f);
    }

    void OnUpdate(float) override {
        bool hl = owner_ && owner_->highlight_ == index_;
        highlight_.Set(hl ? 1.0f : 0.0f, Transition(0.08f, Easing::OutCubic()));
    }
    Vec2 OnMeasure(Vec2) override {
        const Theme& t = GetTheme();
        Vec2 s = MeasureText(t.Font(), t.fontSize, Text());
        return {s.x + 22.0f, std::max(s.y, 22.0f)};
    }
    void OnPaint(DrawList& dl) override {
        if (!owner_) return;
        const Theme& t = GetTheme();
        Rect r = Bounds();
        float h = highlight_.Value();
        if (h > 0.01f) dl.FillRect(r, t.hoverOverlay.MultiplyAlpha(1.4f * h), CornerRadii(t.radius - 1.0f));
        bool selected = owner_->selected_ == index_;
        Rect c = ContentRect();
        if (selected) {
            // Accent pill on the left edge.
            dl.FillRect({r.x + 3.0f, r.Center().y - 7.0f, 3.0f, 14.0f}, t.accent, CornerRadii(1.5f));
        }
        DrawTextIn(dl, t.Font(), t.fontSize, {c.x + 4.0f, c.y, c.w - 26.0f, c.h}, Text(), selected ? t.text : t.text.MultiplyAlpha(0.88f),
                   TextAlign::Left, TextVAlign::Center, false, true);
        if (selected) {
            float x = c.Right() - 14.0f, y = c.Center().y;
            const Vec2 pts[] = {{x, y}, {x + 3.5f, y + 3.5f}, {x + 10.0f, y - 4.0f}};
            dl.Polyline(pts, t.accent, StrokeStyle(1.8f, LineCap::Round, LineJoin::Round));
        }
    }
    void OnMouseEnter() override {
        if (owner_) owner_->SetHighlight(index_);
    }
    bool OnMouseDown(const MouseEvent& e) override { return e.button == MouseButton::Left; }
    void OnClick(const MouseEvent&) override {
        if (owner_) owner_->Pick(index_);
    }

    void Detach() { owner_ = nullptr; }

private:
    const std::string& Text() const {
        static const std::string empty;
        return owner_ && index_ < int(owner_->items.size()) ? owner_->items[size_t(index_)] : empty;
    }
    ComboBox* owner_;
    int index_;
    Animated<float> highlight_{0.0f};
};

ComboBox::ComboBox(std::vector<std::string> list, int selected) : items(std::move(list)) {
    focusable = true;
    cursor = Cursor::Hand;
    layout.padding = EdgeInsets(12.0f, 6.0f);
    selected_ = items.empty() ? -1 : std::clamp(selected, -1, int(items.size()) - 1);
}

ComboBox::~ComboBox() {
    if (popup_) {
        popup_->owner = nullptr;
        popup_->onClose = nullptr;
        if (list_)
            for (auto& c : list_->Content()->Children())
                if (auto* item = WidgetCast<ComboItem>(c.get())) item->Detach();
        popup_->Remove();
    }
}

const std::string* ComboBox::SelectedText() const {
    return selected_ >= 0 && selected_ < int(items.size()) ? &items[size_t(selected_)] : nullptr;
}

void ComboBox::SetSelected(int index, bool notify) {
    index = items.empty() ? -1 : std::clamp(index, -1, int(items.size()) - 1);
    if (index == selected_) return;
    selected_ = index;
    Invalidate();
    if (notify && onChange) onChange(selected_);
}

bool ComboBox::IsOpen() const { return popup_ && popup_->IsOpen(); }

void ComboBox::Open() {
    Context* ctx = GetContext();
    if (!ctx || IsOpen() || items.empty()) return;
    if (!popup_) {
        popup_ = ctx->Overlay()->Add<Popup>();
        popup_->owner = this;
        popup_->matchAnchorWidth = true;
        popup_->layout.padding = EdgeInsets(4.0f);
        list_ = popup_->Add<ScrollView>();
        list_->Content()->layout.gap = 1.0f;
    }
    list_->layout.maxHeight = maxPopupHeight;
    // Rebuild the rows (items may have changed since the last time).
    for (auto& c : list_->Content()->Children())
        if (auto* item = WidgetCast<ComboItem>(c.get())) item->Detach();
    list_->Content()->ClearChildren();
    for (int i = 0; i < int(items.size()); ++i) list_->Add<ComboItem>(this, i);
    highlight_ = selected_;
    popup_->Open(ScreenBounds(), Placement::Below, 4.0f);
    Invalidate();
}

void ComboBox::Close() {
    if (popup_) popup_->Close();
}

void ComboBox::Pick(int index) {
    SetSelected(index, true);
    Close();
}

void ComboBox::SetHighlight(int index) {
    if (items.empty()) return;
    highlight_ = std::clamp(index, 0, int(items.size()) - 1);
    // Keep the highlighted row visible when navigating with the keyboard.
    if (list_) {
        Widget* row = nullptr;
        for (size_t i = 0, k = 0; i < list_->Content()->ChildCount(); ++i) {
            Widget* c = list_->Content()->Child(i);
            if (c->IsRemoved()) continue;
            if (int(k++) == highlight_) row = c;
        }
        if (row && !row->Bounds().IsEmpty()) list_->ScrollIntoView(row->Bounds());
    }
    Invalidate();
}

void ComboBox::OnUpdate(float) {
    state_.Update(*this);
    const Theme& t = GetTheme();
    bool open = IsOpen();
    chevron_.Set(open ? 1.0f : 0.0f, Spring::FromResponse(0.35f, 0.7f));
    Color target = t.control;
    if (IsEnabled() && (IsHovered() || open)) target = t.controlHover;
    if (!init_) {
        fill_.Snap(target);
        init_ = true;
    } else {
        fill_.Set(target, Transition(t.durationFast, Easing::OutCubic()));
    }
}

Vec2 ComboBox::OnMeasure(Vec2) {
    const Theme& t = GetTheme();
    float w = MeasureText(t.Font(), t.fontSize, placeholder).x;
    for (const std::string& s : items) w = std::max(w, MeasureText(t.Font(), t.fontSize, s).x);
    float h = std::max(TextLineHeight(t.Font(), t.fontSize), t.controlHeight - layout.padding.VerticalSum());
    return {std::max(w + 26.0f, 96.0f), h};
}

void ComboBox::OnPaint(DrawList& dl) {
    const Theme& t = GetTheme();
    Rect r = Bounds();
    float alpha = state_.Alpha();
    if (alpha < 1.0f) dl.PushOpacity(alpha);
    CornerRadii radii = CornerRadii(t.radius).Fitted(r.w, r.h);
    if (style.IsEmpty()) {
        BoxStyle box;
        box.Radius(radii).Fill(fill_.Value()).Stroke(IsOpen() ? t.accent.WithAlpha(0.8f) : t.border, t.borderWidth);
        box.Shadow({{0.0f, 1.0f}, 2.0f, 0.0f, t.shadow.MultiplyAlpha(0.35f)});
        DrawBox(dl, r, box);
    } else {
        DrawBox(dl, r, style);
    }
    Rect c = ContentRect();
    const std::string* sel = SelectedText();
    DrawTextIn(dl, t.Font(), t.fontSize, {c.x, c.y, c.w - 22.0f, c.h}, sel ? *sel : placeholder,
               sel ? t.text : t.textMuted, TextAlign::Left, TextVAlign::Center, false, true);
    // Chevron rotates when the list opens.
    Vec2 center{c.Right() - 7.0f, c.Center().y};
    float angle = chevron_.Value() * kPi;
    dl.PushTransform(Transform2D::Around(center, Transform2D::Rotation(angle)));
    const Vec2 pts[] = {center + Vec2{-4.5f, -2.0f}, center + Vec2{0.0f, 2.5f}, center + Vec2{4.5f, -2.0f}};
    dl.Polyline(pts, t.textMuted, StrokeStyle(1.6f, LineCap::Round, LineJoin::Round));
    dl.PopTransform();
    DrawFocusRing(dl, r, radii, t, state_.focus.Value());
    if (alpha < 1.0f) dl.PopOpacity();
}

bool ComboBox::OnMouseDown(const MouseEvent& e) {
    if (e.button != MouseButton::Left) return false;
    if (IsOpen()) Close();
    else Open();
    return true;
}

bool ComboBox::OnKeyDown(const KeyEvent& e) {
    int n = int(items.size());
    if (IsOpen()) {
        switch (e.key) {
        case Key::Up: SetHighlight(highlight_ <= 0 ? 0 : highlight_ - 1); return true;
        case Key::Down: SetHighlight(highlight_ < 0 ? 0 : std::min(n - 1, highlight_ + 1)); return true;
        case Key::Home: SetHighlight(0); return true;
        case Key::End: SetHighlight(n - 1); return true;
        case Key::Enter:
        case Key::Space:
            if (highlight_ >= 0) Pick(highlight_);
            else Close();
            return true;
        case Key::Escape: Close(); return true;
        case Key::Tab: Close(); return false;
        default: return false;
        }
    }
    switch (e.key) {
    case Key::Enter:
    case Key::Space: Open(); return true;
    case Key::Down:
        if (e.mods.alt) Open();
        else SetSelected(std::min(n - 1, selected_ + 1));
        return true;
    case Key::Up: SetSelected(std::max(0, selected_ - 1)); return true;
    default: return false;
    }
}

} // namespace ideX::ui
