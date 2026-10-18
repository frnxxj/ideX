#include "ideX/ui/widgets/Tabs.h"

#include "../Internal.h"

#include <algorithm>

namespace ideX::ui {

// ---------------------------------------------------------------------------
// Header button
// ---------------------------------------------------------------------------
class TabButton final : public Widget {
public:
    TabButton(Tabs* tabs, int index, std::string title) : tabs_(tabs), index_(index), title_(std::move(title)) {
        cursor = Cursor::Hand;
        layout.padding = EdgeInsets(14.0f, 5.0f);
    }
    void OnUpdate(float) override {
        const Theme& t = GetTheme();
        bool selected = tabs_->selected_ == index_;
        Color target = selected || (IsHovered() && IsEnabled()) ? t.text : t.textMuted;
        if (!init_) {
            color_.Snap(target);
            init_ = true;
        }
        color_.Set(target, Transition(t.duration, Easing::OutCubic()));
    }
    Vec2 OnMeasure(Vec2) override {
        const Theme& t = GetTheme();
        Vec2 s = MeasureText(t.Font(), t.fontSize, title_);
        return {s.x, std::max(s.y, t.controlHeight - 6.0f - layout.padding.VerticalSum())};
    }
    void OnPaint(DrawList& dl) override {
        const Theme& t = GetTheme();
        float press = IsPressed() ? 0.97f : 1.0f;
        dl.PushTransform(Transform2D::Around(Bounds().Center(), Transform2D::Scale(press)));
        DrawTextIn(dl, t.Font(), t.fontSize, ContentRect(), title_, color_.Value(), TextAlign::Center);
        dl.PopTransform();
    }
    bool OnMouseDown(const MouseEvent& e) override { return e.button == MouseButton::Left; }
    void OnClick(const MouseEvent&) override { tabs_->Select(index_); }

private:
    Tabs* tabs_;
    int index_;
    std::string title_;
    Animated<Color> color_{Colors::Transparent};
    bool init_ = false;
};

// ---------------------------------------------------------------------------
// Header (segmented control with the sliding pill)
// ---------------------------------------------------------------------------
class TabHeader final : public Widget {
public:
    explicit TabHeader(Tabs* tabs) : tabs_(tabs) {
        layout.mode = LayoutMode::Row;
        layout.padding = EdgeInsets(3.0f);
        layout.gap = 2.0f;
        layout.alignSelf = AlignSelf::Start;
        focusable = true;
    }

    void OnUpdate(float) override {
        focus_.Set(IsFocusVisible() ? 1.0f : 0.0f, Transition(0.12f, Easing::OutCubic()));
        Widget* btn = SelectedButton();
        if (!btn || btn->Bounds().IsEmpty()) return;
        // Edges relative to the header, so moving the whole header does not animate the pill.
        float l = btn->Bounds().x - Bounds().x;
        float r = btn->Bounds().Right() - Bounds().x;
        if (!placed_) {
            left_.Snap(l);
            right_.Snap(r);
            placed_ = true;
            return;
        }
        if (l == left_.Target() && r == right_.Target()) return;
        // The leading edge moves first and the trailing one catches up: the pill stretches.
        Spring lead = Spring::FromResponse(0.24f, 0.82f), trail = Spring::FromResponse(0.40f, 0.86f);
        bool movingRight = l > left_.Target();
        left_.Set(l, movingRight ? trail : lead);
        right_.Set(r, movingRight ? lead : trail);
    }

    void OnPaint(DrawList& dl) override {
        const Theme& t = GetTheme();
        Rect b = Bounds();
        CornerRadii outer(t.radius + 3.0f);
        dl.FillRect(b, t.control, outer);
        dl.StrokeRect(b, t.border, t.borderWidth, outer);
        if (placed_) {
            Rect pill{b.x + left_.Value(), b.y + 3.0f, right_.Value() - left_.Value(), b.h - 6.0f};
            CornerRadii radii(t.radius);
            BoxStyle box;
            box.Radius(radii).Fill(t.dark ? t.controlHover.Lighten(0.04f) : Colors::White).Stroke(t.border, t.borderWidth);
            AddElevation(box, 1.0f, t.shadow.WithAlpha(1.0f));
            DrawBox(dl, pill, box);
        }
    }
    void OnPaintOverlay(DrawList& dl) override {
        DrawFocusRing(dl, Bounds(), CornerRadii(GetTheme().radius + 3.0f), GetTheme(), focus_.Value());
    }

    bool OnKeyDown(const KeyEvent& e) override {
        if (e.key == Key::Left) tabs_->Select(std::max(0, tabs_->selected_ - 1));
        else if (e.key == Key::Right) tabs_->Select(std::min(int(tabs_->pages_.size()) - 1, tabs_->selected_ + 1));
        else return false;
        return true;
    }

private:
    Widget* SelectedButton() const {
        int i = tabs_->selected_;
        return i >= 0 && size_t(i) < ChildCount() ? Child(size_t(i)) : nullptr;
    }

    Tabs* tabs_;
    Animated<float> left_{0.0f}, right_{0.0f}, focus_{0.0f};
    bool placed_ = false;
};

// ---------------------------------------------------------------------------
// Tabs
// ---------------------------------------------------------------------------
Tabs::Tabs() {
    layout.gap = 12.0f;
    header_ = AddInternal<TabHeader>(this);
    pageArea_ = AddInternal<Widget>();
    pageArea_->layout.mode = LayoutMode::Stack;
    pageArea_->layout.height = Length::Fill();
}

Widget* Tabs::AddTab(std::string title) {
    int index = int(pages_.size());
    header_->Add<TabButton>(this, index, std::move(title));
    Widget* page = pageArea_->Add<Widget>();
    page->layout.gap = 8.0f;
    page->visible = false;
    pages_.push_back({page, Animated<float>(0.0f)});
    if (selected_ < 0) Select(0, false);
    return page;
}

void Tabs::Select(int index, bool animate) {
    if (pages_.empty()) return;
    index = std::clamp(index, 0, int(pages_.size()) - 1);
    if (index == selected_) return;
    direction_ = index > selected_ ? 1.0f : -1.0f;
    selected_ = index;
    pages_[size_t(index)].page->BringToFront();
    if (!animate)
        for (size_t i = 0; i < pages_.size(); ++i) pages_[i].shown.Snap(int(i) == index ? 1.0f : 0.0f);
    Invalidate();
    if (onChange) onChange(selected_);
}

void Tabs::OnUpdate(float) {
    for (size_t i = 0; i < pages_.size(); ++i) {
        PageState& ps = pages_[i];
        bool sel = int(i) == selected_;
        if (sel) ps.shown.Set(1.0f, Spring::FromResponse(0.42f, 0.92f));
        else ps.shown.Set(0.0f, Transition(0.14f, Easing::OutCubic()));
        float s = ps.shown.Value();
        ps.page->visible = sel || (ps.shown.IsAnimating() && s > 0.01f);
        ps.page->opacity = Saturate(s);
        ps.page->renderOffset = {(1.0f - s) * 20.0f * (sel ? direction_ : -direction_), 0.0f};
        ps.page->hitTestChildren = sel;
    }
}

} // namespace ideX::ui
