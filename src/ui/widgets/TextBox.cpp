#include "ideX/ui/widgets/TextBox.h"

#include "../Internal.h"
#include "ideX/ui/Context.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace ideX::ui {
namespace {

constexpr double kBlinkPeriod = 1.06;  // seconds for on + off

bool IsSeparator(char c) {
    constexpr std::string_view seps = " \t.,;:!?()[]{}<>/\\|\"'-+=*&^%$#@~`";
    return seps.find(c) != std::string_view::npos;
}

size_t CountCodepoints(std::string_view s) {
    size_t n = 0;
    for (size_t i = 0; i < s.size(); i = utf8::Next(s, i)) ++n;
    return n;
}

} // namespace

TextBox::TextBox(std::string text, std::string ph) : placeholder(std::move(ph)), text_(std::move(text)) {
    focusable = true;
    cursor = Cursor::IBeam;
    layout.padding = EdgeInsets(10.0f, 4.0f);
    caret_ = anchor_ = text_.size();
}

float TextBox::FontSize() const { return fontSize > 0.0f ? fontSize : GetTheme().fontSize; }

// Without a font (headless tests) every code point is 0.55 em wide.
float TextBox::CaretX(size_t index) const {
    const FontPtr& font = GetTheme().Font();
    index = std::min(index, text_.size());
    if (font) return font->CaretOffset(text_, FontSize(), index);
    return float(CountCodepoints(std::string_view(text_).substr(0, index))) * FontSize() * 0.55f;
}

size_t TextBox::IndexAtX(float x) const {
    const FontPtr& font = GetTheme().Font();
    if (font) return std::min(font->HitTest(text_, FontSize(), x), text_.size());
    float w = FontSize() * 0.55f;
    long n = std::lround(std::max(0.0f, x) / w);
    size_t i = 0;
    for (long k = 0; k < n && i < text_.size(); ++k) i = utf8::Next(text_, i);
    return i;
}

Rect TextBox::TextArea() const { return ContentRect(); }

size_t TextBox::WordLeft(size_t from) const {
    size_t i = std::min(from, text_.size());
    while (i > 0 && IsSeparator(text_[utf8::Prev(text_, i)])) i = utf8::Prev(text_, i);
    while (i > 0 && !IsSeparator(text_[utf8::Prev(text_, i)])) i = utf8::Prev(text_, i);
    return i;
}

size_t TextBox::WordRight(size_t from) const {
    size_t i = std::min(from, text_.size());
    while (i < text_.size() && !IsSeparator(text_[i])) i = utf8::Next(text_, i);
    while (i < text_.size() && IsSeparator(text_[i])) i = utf8::Next(text_, i);
    return i;
}

void TextBox::SetText(std::string text, bool notify) {
    if (text == text_) return;
    text_ = std::move(text);
    caret_ = anchor_ = text_.size();
    if (notify) Changed();
    else Invalidate();
}

void TextBox::SetCaret(size_t pos, bool extend) {
    caret_ = std::min(pos, text_.size());
    if (!extend) anchor_ = caret_;
    RestartBlink();
    Invalidate();
}

void TextBox::SelectAll() {
    anchor_ = 0;
    caret_ = text_.size();
    Invalidate();
}

std::string TextBox::SelectedText() const {
    size_t a = std::min(anchor_, caret_), b = std::max(anchor_, caret_);
    return text_.substr(a, b - a);
}

void TextBox::DeleteSelection() {
    if (!HasSelection()) return;
    size_t a = std::min(anchor_, caret_), b = std::max(anchor_, caret_);
    text_.erase(a, b - a);
    caret_ = anchor_ = a;
}

void TextBox::InsertText(std::string_view s) {
    if (readOnly) return;
    DeleteSelection();
    std::string_view insert = s;
    if (maxLength > 0) {
        size_t have = CountCodepoints(text_);
        size_t room = have < maxLength ? maxLength - have : 0;
        size_t end = 0;
        for (size_t k = 0; k < room && end < insert.size(); ++k) end = utf8::Next(insert, end);
        insert = insert.substr(0, end);
    }
    text_.insert(caret_, insert);
    caret_ += insert.size();
    anchor_ = caret_;
    Changed();
}

void TextBox::Changed() {
    RestartBlink();
    Invalidate();
    if (onChange) onChange(text_);
}

void TextBox::RestartBlink() {
    if (Context* ctx = GetContext()) blinkStart_ = ctx->Time();
}

void TextBox::OnFocusChanged(bool focused) {
    dragging_ = false;
    if (focused) {
        RestartBlink();
        if (IsFocusVisible()) SelectAll();  // tabbing into a field selects its content
    } else {
        anchor_ = caret_;
    }
}

void TextBox::OnUpdate(float) {
    const Theme& t = GetTheme();
    state_.Update(*this);
    focusGlow_.Set(IsFocused() ? 1.0f : 0.0f, Transition(t.duration, Easing::OutCubic()));

    float cx = CaretX(caret_);
    caretX_.Set(cx, Spring::FromResponse(0.09f, 1.0f));
    // Keep the caret inside the visible area.
    float view = TextArea().w;
    float textW = CaretX(text_.size());
    float s = scroll_.Target();
    if (cx - s > view - 2.0f) s = cx - view + 2.0f;
    if (cx - s < 0.0f) s = cx;
    s = std::clamp(s, 0.0f, std::max(0.0f, textW - view + 2.0f));
    scroll_.Set(s, t.springFast);

    // Blink: request exactly the redraws where the caret toggles.
    if (IsFocused()) {
        if (Context* ctx = GetContext()) {
            double elapsed = ctx->Time() - blinkStart_;
            double phase = std::fmod(std::max(0.0, elapsed), kBlinkPeriod);
            double half = kBlinkPeriod * 0.5;
            ctx->ScheduleRedraw(phase < half ? half - phase : kBlinkPeriod - phase);
        }
    }
}

Vec2 TextBox::OnMeasure(Vec2 available) {
    const Theme& t = GetTheme();
    float w = std::isfinite(available.x) && available.x > 0.0f ? std::min(available.x, 220.0f) : 200.0f;
    float h = std::max(LineHeight(t.Font(), FontSize()), t.controlHeight - layout.padding.VerticalSum());
    return {w, h};
}

void TextBox::OnPaint(DrawList& dl) {
    const Theme& t = GetTheme();
    Rect r = Bounds();
    float alpha = state_.Alpha();
    if (alpha < 1.0f) dl.PushOpacity(alpha);
    float glow = focusGlow_.Value();
    float hover = state_.hover.Value();
    CornerRadii radii = CornerRadii(t.radius).Fitted(r.w, r.h);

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

    const FontPtr& font = t.Font();
    float size = FontSize();
    Rect area = TextArea();
    float lh = LineHeight(font, size);
    float y = area.y + (area.h - lh) * 0.5f;
    float x0 = area.x - scroll_.Value();
    dl.PushClipRect(area.Expanded(Vec2{1.5f, 0.0f}));

    if (HasSelection()) {
        size_t a = std::min(anchor_, caret_), b = std::max(anchor_, caret_);
        float xa = CaretX(a), xb = CaretX(b);
        dl.FillRect({x0 + xa, y, xb - xa, lh}, t.selection.MultiplyAlpha(IsFocused() ? 1.0f : 0.5f), CornerRadii(2.0f));
    }
    if (font) {
        if (!text_.empty()) dl.Text(font, size, Vec2{x0, y}, text_, IsEnabled() ? t.text : t.textDisabled);
        else if (!placeholder.empty()) dl.Text(font, size, Vec2{area.x, y}, placeholder, t.textMuted.MultiplyAlpha(0.8f));
    }
    if (IsFocused() && !readOnly) {
        double elapsed = GetContext() ? GetContext()->Time() - blinkStart_ : 0.0;
        bool on = std::fmod(std::max(0.0, elapsed), kBlinkPeriod) < kBlinkPeriod * 0.5;
        if (on) dl.FillRect({x0 + caretX_.Value() - 0.75f, y + 1.0f, 1.5f, lh - 2.0f}, t.accent, CornerRadii(0.75f));
    }
    dl.PopClipRect();
    if (alpha < 1.0f) dl.PopOpacity();
}

bool TextBox::OnMouseDown(const MouseEvent& e) {
    if (e.button != MouseButton::Left) return false;
    float x = e.pos.x - (TextArea().x - scroll_.Value());
    size_t idx = IndexAtX(x);
    if (e.clickCount >= 3) {
        SelectAll();
    } else if (e.clickCount == 2) {
        size_t a = idx, b = idx;
        while (a > 0 && !IsSeparator(text_[utf8::Prev(text_, a)])) a = utf8::Prev(text_, a);
        while (b < text_.size() && !IsSeparator(text_[b])) b = utf8::Next(text_, b);
        anchor_ = a;
        caret_ = b;
        Invalidate();
    } else {
        SetCaret(idx, e.mods.shift);
        dragging_ = true;
    }
    RestartBlink();
    return true;
}

bool TextBox::OnMouseMove(const MouseEvent& e) {
    if (!dragging_) return false;
    SetCaret(IndexAtX(e.pos.x - (TextArea().x - scroll_.Value())), true);
    return true;
}

bool TextBox::OnMouseUp(const MouseEvent&) {
    dragging_ = false;
    return true;
}

bool TextBox::OnKeyDown(const KeyEvent& e) {
    const bool ctrl = e.mods.ctrl, shift = e.mods.shift;
    IPlatformServices* platform = GetContext() ? GetContext()->PlatformServices() : nullptr;
    switch (e.key) {
    case Key::Left:
        if (HasSelection() && !shift) SetCaret(std::min(caret_, anchor_));
        else SetCaret(ctrl ? WordLeft(caret_) : utf8::Prev(text_, caret_), shift);
        return true;
    case Key::Right:
        if (HasSelection() && !shift) SetCaret(std::max(caret_, anchor_));
        else SetCaret(ctrl ? WordRight(caret_) : utf8::Next(text_, caret_), shift);
        return true;
    case Key::Home: SetCaret(0, shift); return true;
    case Key::End: SetCaret(text_.size(), shift); return true;
    case Key::Backspace:
        if (readOnly) return true;
        if (HasSelection()) DeleteSelection();
        else if (caret_ > 0) {
            size_t start = ctrl ? WordLeft(caret_) : utf8::Prev(text_, caret_);
            text_.erase(start, caret_ - start);
            caret_ = anchor_ = start;
        } else return true;
        Changed();
        return true;
    case Key::Delete:
        if (readOnly) return true;
        if (HasSelection()) DeleteSelection();
        else if (caret_ < text_.size()) {
            size_t end = ctrl ? WordRight(caret_) : utf8::Next(text_, caret_);
            text_.erase(caret_, end - caret_);
        } else return true;
        Changed();
        return true;
    case Key::A:
        if (!ctrl) return false;
        SelectAll();
        return true;
    case Key::C:
    case Key::X:
        if (!ctrl) return false;
        if (HasSelection() && platform) platform->SetClipboardText(SelectedText());
        if (e.key == Key::X && HasSelection() && !readOnly) {
            DeleteSelection();
            Changed();
        }
        return true;
    case Key::V:
        if (!ctrl) return false;
        if (platform && !readOnly) {
            std::string clip = platform->GetClipboardText();
            std::erase(clip, '\r');
            std::replace(clip.begin(), clip.end(), '\n', ' ');
            InsertText(clip);
        }
        return true;
    case Key::Enter:
        if (onSubmit) onSubmit(text_);
        return true;
    default: return false;
    }
}

bool TextBox::OnTextInput(u32 codepoint) {
    if (readOnly) return true;
    std::string s;
    utf8::Append(s, codepoint);
    InsertText(s);
    return true;
}

} // namespace ideX::ui
