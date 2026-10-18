#include "ideX/ui/Popup.h"

#include "ideX/ui/Context.h"

#include <algorithm>

namespace ideX::ui {

Popup::Popup() {
    layout.floating = true;
    layout.padding = EdgeInsets(6.0f);
    visible = false;
    hitTestVisible = false;
}

Popup::~Popup() {
    if (Context* ctx = GetContext()) ctx->UnregisterPopup(this);
}

void Popup::Open(const Rect& anchor, Placement placement, float gap) {
    anchor_ = anchor;
    placement_ = placement;
    gap_ = gap;
    if (matchAnchorWidth) layout.minWidth = anchor.w;
    bool wasOpen = open_;
    open_ = true;
    visible = true;
    hitTestVisible = true;
    if (!wasOpen) {
        if (appear_.Value() < 0.02f) appear_.Snap(0.0f);
        appear_.Set(1.0f, Spring::FromResponse(0.32f, 0.78f));
    }
    if (Context* ctx = GetContext()) ctx->RegisterPopup(this);
    BringToFront();
    Invalidate();
}

void Popup::Close() {
    if (!open_) return;
    open_ = false;
    hitTestVisible = false;
    appear_.Set(0.0f, Transition(0.12f, Easing::OutCubic()));
    if (Context* ctx = GetContext()) {
        ctx->UnregisterPopup(this);
        // Keep keyboard focus meaningful once the popup goes away.
        if (Widget* f = ctx->Focused(); f && (f == this || IsAncestorOf(f)))
            ctx->SetFocus(owner && owner->focusable ? owner : nullptr);
    }
    Invalidate();
    if (onClose) onClose();
}

void Popup::OnUpdate(float) {
    if (!open_ && !appear_.IsAnimating()) visible = false;
    float a = appear_.Value();
    opacity = Saturate(a);
    renderScale = 1.0f - 0.06f * (1.0f - a);  // exactly 1 at rest
    renderOffset = {0.0f, (flipped_ ? 1.0f : -1.0f) * (1.0f - a) * 8.0f};
    transformOrigin = flipped_ ? Vec2{0.5f, 1.0f} : Vec2{0.5f, 0.0f};
}

Vec2 Popup::ComputePosition(Vec2 size, Vec2 vp) {
    const Rect& a = anchor_;
    Vec2 pos;
    flipped_ = false;
    switch (placement_) {
    case Placement::Below:
        pos = {a.x, a.Bottom() + gap_};
        if (pos.y + size.y > vp.y && a.y - gap_ - size.y >= 0.0f) {
            pos.y = a.y - gap_ - size.y;
            flipped_ = true;
        }
        break;
    case Placement::Above:
        pos = {a.x, a.y - gap_ - size.y};
        flipped_ = true;
        if (pos.y < 0.0f && a.Bottom() + gap_ + size.y <= vp.y) {
            pos.y = a.Bottom() + gap_;
            flipped_ = false;
        }
        break;
    case Placement::Right:
        pos = {a.Right() + gap_, a.y};
        if (pos.x + size.x > vp.x && a.x - gap_ - size.x >= 0.0f) pos.x = a.x - gap_ - size.x;
        break;
    case Placement::Left:
        pos = {a.x - gap_ - size.x, a.y};
        if (pos.x < 0.0f && a.Right() + gap_ + size.x <= vp.x) pos.x = a.Right() + gap_;
        break;
    case Placement::AtPoint:
        pos = a.Pos();
        if (pos.y + size.y > vp.y && pos.y - size.y >= 0.0f) {
            pos.y -= size.y;
            flipped_ = true;
        }
        break;
    }
    pos.x = std::clamp(pos.x, 0.0f, std::max(0.0f, vp.x - size.x));
    pos.y = std::clamp(pos.y, 0.0f, std::max(0.0f, vp.y - size.y));
    return pos;
}

void Popup::OnPaint(DrawList& dl) {
    if (!style.IsEmpty()) {
        DrawBox(dl, Bounds(), style);
        return;
    }
    const Theme& t = GetTheme();
    BoxStyle box;
    box.Radius(t.radiusLarge).Fill(t.surfaceRaised).Stroke(t.borderStrong, t.borderWidth);
    AddElevation(box, 3.0f, t.shadow.WithAlpha(1.0f));
    DrawBox(dl, Bounds(), box);
}

bool Popup::OnMouseDown(const MouseEvent&) { return true; }  // clicks on the surface stay here

bool Popup::OnKeyDown(const KeyEvent& e) {
    if (e.key == Key::Escape && closeOnEscape) {
        Close();
        return true;
    }
    return false;
}

} // namespace ideX::ui
