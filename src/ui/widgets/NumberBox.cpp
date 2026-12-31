#include "ideX/ui/widgets/NumberBox.h"

#include "../Internal.h"
#include "ideX/ui/Context.h"
#include "ideX/ui/widgets/TextBox.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <charconv>

namespace ideX::ui {
namespace {
constexpr float kSpinW = 22.0f;
constexpr float kDragThreshold = 3.0f;
constexpr float kSpinFirstRepeat = 0.4f;
constexpr float kSpinRepeat = 0.06f;
} // namespace

NumberBox::NumberBox(double value, double mn, double mx, double st) : min(mn), max(mx), step(st) {
    layout.padding = EdgeInsets(10.0f, 4.0f, 4.0f, 4.0f);
    edit_ = AddInternal<TextBox>();
    edit_->frameless = true;
    edit_->hitTestVisible = false;  // the field drags until clicked
    edit_->layout.padding = EdgeInsets(0.0f);
    edit_->onSubmit = [this](const std::string&) { Commit(); };
    SetValue(value, false);
    SyncText();
}

bool NumberBox::IsEditing() const { return edit_ && edit_->IsFocused(); }

std::string NumberBox::FormatValue(double v) const {
    int d = decimals;
    if (d < 0) {
        d = 0;
        double s = std::fabs(step);
        while (d < 6 && s > 0.0 && std::fabs(s * std::pow(10.0, d) - std::round(s * std::pow(10.0, d))) > 1e-6) ++d;
    }
    if (std::fabs(v) < 0.5 * std::pow(10.0, -d)) v = 0.0;  // no "-0"
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", d, v);
    return prefix + buf + suffix;
}

void NumberBox::SetValue(double v, bool notify) {
    if (std::isnan(v)) return;
    if (snap && step > 0.0) {
        double base = std::isfinite(min) ? min : 0.0;
        v = base + std::round((v - base) / step) * step;
    }
    v = std::clamp(v, std::min(min, max), std::max(min, max));
    if (v == value_) return;
    if (GetContext()) {
        nudge_.Snap(v > value_ ? -1.0f : 1.0f);
        nudge_.Set(0.0f, GetTheme().springBouncy);
    }
    value_ = v;
    SyncText();
    Invalidate();
    if (notify && onChange) onChange(value_);
}

void NumberBox::StepBy(double steps) { SetValue(value_ + steps * (step != 0.0 ? step : 1.0)); }

void NumberBox::SyncText() {
    std::string s = FormatValue(value_);
    if (edit_->Text() != s) edit_->SetText(s, false);
    synced_ = std::move(s);
    syncedPrefix_ = prefix;
    syncedSuffix_ = suffix;
    syncedDecimals_ = decimals;
}

void NumberBox::BeginEdit() {
    edit_->hitTestVisible = true;
    if (Context* ctx = GetContext()) ctx->SetFocus(edit_, false);
    edit_->SelectAll();
}

void NumberBox::Commit() {
    if (edit_->Text() == synced_) return;  // nothing typed: keep the exact value (the text is rounded)
    std::string s = edit_->Text();
    if (!prefix.empty() && s.rfind(prefix, 0) == 0) s.erase(0, prefix.size());
    if (!suffix.empty() && s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0)
        s.erase(s.size() - suffix.size());
    std::replace(s.begin(), s.end(), ',', '.');
    std::string_view input(s);
    constexpr auto space = " \t\r\n\f\v";
    const auto first = input.find_first_not_of(space);
    if (first != std::string_view::npos) {
        input = input.substr(first, input.find_last_not_of(space) - first + 1);
        // from_chars is locale-independent and does not accept a leading plus.
        if (input.front() == '+' && input.size() > 1 && input[1] != '-') input.remove_prefix(1);
        double v = 0;
        const char* end = input.data() + input.size();
        auto result = std::from_chars(input.data(), end, v);
        if (result.ec == std::errc{} && result.ptr == end && std::isfinite(v)) SetValue(v);
    }
    SyncText();
}

void NumberBox::Revert() { SyncText(); }

Rect NumberBox::SpinRect(int dir) const {
    Rect b = Bounds();
    float h = b.h * 0.5f;
    return {b.Right() - kSpinW - 2.0f, dir > 0 ? b.y + 2.0f : b.y + h, kSpinW, h - 2.0f};
}

void NumberBox::OnUpdate(float dt) {
    const Theme& t = GetTheme();
    state_.Update(*this);
    bool editing = IsEditing();
    if (!editing && edit_->Text() != synced_) Commit();  // left the field with typed text
    else if (!editing && (prefix != syncedPrefix_ || suffix != syncedSuffix_ || decimals != syncedDecimals_)) SyncText();
    edit_->hitTestVisible = editing;
    glow_.Set(editing || dragging_ ? 1.0f : 0.0f, Transition(t.duration, Easing::OutCubic()));
    edit_->renderOffset = {0.0f, nudge_.Value() * 3.0f};
    spinUp_.Set(spinPressed_ > 0 ? 1.0f : 0.0f, t.springFast);
    spinDown_.Set(spinPressed_ < 0 ? 1.0f : 0.0f, t.springFast);

    // Press and hold on a spin button repeats.
    if (spinPressed_ != 0) {
        spinRepeat_ -= dt;
        if (spinRepeat_ <= 0.0f) {
            StepBy(double(spinPressed_));
            spinRepeat_ = kSpinRepeat;
        }
        RequestFrame();
    }
    bool overSpin = false;
    if (Context* ctx = GetContext(); ctx && IsHovered() && showSpinButtons) {
        Vec2 m = ScreenToLocal(ctx->MousePos());
        overSpin = SpinRect(1).Contains(m) || SpinRect(-1).Contains(m);
    }
    cursor = dragging_ ? Cursor::ResizeEW : overSpin ? Cursor::Hand : editing ? Cursor::IBeam : Cursor::ResizeEW;
}

Vec2 NumberBox::OnMeasure(Vec2 available) {
    const Theme& t = GetTheme();
    float textW = MeasureText(t.Font(), t.fontSize, FormatValue(value_)).x;
    float w = std::max(90.0f, textW + 24.0f + (showSpinButtons ? kSpinW : 0.0f));
    if (std::isfinite(available.x) && available.x > 0.0f) w = std::min(w, available.x);
    float h = std::max(TextLineHeight(t.Font(), t.fontSize), t.controlHeight - layout.padding.VerticalSum());
    edit_->Measure({w, h});
    return {w, h};
}

void NumberBox::OnArrange(const Rect& content) {
    float spin = showSpinButtons ? kSpinW + 2.0f : 0.0f;
    edit_->Arrange({content.x, content.y, std::max(0.0f, content.w - spin), content.h});
}

void NumberBox::OnPaint(DrawList& dl) {
    const Theme& t = GetTheme();
    Rect r = Bounds();
    float alpha = state_.Alpha();
    if (alpha < 1.0f) dl.PushOpacity(alpha);
    CornerRadii radii = CornerRadii(t.radius).Fitted(r.w, r.h);
    float glow = glow_.Value();
    float hover = state_.hover.Value();
    if (style.IsEmpty()) {
        if (glow > 0.01f) dl.StrokeRect(r.Expanded(3.0f), t.accent.WithAlpha(0.22f * glow), 3.0f, radii + CornerRadii(3.0f));
        BoxStyle box;
        box.Radius(radii)
            .Fill(Color::Mix(t.control, t.controlHover, hover * (1.0f - glow)))
            .Stroke(Color::Mix(t.border, t.accent, glow), t.borderWidth + 0.5f * glow);
        box.Shadow({{0.0f, 1.0f}, 2.0f, 0.0f, Color::Black(t.dark ? 0.25f : 0.06f), true, true});
        DrawBox(dl, r, box);
    } else {
        DrawBox(dl, r, style);
    }
    // Position of the value inside a finite range: a thin accent line at the bottom.
    if (std::isfinite(min) && std::isfinite(max) && max > min) {
        float f = float((value_ - min) / (max - min));
        float w = (r.w - 12.0f - (showSpinButtons ? kSpinW : 0.0f)) * Saturate(f);
        if (w > 0.5f) dl.FillRect({r.x + 6.0f, r.Bottom() - 3.0f, w, 1.5f}, t.accent.WithAlpha(0.35f + 0.4f * glow), CornerRadii(0.75f));
    }
    if (alpha < 1.0f) dl.PopOpacity();
}

void NumberBox::OnPaintOverlay(DrawList& dl) {
    if (!showSpinButtons) return;
    const Theme& t = GetTheme();
    float alpha = state_.Alpha();
    if (alpha < 1.0f) dl.PushOpacity(alpha);
    Rect up = SpinRect(1), down = SpinRect(-1);
    dl.FillRect({up.x - 1.0f, up.y + 2.0f, 1.0f, up.h + down.h - 4.0f}, t.border);
    auto chevron = [&](const Rect& rr, int dir, float press) {
        if (press > 0.01f) dl.FillRect(rr.Inset(EdgeInsets(2.0f, 1.0f)), t.accent.WithAlpha(0.25f * press), CornerRadii(t.radiusSmall));
        Vec2 c = rr.Center() + Vec2{0.0f, float(-dir) * press};
        float s = float(dir) * 2.5f;
        const Vec2 pts[] = {c + Vec2{-4.0f, s}, c + Vec2{0.0f, -s}, c + Vec2{4.0f, s}};
        bool atLimit = dir > 0 ? value_ >= std::max(min, max) : value_ <= std::min(min, max);
        dl.Polyline(pts, atLimit ? t.textDisabled : t.textMuted, StrokeStyle(1.5f, LineCap::Round, LineJoin::Round));
    };
    chevron(up, 1, spinUp_.Value());
    chevron(down, -1, spinDown_.Value());
    if (alpha < 1.0f) dl.PopOpacity();
}

bool NumberBox::OnMouseDown(const MouseEvent& e) {
    if (e.button != MouseButton::Left) return false;
    if (showSpinButtons) {
        for (int dir : {1, -1}) {
            if (SpinRect(dir).Contains(e.pos)) {
                if (IsEditing()) Commit();
                spinPressed_ = dir;
                spinRepeat_ = kSpinFirstRepeat;
                StepBy(double(dir));
                return true;
            }
        }
    }
    pressCandidate_ = true;
    dragging_ = false;
    dragStartX_ = e.pos.x;
    dragStartValue_ = value_;
    return true;
}

bool NumberBox::OnMouseMove(const MouseEvent& e) {
    if (!pressCandidate_) return false;
    float dx = e.pos.x - dragStartX_;
    if (!dragging_ && std::fabs(dx) > kDragThreshold) dragging_ = true;
    if (dragging_) {
        double mult = e.mods.shift ? 10.0 : e.mods.ctrl ? 0.1 : 1.0;
        double steps = double(dx) / double(std::max(0.5f, dragPixelsPerStep)) * mult;
        SetValue(dragStartValue_ + steps * (step != 0.0 ? step : 1.0));
    }
    return true;
}

bool NumberBox::OnMouseUp(const MouseEvent&) {
    if (pressCandidate_ && !dragging_ && spinPressed_ == 0) BeginEdit();
    pressCandidate_ = false;
    dragging_ = false;
    spinPressed_ = 0;
    Invalidate();
    return true;
}

bool NumberBox::OnMouseWheel(const MouseEvent& e) {
    if (!IsEditing() || e.wheel.y == 0.0f) return false;  // only while focused: never steal page scrolling
    Commit();
    StepBy(e.wheel.y > 0.0f ? 1.0 : -1.0);
    return true;
}

bool NumberBox::OnKeyDown(const KeyEvent& e) {
    double mult = e.mods.shift ? 10.0 : 1.0;
    switch (e.key) {
    case Key::Up: Commit(); StepBy(mult); return true;
    case Key::Down: Commit(); StepBy(-mult); return true;
    case Key::PageUp: Commit(); StepBy(10.0 * mult); return true;
    case Key::PageDown: Commit(); StepBy(-10.0 * mult); return true;
    case Key::Escape:
        if (!IsEditing()) return false;
        Revert();
        edit_->SelectAll();
        return true;
    default: return false;
    }
}

} // namespace ideX::ui
