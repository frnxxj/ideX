#include "ideX/ui/widgets/Dialog.h"

#include "../Internal.h"
#include "ideX/ui/Context.h"
#include "ideX/ui/widgets/Label.h"
#include "ideX/ui/widgets/Panel.h"

#include <algorithm>
#include <cmath>

namespace ideX::ui {

Dialog::Dialog(std::string title) {
    layout.padding = EdgeInsets(0.0f);
    closeOnOutsideClick = false;  // modal: only Escape, a button or Close() end it
    card_ = AddInternal<Panel>(Panel::Variant::Card);
    card_->layout.padding = EdgeInsets(22.0f, 20.0f, 22.0f, 18.0f);
    card_->layout.gap = 14.0f;
    title_ = card_->Add<Label>(std::move(title), Label::Role::Large);
    title_->visible = !title_->text.empty();
    body_ = card_->Add<Widget>();
    body_->layout.gap = 8.0f;
    buttons_ = card_->Add<Widget>();
    buttons_->layout.Row().Gap(8.0f);
    buttons_->layout.justify = Justify::End;
}

Widget* Dialog::Card() const { return card_; }

void Dialog::SetTitle(std::string title) {
    title_->text = std::move(title);
    title_->visible = !title_->text.empty();
    Invalidate();
}

Button* Dialog::AddButton(std::string text, ButtonVariant variant, std::function<void()> action, bool closes) {
    auto* b = buttons_->Add<Button>(std::move(text), variant);
    b->onClick = [this, action = std::move(action), closes] {
        if (closes) Close();
        if (action) action();
    };
    return b;
}

void Dialog::Show() {
    Context* ctx = GetContext();
    if (ctx) owner = ctx->Focused();  // gets the focus back on close
    Open({0.0f, 0.0f, 0.0f, 0.0f}, Placement::AtPoint, 0.0f);
    if (ctx) {
        ctx->SetFocus(nullptr);
        ctx->FocusNext();  // first focusable widget inside (the open popup scopes Tab navigation)
        if (ctx->Focused() && !IsAncestorOf(ctx->Focused())) ctx->SetFocus(nullptr);
    }
}

Vec2 Dialog::ComputePosition(Vec2, Vec2) { return {0.0f, 0.0f}; }  // covers the whole viewport

Vec2 Dialog::OnMeasure(Vec2 available) {
    Vec2 vp{std::isfinite(available.x) ? available.x : 800.0f, std::isfinite(available.y) ? available.y : 600.0f};
    card_->Measure({std::min(maxWidth, std::max(0.0f, vp.x - 40.0f)), kInfinity});
    return vp;
}

void Dialog::OnArrange(const Rect& content) {
    float w = std::min(maxWidth, std::max(0.0f, content.w - 40.0f));
    Vec2 s = card_->Measure({w, kInfinity});
    s.x = w;
    s.y = std::min(s.y, std::max(0.0f, content.h - 40.0f));
    Vec2 pos = content.Pos() + (content.Size() - s) * 0.5f;
    pos.y = std::round(pos.y - content.h * 0.04f);  // slightly above center reads better
    card_->Arrange({std::round(pos.x), pos.y, s.x, s.y});
}

void Dialog::OnUpdate(float dt) {
    Popup::OnUpdate(dt);
    // The backdrop only fades; the card scales and slides in.
    float a = Appear();
    renderScale = 1.0f;
    renderOffset = {};
    card_->renderScale = 0.94f + 0.06f * a;
    card_->renderOffset = {0.0f, (1.0f - a) * 14.0f};
    card_->transformOrigin = {0.5f, 0.5f};
    if (removeOnClose && !IsOpen() && !visible) Remove();
}

void Dialog::OnPaint(DrawList& dl) {
    const Theme& t = GetTheme();
    Rect r = Bounds();
    float a = Saturate(Appear());
    if (backdropBlur > 0.0f) dl.BackdropBlur(r, backdropBlur * a);
    dl.FillRect(r, Color::Black(t.dark ? 0.45f : 0.25f));  // faded by the popup opacity
}

std::string Dialog::GetAccessibleName() const { return accessibleName.empty() ? title_->text : accessibleName; }

bool Dialog::OnMouseDown(const MouseEvent& e) {
    if (closeOnBackdropClick && !card_->Bounds().Contains(e.pos)) Close();
    return true;  // the backdrop swallows clicks
}

} // namespace ideX::ui
