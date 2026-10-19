#include "ideX/ui/widgets/Window.h"

#include "../Internal.h"
#include "ideX/ui/Context.h"

#include <algorithm>

namespace ideX::ui {

Window::Window(std::string t, Vec2 position, Vec2 size) : title(std::move(t)) {
    layout.floating = true;
    layout.position = position;
    layout.width = size.x;
    layout.height = size.y;
    layout.padding = EdgeInsets(0.0f, kTitleHeight, 0.0f, 0.0f);
    clipChildren = true;
    body_ = AddInternal<Widget>();
    body_->layout.padding = EdgeInsets(14.0f, 6.0f, 14.0f, 14.0f);
    body_->layout.gap = 8.0f;
    body_->layout.height = Length::Fill();
    appear_.Set(1.0f, Spring::FromResponse(0.38f, 0.8f));
}

void Window::Show() {
    open_ = true;
    visible = true;
    hitTestChildren = true;
    appear_.Set(1.0f, Spring::FromResponse(0.38f, 0.8f));
    BringToFront();
    Invalidate();
}

void Window::Close() {
    if (!open_) return;
    open_ = false;
    hitTestChildren = false;
    appear_.Set(0.0f, Transition(0.16f, Easing::InCubic()));
    Invalidate();
}

bool Window::IsFrontmost() const {
    Widget* p = Parent();
    if (!p) return true;
    for (size_t i = p->ChildCount(); i-- > 0;) {
        auto* w = dynamic_cast<Window*>(p->Child(i));
        if (w && w->visible && w->open_ && !w->IsRemoved()) return w == this;
    }
    return false;
}

Rect Window::TitleRect() const { return {Bounds().x, Bounds().y, Bounds().w, kTitleHeight}; }
Rect Window::CloseRect() const {
    Rect t = TitleRect();
    return Rect::FromCenter({t.Right() - kTitleHeight * 0.5f - 2.0f, t.Center().y}, {22.0f, 22.0f});
}
Rect Window::GripRect() const { return {Bounds().Right() - 16.0f, Bounds().Bottom() - 16.0f, 16.0f, 16.0f}; }

float Window::ChildClipRadius() const { return GetTheme().radiusLarge; }

void Window::OnUpdate(float) {
    const Theme& t = GetTheme();
    if (!open_ && !appear_.IsAnimating()) {
        if (visible) {
            visible = false;
            if (onClose) onClose();
        }
        return;
    }
    float a = appear_.Value();
    opacity = Saturate(a);
    renderScale = 1.0f - 0.06f * (1.0f - a);  // exactly 1 at rest
    transformOrigin = {0.5f, 0.3f};
    active_.Set(IsFrontmost() ? 1.0f : 0.0f, Transition(t.duration, Easing::OutCubic()));
    lift_.Set(drag_ == Drag::Move ? 1.0f : 0.0f, t.springFast);

    bool hoverClose = false;
    if (Context* ctx = GetContext(); ctx && closable && IsHovered())
        hoverClose = CloseRect().Contains(ScreenToLocal(ctx->MousePos()));
    closeHover_.Set(hoverClose ? 1.0f : 0.0f, Transition(t.durationFast, Easing::OutCubic()));
    bool overGrip = false;
    if (Context* ctx = GetContext(); ctx && resizable && IsHovered())
        overGrip = GripRect().Contains(ScreenToLocal(ctx->MousePos()));
    cursor = drag_ == Drag::Resize || overGrip ? Cursor::ResizeNWSE : Cursor::Arrow;

    // Keep the title bar reachable inside the parent.
    if (Widget* p = Parent()) {
        Rect area = p->ContentRect();
        if (!area.IsEmpty()) {
            Vec2& pos = layout.position;
            pos.x = std::clamp(pos.x, std::min(0.0f, 80.0f - Bounds().w), std::max(0.0f, area.w - 80.0f));
            pos.y = std::clamp(pos.y, 0.0f, std::max(0.0f, area.h - kTitleHeight));
        }
    }
}

void Window::OnPaint(DrawList& dl) {
    const Theme& t = GetTheme();
    Rect r = Bounds();
    float act = active_.Value();
    float lift = lift_.Value();
    CornerRadii radii(t.radiusLarge);
    BoxStyle box;
    if (!style.IsEmpty()) {
        box = style;
    } else if (glass) {
        box = BoxStyle::Glass(t.radiusLarge, t.dark);
    } else {
        box.Radius(radii).Fill(t.surfaceRaised).Stroke(Color::Mix(t.border, t.borderStrong, act), t.borderWidth);
    }
    box.shadows.Clear();
    AddElevation(box, 1.5f + 2.5f * act + 1.5f * lift, t.shadow.WithAlpha(1.0f));
    DrawBox(dl, r, box);

    // Title bar.
    Rect tr = TitleRect();
    dl.FillRect({tr.x + 12.0f, tr.Bottom() - 1.0f, tr.w - 24.0f, 1.0f}, t.border);
    const FontPtr& font = t.BoldFont();
    DrawTextIn(dl, font, t.fontSize, {tr.x + 16.0f, tr.y, tr.w - 32.0f - (closable ? 26.0f : 0.0f), tr.h}, title,
               Color::Mix(t.textMuted, t.text, act), TextAlign::Left, TextVAlign::Center, false, true);
    if (closable) {
        Rect cr = CloseRect();
        float h = closeHover_.Value();
        if (h > 0.01f) dl.FillCircle(cr.Center(), cr.w * 0.5f, t.danger.WithAlpha(0.9f * h));
        Color xc = Color::Mix(t.textMuted, Colors::White, h);
        Vec2 c = cr.Center();
        float s = 4.0f;
        dl.Line(c + Vec2{-s, -s}, c + Vec2{s, s}, xc, 1.5f);
        dl.Line(c + Vec2{-s, s}, c + Vec2{s, -s}, xc, 1.5f);
    }
    if (resizable) {
        Rect g = GripRect();
        Color gc = t.textMuted.WithAlpha(0.35f + 0.3f * (IsHovered() ? 1.0f : 0.0f));
        dl.Line({g.Right() - 4.0f, g.y + 5.0f}, {g.x + 5.0f, g.Bottom() - 4.0f}, gc, 1.2f);
        dl.Line({g.Right() - 4.0f, g.y + 9.0f}, {g.x + 9.0f, g.Bottom() - 4.0f}, gc, 1.2f);
    }
}

bool Window::OnMouseDown(const MouseEvent& e) {
    BringToFront();
    if (e.button != MouseButton::Left) return true;
    Context* ctx = GetContext();
    dragStartMouse_ = ctx ? ctx->MousePos() : e.pos;
    dragStartPos_ = layout.position;
    dragStartSize_ = Bounds().Size();
    if (closable && CloseRect().Contains(e.pos)) drag_ = Drag::Close;
    else if (resizable && GripRect().Contains(e.pos)) drag_ = Drag::Resize;
    else if (draggable && TitleRect().Contains(e.pos)) drag_ = Drag::Move;
    else drag_ = Drag::None;
    Invalidate();
    return true;  // the window surface swallows clicks so they never reach what is behind it
}

bool Window::OnMouseMove(const MouseEvent& /*e*/) {
    Context* ctx = GetContext();
    if (!ctx || drag_ == Drag::None || drag_ == Drag::Close) return false;
    Vec2 delta = ctx->MousePos() - dragStartMouse_;
    if (drag_ == Drag::Move) {
        layout.position = dragStartPos_ + delta;
    } else {
        Vec2 size = Vec2::Max(dragStartSize_ + delta, minSize);
        layout.width = size.x;
        layout.height = size.y;
    }
    Invalidate();
    return true;
}

bool Window::OnMouseUp(const MouseEvent& e) {
    if (drag_ == Drag::Close && closable && CloseRect().Contains(e.pos)) Close();
    drag_ = Drag::None;
    return true;
}

} // namespace ideX::ui
