#include "ideX/ui/widgets/ColorPicker.h"

#include "../Internal.h"
#include "ideX/ui/Context.h"
#include "ideX/ui/widgets/TextBox.h"

#include <algorithm>
#include <cmath>

namespace ideX::ui {
namespace {
constexpr float kPickerBarH = 12.0f;
constexpr float kPickerGap = 10.0f;

bool ParseHexColor(std::string_view s, Color& out) {
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    while (!s.empty() && s.back() == ' ') s.remove_suffix(1);
    if (!s.empty() && s.front() == '#') s.remove_prefix(1);
    if (s.size() != 3 && s.size() != 4 && s.size() != 6 && s.size() != 8) return false;
    for (char c : s)
        if (detail::HexDigit(c) < 0) return false;
    out = Color::Hex(s);
    return true;
}

void DrawChecker(DrawList& dl, const Rect& r, float cell, Color a, Color b) {
    dl.FillRect(r, a);
    for (float y = r.y, row = 0.0f; y < r.Bottom(); y += cell, row += 1.0f)
        for (float x = r.x + (std::fmod(row, 2.0f) == 0.0f ? cell : 0.0f); x < r.Right(); x += cell * 2.0f)
            dl.FillRect({x, y, std::min(cell, r.Right() - x), std::min(cell, r.Bottom() - y)}, b);
}
} // namespace

ColorPicker::ColorPicker(Color color) {
    focusable = true;
    cursor = Cursor::Hand;
    hex_ = AddInternal<TextBox>();
    hex_->maxLength = 9;
    hex_->onSubmit = [this](const std::string& s) {
        Color c;
        if (ParseHexColor(s, c)) SetColor(c);
        SyncHex();
    };
    SetColor(color, false);
}

Color ColorPicker::GetColor() const { return Color::FromHSV(hue_, sat_, val_, alpha_); }

void ColorPicker::SetColor(Color c, bool notify) {
    HSV h = c.ToHSV();
    // Keep the hue for grays (it is undefined there) so the square does not jump to red.
    if (h.s <= 1e-4f || h.v <= 1e-4f) h.h = hue_;
    SetHSV(h, notify);
}

void ColorPicker::SetHSV(const HSV& hsv, bool notify) {
    hue_ = std::fmod(std::fmod(hsv.h, 360.0f) + 360.0f, 360.0f);
    sat_ = Saturate(hsv.s);
    val_ = Saturate(hsv.v);
    alpha_ = Saturate(hsv.a);
    Changed(notify);
}

void ColorPicker::Changed(bool notify) {
    if (!hex_->IsFocused()) SyncHex();
    Invalidate();
    if (notify && onChange) onChange(GetColor());
}

void ColorPicker::SyncHex() { hex_->SetText(GetColor().ToHexString(showAlpha && alpha_ < 0.999f), false); }

Rect ColorPicker::SVRect() const {
    // The square takes what the bars and the hex row leave (the width may be stretched by the parent).
    Rect c = ContentRect();
    float fixed = kPickerGap + kPickerBarH + (showAlpha ? 8.0f + kPickerBarH : 0.0f) + kPickerGap + GetTheme().controlHeight;
    return {c.x, c.y, c.w, std::max(40.0f, std::round(c.h - fixed))};
}

Rect ColorPicker::HueRect() const {
    Rect sv = SVRect();
    return {sv.x, sv.Bottom() + kPickerGap, sv.w, kPickerBarH};
}

Rect ColorPicker::AlphaRect() const {
    Rect h = HueRect();
    return showAlpha ? Rect{h.x, h.Bottom() + 8.0f, h.w, kPickerBarH} : Rect{h.x, h.Bottom(), h.w, 0.0f};
}

Rect ColorPicker::SwatchRect() const {
    Rect a = AlphaRect();
    float s = GetTheme().controlHeight;
    return {a.x, a.Bottom() + kPickerGap, s, s};
}

void ColorPicker::OnUpdate(float) {
    const Theme& t = GetTheme();
    state_.Update(*this);
    // Leaving the hex field commits it like Enter.
    if (hexFocused_ && !hex_->IsFocused()) hex_->onSubmit(hex_->Text());
    hexFocused_ = hex_->IsFocused();
    Vec2 sv{sat_, 1.0f - val_};
    if (!init_) {
        svThumb_.Snap(sv);
        hueThumb_.Snap(hue_ / 360.0f);
        alphaThumb_.Snap(alpha_);
        init_ = true;
    }
    Spring follow = drag_ != Part::None ? Spring::FromResponse(0.06f, 1.0f) : t.springFast;
    svThumb_.Set(sv, follow);
    hueThumb_.Set(hue_ / 360.0f, follow);
    alphaThumb_.Set(alpha_, follow);
    grab_.Set(drag_ != Part::None ? 1.0f : 0.0f, t.springFast);
}

Vec2 ColorPicker::OnMeasure(Vec2 available) {
    const Theme& t = GetTheme();
    float w = std::isfinite(available.x) && available.x > 0.0f ? std::min(available.x, 260.0f) : 240.0f;
    float h = std::round(w * 0.62f) + kPickerGap + kPickerBarH + (showAlpha ? 8.0f + kPickerBarH : 0.0f) + kPickerGap + t.controlHeight;
    hex_->Measure({w, t.controlHeight});
    return {w, h};
}

void ColorPicker::OnArrange(const Rect&) {
    Rect sw = SwatchRect();
    Rect c = ContentRect();
    hex_->Arrange({sw.Right() + 8.0f, sw.y, std::max(0.0f, c.Right() - sw.Right() - 8.0f), sw.h});
}

void ColorPicker::OnPaint(DrawList& dl) {
    Widget::OnPaint(dl);
    const Theme& t = GetTheme();
    float alpha = state_.Alpha();
    if (alpha < 1.0f) dl.PushOpacity(alpha);
    const float grab = grab_.Value();

    // Saturation / value square: white -> hue across, black from the bottom (bilinear corners = HSV).
    Rect sv = SVRect();
    CornerRadii rad(t.radius);
    Color pure = Color::FromHSV(hue_, 1.0f, 1.0f);
    dl.FillRect4(sv, Colors::White, pure, Colors::Black, Colors::Black, rad);
    dl.StrokeRect(sv, Color::White(0.08f), 1.0f, rad);
    Vec2 tp = svThumb_.Value();
    Vec2 thumb{sv.x + sv.w * Saturate(tp.x), sv.y + sv.h * Saturate(tp.y)};
    float tr = 7.0f + 2.0f * (drag_ == Part::SV ? grab : 0.0f);
    dl.Shadow(Rect::FromCenter(thumb, {tr * 2.0f, tr * 2.0f}), CornerRadii(tr), {{0.0f, 1.0f}, 4.0f, 0.0f, Color::Black(0.45f)});
    dl.FillCircle(thumb, tr, Color::FromHSV(hue_, sat_, val_));
    dl.StrokeCircle(thumb, tr - 1.0f, Colors::White, 2.5f);

    // Hue bar.
    Rect hb = HueRect();
    CornerRadii pill(kPickerBarH * 0.5f);
    dl.FillRect(hb, Paint::Linear({hb.x, 0.0f}, {hb.Right(), 0.0f},
                                  {{0.0f, Color::FromHSV(0, 1, 1)}, {1.0f / 6.0f, Color::FromHSV(60, 1, 1)},
                                   {2.0f / 6.0f, Color::FromHSV(120, 1, 1)}, {3.0f / 6.0f, Color::FromHSV(180, 1, 1)},
                                   {4.0f / 6.0f, Color::FromHSV(240, 1, 1)}, {5.0f / 6.0f, Color::FromHSV(300, 1, 1)},
                                   {1.0f, Color::FromHSV(360, 1, 1)}}),
                pill);
    auto barThumb = [&](const Rect& bar, float f, Color fill, bool active) {
        Vec2 c{bar.x + bar.w * Saturate(f), bar.Center().y};
        float r = bar.h * 0.5f + 2.0f + (active ? 2.0f * grab : 0.0f);
        dl.Shadow(Rect::FromCenter(c, {r * 2.0f, r * 2.0f}), CornerRadii(r), {{0.0f, 1.0f}, 3.0f, 0.0f, Color::Black(0.4f)});
        dl.FillCircle(c, r, fill);
        dl.StrokeCircle(c, r - 1.0f, Colors::White, 2.5f);
    };
    barThumb(hb, hueThumb_.Value(), pure, drag_ == Part::Hue);

    // Alpha bar over a checkerboard.
    Color opaque = Color::FromHSV(hue_, sat_, val_);
    if (showAlpha) {
        Rect ab = AlphaRect();
        dl.PushClipRect(ab, pill.topLeft);
        DrawChecker(dl, ab, 6.0f, Color::Hex(0xCCCCCCu), Colors::White);
        dl.PopClipRect();
        dl.FillRect(ab, Paint::Horizontal(opaque.WithAlpha(0.0f), opaque), pill);
        barThumb(ab, alphaThumb_.Value(), Color::Mix(Colors::White, opaque, alpha_), drag_ == Part::Alpha);
    }

    // Preview swatch (checker shows through translucent colors).
    Rect sw = SwatchRect();
    dl.PushClipRect(sw, t.radius);
    DrawChecker(dl, sw, 6.0f, Color::Hex(0xCCCCCCu), Colors::White);
    dl.PopClipRect();
    dl.FillRect(sw, GetColor(), CornerRadii(t.radius));
    dl.StrokeRect(sw, t.border, 1.0f, CornerRadii(t.radius));
    DrawFocusRing(dl, sv, rad, t, state_.focus.Value());
    if (alpha < 1.0f) dl.PopOpacity();
}

void ColorPicker::DragTo(Vec2 p) {
    switch (drag_) {
    case Part::SV: {
        Rect sv = SVRect();
        sat_ = sv.w > 0.0f ? Saturate((p.x - sv.x) / sv.w) : 0.0f;
        val_ = sv.h > 0.0f ? 1.0f - Saturate((p.y - sv.y) / sv.h) : 0.0f;
        break;
    }
    case Part::Hue: {
        Rect hb = HueRect();
        hue_ = hb.w > 0.0f ? Saturate((p.x - hb.x) / hb.w) * 359.999f : 0.0f;
        break;
    }
    case Part::Alpha: {
        Rect ab = AlphaRect();
        alpha_ = ab.w > 0.0f ? Saturate((p.x - ab.x) / ab.w) : 1.0f;
        break;
    }
    case Part::None: return;
    }
    Changed(true);
}

bool ColorPicker::OnMouseDown(const MouseEvent& e) {
    if (e.button != MouseButton::Left) return false;
    if (SVRect().Contains(e.pos)) drag_ = Part::SV;
    else if (HueRect().Expanded(Vec2{0.0f, 4.0f}).Contains(e.pos)) drag_ = Part::Hue;
    else if (showAlpha && AlphaRect().Expanded(Vec2{0.0f, 4.0f}).Contains(e.pos)) drag_ = Part::Alpha;
    else return true;
    DragTo(e.pos);
    return true;
}

bool ColorPicker::OnMouseMove(const MouseEvent& e) {
    if (drag_ == Part::None) return false;
    DragTo(e.pos);
    return true;
}

bool ColorPicker::OnMouseUp(const MouseEvent&) {
    drag_ = Part::None;
    Invalidate();
    return true;
}

bool ColorPicker::OnKeyDown(const KeyEvent& e) {
    float k = e.mods.shift ? 10.0f : 1.0f;
    HSV h = GetHSV();
    bool ctrl = e.mods.ctrl;
    switch (e.key) {
    case Key::Left: if (ctrl) h.h -= 2.0f * k; else h.s -= 0.01f * k; break;
    case Key::Right: if (ctrl) h.h += 2.0f * k; else h.s += 0.01f * k; break;
    case Key::Up: if (ctrl) h.a += 0.01f * k; else h.v += 0.01f * k; break;
    case Key::Down: if (ctrl) h.a -= 0.01f * k; else h.v -= 0.01f * k; break;
    default: return false;
    }
    SetHSV(h);
    return true;
}

} // namespace ideX::ui
