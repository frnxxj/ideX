#include "ideX/ui/widgets/TextBox.h"

#include "../Internal.h"
#include "../../core/Grapheme.h"
#include "ideX/ui/Context.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace ideX::ui {
namespace {

constexpr double kBlinkPeriod = 1.06;  // seconds for on + off
constexpr float kNoFontAdvance = 0.55f;  // em per code point without a font (headless tests)

bool IsSeparator(char c) {
    constexpr std::string_view seps = " \t\n.,;:!?()[]{}<>/\\|\"'-+=*&^%$#@~`";
    return seps.find(c) != std::string_view::npos;
}

bool TbIsSpace(char c) { return c == ' ' || c == '\t' || c == '\n'; }

size_t CountCodepoints(std::string_view s) {
    size_t n = 0;
    for (size_t i = 0; i < s.size(); i = utf8::Next(s, i)) ++n;
    return n;
}

// Advances `n` code points from `i`.
size_t TbAdvance(std::string_view s, size_t i, size_t n) {
    for (size_t k = 0; k < n && i < s.size(); ++k) i = utf8::Next(s, i);
    return i;
}

// Font::BreakLines without a font: fixed advance per code point, same greedy wrapping rules.
void TbBreakNoFont(std::string_view text, float advance, float maxWidth, std::vector<TextLine>& out) {
    constexpr size_t npos = std::string_view::npos;
    out.clear();
    size_t pos = 0;
    for (;;) {
        size_t nl = text.find('\n', pos);
        size_t paraEnd = nl == npos ? text.size() : nl;
        if (maxWidth <= 0.0f) {
            out.push_back({pos, paraEnd, float(CountCodepoints(text.substr(pos, paraEnd - pos))) * advance});
        } else {
            size_t lineBegin = pos, breakEnd = npos, breakNext = npos;
            bool prevSpace = false;
            float x = 0.0f;  // pen position relative to lineBegin
            for (size_t i = pos; i < paraEnd;) {
                size_t next = utf8::Next(text, i);
                if (text[i] == ' ' || text[i] == '\t') {
                    if (!prevSpace) breakEnd = i;
                    breakNext = next;
                    prevSpace = true;
                } else {
                    prevSpace = false;
                    if (x + advance > maxWidth && i > lineBegin) {
                        if (breakEnd != npos && breakEnd > lineBegin) {
                            out.push_back({lineBegin, breakEnd, 0.0f});
                            lineBegin = breakNext;
                        } else {
                            out.push_back({lineBegin, i, 0.0f});
                            lineBegin = i;
                        }
                        breakEnd = breakNext = npos;
                        x = float(CountCodepoints(text.substr(lineBegin, i - lineBegin))) * advance;
                    }
                }
                x += advance;
                i = next;
            }
            out.push_back({lineBegin, paraEnd, 0.0f});
        }
        if (nl == npos) break;
        pos = nl + 1;
    }
}

} // namespace

TextBox::TextBox(std::string text, std::string ph) : placeholder(std::move(ph)), text_(std::move(text)) {
    focusable = true;
    cursor = Cursor::IBeam;
    layout.padding = EdgeInsets(10.0f, 4.0f);
    caret_ = anchor_ = text_.size();
}

float TextBox::FontSize() const { return fontSize > 0.0f ? fontSize : GetTheme().fontSize; }
float TextBox::LineH() const { return TextLineHeight(GetTheme().Font(), FontSize(), Spacing()); }

TextSpacing TextBox::Spacing() const {
    TextSpacing s = spacing ? *spacing : GetTheme().textSpacing;
    s.paragraphSpacing = 0.0f;  // rows have a uniform height in the editor
    return s;
}
Rect TextBox::TextArea() const { return ContentRect(); }

// ===========================================================================
// Layout: the "view" text is what is drawn (password mask, IME composition at the caret)
// ===========================================================================
size_t TextBox::DisplayOffset(size_t src) const {
    src = std::min(src, text_.size());
    size_t v = src;
    if (password) {
        std::string mask;
        utf8::Append(mask, passwordChar);
        v = CountCodepoints(std::string_view(text_).substr(0, src)) * mask.size();
    }
    return v;
}

size_t TextBox::ToView(size_t src) const {
    if (!composing_ || comp_.empty()) return DisplayOffset(src);
    const size_t a = std::min(anchor_, caret_), b = std::max(anchor_, caret_);
    if (src <= b) return DisplayOffset(std::min(src, a));
    return DisplayOffset(src) - (DisplayOffset(b) - DisplayOffset(a)) + compViewBytes_;
}

size_t TextBox::FromView(size_t v) const {
    if (composing_ && !comp_.empty()) {
        const size_t a = std::min(anchor_, caret_), b = std::max(anchor_, caret_);
        const size_t start = DisplayOffset(a);
        if (v >= start + compViewBytes_) v = v - compViewBytes_ + DisplayOffset(b) - start;
        else if (v > start) return a;
    }
    if (!password) return std::min(v, text_.size());
    std::string mask;
    utf8::Append(mask, passwordChar);
    return TbAdvance(text_, 0, v / std::max<size_t>(1, mask.size()));
}

void TextBox::EnsureLayout() {
    const FontPtr& font = GetTheme().Font();
    const float size = FontSize();
    const float width = Wraps() ? std::max(1.0f, TextArea().w - 2.0f) : 0.0f;
    const u32 flags = (password ? 1u : 0u) | (multiline ? 2u : 0u) | (wrap ? 4u : 0u) | (passwordChar << 3);
    const TextSpacing sp = Spacing();
    if (!layoutDirty_ && width == layoutWidth_ && size == layoutSize_ && font.get() == layoutFont_ && flags == layoutFlags_ &&
        sp == layoutSpacing_ && layoutFallbackRevision_ == Font::FallbackRevision())
        return;
    layoutDirty_ = false;
    layoutFlags_ = flags;
    layoutWidth_ = width;
    layoutSize_ = size;
    layoutFallbackRevision_ = Font::FallbackRevision();
    layoutFont_ = font.get();
    layoutSpacing_ = sp;

    if (password) {
        std::string mask;
        utf8::Append(mask, passwordChar);
        view_.clear();
        for (size_t i = 0; i < text_.size(); i = utf8::Next(text_, i)) view_ += mask;
    } else {
        view_ = text_;
    }
    // Preview the replacement only in the layout. Commit arrives via OnTextInput.
    compViewBytes_ = compViewCaret_ = 0;
    if (composing_ && !comp_.empty()) {
        const size_t start = DisplayOffset(std::min(anchor_, caret_));
        const size_t end = DisplayOffset(std::max(anchor_, caret_));
        std::string preview;
        if (password) {
            std::string mask;
            utf8::Append(mask, passwordChar);
            for (size_t i = 0; i < comp_.size(); i = utf8::Next(comp_, i)) {
                if (i < compCaret_) compViewCaret_ += mask.size();
                preview += mask;
            }
        } else {
            preview = comp_;
            compViewCaret_ = compCaret_;
        }
        compViewBytes_ = preview.size();
        view_.replace(start, end - start, preview);
    }

    contentW_ = 0.0f;
    lines_.clear();
    if (multiline && !password) {
        static thread_local std::vector<TextLine> broken;
        if (font) font->BreakLines(view_, size, width, broken, Spacing());
        else TbBreakNoFont(view_, size * kNoFontAdvance, width, broken);
        for (size_t i = 0; i < broken.size(); ++i) {
            if (!Wraps()) contentW_ = std::max(contentW_, broken[i].width);
            Line l;
            l.begin = broken[i].begin;
            l.end = broken[i].end;
            l.next = i + 1 < broken.size() ? broken[i + 1].begin : view_.size() + 1;
            l.hardBreak = i + 1 < broken.size() && l.next > 0 && view_[l.next - 1] == '\n';
            lines_.push_back(l);
        }
    }
    if (lines_.empty()) {
        lines_.push_back({0, view_.size(), view_.size() + 1, false});
        if (!Wraps()) contentW_ = XOfView(view_.size());
    }
}

size_t TextBox::LineOfView(size_t v) const {
    auto it = std::upper_bound(lines_.begin(), lines_.end(), v, [](size_t x, const Line& l) { return x < l.begin; });
    return it == lines_.begin() ? 0 : size_t(it - lines_.begin()) - 1;
}

float TextBox::XOfView(size_t v) const {
    const Line& l = lines_[LineOfView(v)];
    size_t extentEnd = std::min(l.hardBreak ? l.next - 1 : l.next, view_.size());
    v = std::clamp(v, l.begin, extentEnd);
    std::string_view s = std::string_view(view_).substr(l.begin, extentEnd - l.begin);
    if (const FontPtr& font = GetTheme().Font()) return font->CaretOffset(s, FontSize(), v - l.begin, Spacing());
    return float(CountCodepoints(s.substr(0, v - l.begin))) * FontSize() * kNoFontAdvance;
}

size_t TextBox::ViewAt(size_t line, float x) const {
    const Line& l = lines_[std::min(line, lines_.size() - 1)];
    std::string_view s = std::string_view(view_).substr(l.begin, l.end - l.begin);
    if (const FontPtr& font = GetTheme().Font()) return l.begin + std::min(font->HitTest(s, FontSize(), x, Spacing()), s.size());
    long n = std::lround(std::max(0.0f, x) / (FontSize() * kNoFontAdvance));
    return l.begin + TbAdvance(s, 0, size_t(std::max(0L, n)));
}

size_t TextBox::IndexAtPoint(Vec2 p) {
    EnsureLayout();
    Rect area = TextArea();
    Vec2 t = p - area.Pos() + Vec2{scrollX_.Value(), scrollY_.Value()};
    float lh = LineH();
    size_t line = 0;
    if (multiline && lh > 0.0f) line = size_t(std::clamp(std::floor(t.y / lh), 0.0f, float(lines_.size() - 1)));
    return FromView(ViewAt(line, t.x));
}

Vec2 TextBox::CaretPos(size_t src) {
    EnsureLayout();
    size_t v = ToView(src) + (composing_ ? compViewCaret_ : 0);
    return {XOfView(v), float(LineOfView(v)) * LineH()};
}

size_t TextBox::LineCount() {
    EnsureLayout();
    return lines_.size();
}

size_t TextBox::LineOfCaret() {
    EnsureLayout();
    return LineOfView(ToView(caret_));
}

size_t TextBox::LineStart(size_t src) {
    EnsureLayout();
    return FromView(lines_[LineOfView(ToView(src))].begin);
}

size_t TextBox::LineEnd(size_t src) {
    EnsureLayout();
    return FromView(lines_[LineOfView(ToView(src))].end);
}

size_t TextBox::MoveVertical(size_t src, int lines) {
    EnsureLayout();
    size_t v = ToView(src);
    size_t line = LineOfView(v);
    if (preferredX_ < 0.0f) preferredX_ = XOfView(v);
    long target = long(line) + lines;
    if (target < 0) return 0;
    if (target >= long(lines_.size())) return text_.size();
    return FromView(ViewAt(size_t(target), preferredX_));
}

size_t TextBox::WordLeft(size_t from) const {
    if (password) return 0;  // no word structure to reveal
    size_t i = std::min(from, text_.size());
    while (i > 0 && IsSeparator(text_[grapheme::Prev(text_, i)])) i = grapheme::Prev(text_, i);
    while (i > 0 && !IsSeparator(text_[grapheme::Prev(text_, i)])) i = grapheme::Prev(text_, i);
    return i;
}

size_t TextBox::WordRight(size_t from) const {
    if (password) return text_.size();
    size_t i = std::min(from, text_.size());
    while (i < text_.size() && !IsSeparator(text_[i])) i = grapheme::Next(text_, i);
    while (i < text_.size() && IsSeparator(text_[i])) i = grapheme::Next(text_, i);
    return i;
}

// ===========================================================================
// Editing
// ===========================================================================
void TextBox::SetText(std::string text, bool notify) {
    composing_ = false;
    comp_.clear();
    history_.clear();
    historyPos_ = historyBytes_ = 0;
    lastEdit_ = EditKind::None;
    const bool changed = text != text_;
    if (changed) text_ = std::move(text);
    caret_ = anchor_ = text_.size();
    Relayout();
    followCaret_ = true;
    if (notify && changed) Changed();
    else Invalidate();
}

void TextBox::SetCaret(size_t pos, bool extend) {
    if (composing_) Relayout();
    pos = std::min(pos, text_.size());
    while (pos > 0 && pos < text_.size() && (u8(text_[pos]) & 0xC0) == 0x80) --pos;  // code point boundary
    caret_ = grapheme::Floor(text_, pos);
    if (!extend) anchor_ = caret_;
    followCaret_ = true;
    RestartBlink();
    Invalidate();
}

void TextBox::MoveCaret(size_t pos, bool extend) {
    SetCaret(pos, extend);
    lastEdit_ = EditKind::None;
    preferredX_ = -1.0f;
}

void TextBox::SelectAll() {
    if (composing_) Relayout();
    anchor_ = 0;
    caret_ = text_.size();
    lastEdit_ = EditKind::None;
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

void TextBox::Erase(size_t from, size_t to) {
    text_.erase(from, to - from);
    caret_ = anchor_ = from;
}

std::string TextBox::Clamped(std::string_view s, bool replaceAll) const {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '\r') continue;
        out += (c == '\n' && !multiline) ? ' ' : c;
    }
    if (maxLength > 0) {
        size_t have = replaceAll ? 0 : CountCodepoints(text_) - CountCodepoints(SelectedText());
        size_t room = have < maxLength ? maxLength - have : 0;
        out.resize(TbAdvance(out, 0, room));
    }
    return out;
}

// Records the state before an edit. Consecutive typing (word by word) and consecutive
// erasing at the caret form one undo step.
void TextBox::BeginEdit(EditKind kind) {
    bool coalesce = kind != EditKind::Other && kind == lastEdit_ && caret_ == lastEditCaret_ && !HasSelection();
    while (CanRedo()) {
        historyBytes_ -= history_.back().text.size();
        history_.pop_back();
    }
    if (!coalesce) {
        if (!undoLimit || !undoByteLimit || text_.size() > undoByteLimit) {
            // An unrecorded edit breaks the chain. Avoid copying a document larger than the budget.
            history_.clear();
            historyPos_ = historyBytes_ = 0;
        } else {
            // Recycle a discarded buffer before allocating another document-sized snapshot.
            Snapshot state;
            while (history_.size() >= undoLimit || historyBytes_ > undoByteLimit - text_.size()) {
                historyBytes_ -= history_.front().text.size();
                state = std::move(history_.front());
                history_.pop_front();
                --historyPos_;
            }
            state.text = text_;
            state.caret = caret_;
            state.anchor = anchor_;
            history_.push_back(std::move(state));
            historyBytes_ += text_.size();
            ++historyPos_;
        }
    }
    TrimHistory();
    lastEdit_ = kind;
}

void TextBox::InsertText(std::string_view s) {
    if (readOnly) return;
    std::string insert = Clamped(s);
    if (insert.empty() && !HasSelection()) return;
    BeginEdit(EditKind::Other);
    DeleteSelection();
    text_.insert(caret_, insert);
    caret_ += insert.size();
    anchor_ = caret_;
    Changed();
}

void TextBox::TrimHistory() {
    // Drop the farthest states first, preserving contiguous undo and redo sequences.
    while (!history_.empty() && (!undoByteLimit || historyBytes_ > undoByteLimit || history_.size() > undoLimit)) {
        if (historyPos_ > history_.size() - historyPos_) {
            historyBytes_ -= history_.front().text.size();
            history_.pop_front();
            --historyPos_;
        } else {
            historyBytes_ -= history_.back().text.size();
            history_.pop_back();
        }
    }
}

void TextBox::RestoreHistory(bool redo) {
    TrimHistory();
    if (composing_ || !(redo ? CanRedo() : CanUndo())) return;
    Snapshot& state = history_[redo ? historyPos_++ : --historyPos_];
    historyBytes_ -= state.text.size();
    state.text.swap(text_);
    historyBytes_ += state.text.size();
    std::swap(state.caret, caret_);
    std::swap(state.anchor, anchor_);
    TrimHistory();
    lastEdit_ = EditKind::None;
    Changed();
}

void TextBox::Undo() { RestoreHistory(false); }
void TextBox::Redo() { RestoreHistory(true); }

void TextBox::Changed() {
    // An edit can join two previously separate clusters.
    if (!HasSelection() && !grapheme::Boundary(text_, caret_))
        caret_ = anchor_ = grapheme::Next(text_, caret_);
    Relayout();
    followCaret_ = true;
    preferredX_ = -1.0f;
    lastEditCaret_ = caret_;
    RestartBlink();
    Invalidate();
    if (onChange) onChange(text_);
}

void TextBox::RestartBlink() {
    if (Context* ctx = GetContext()) blinkStart_ = ctx->Time();
}

void TextBox::OnFocusChanged(bool focused) {
    dragging_ = false;
    lastEdit_ = EditKind::None;
    if (focused) {
        RestartBlink();
        if (IsFocusVisible() && !multiline) SelectAll();  // tabbing into a field selects its content
        followCaret_ = true;
    } else {
        anchor_ = caret_;
        if (composing_) {
            composing_ = false;
            comp_.clear();
            Relayout();
        }
    }
}

// ===========================================================================
// Frame
// ===========================================================================
void TextBox::OnUpdate(float) {
    const Theme& t = GetTheme();
    state_.Update(*this);
    focusGlow_.Set(IsFocused() ? 1.0f : 0.0f, Transition(t.duration, Easing::OutCubic()));
    EnsureLayout();

    Vec2 c = CaretPos(caret_);
    if (!caretInit_) {
        caretX_.Snap(c.x);
        caretY_.Snap(c.y);
        caretInit_ = true;
    } else {
        caretX_.Set(c.x, Spring::FromResponse(0.09f, 1.0f));
        caretY_.Set(c.y, Spring::FromResponse(0.09f, 1.0f));
    }

    // Keep the caret inside the visible area (only after it moved while focused: the wheel scrolls freely).
    Rect area = TextArea();
    float lh = LineH();
    float sx = scrollX_.Target(), sy = scrollY_.Target();
    if (followCaret_ && !IsFocused()) followCaret_ = false;  // an idle field keeps showing its start
    if (followCaret_ && area.w > 0.0f) {
        if (!Wraps()) {
            if (c.x - sx > area.w - 2.0f) sx = c.x - area.w + 2.0f;
            if (c.x - sx < 0.0f) sx = c.x;
        }
        if (multiline) {
            if (c.y + lh - sy > area.h) sy = c.y + lh - area.h;
            if (c.y - sy < 0.0f) sy = c.y;
        }
        followCaret_ = false;
    }
    sx = Wraps() ? 0.0f : std::clamp(sx, 0.0f, std::max(0.0f, contentW_ - area.w + 2.0f));
    sy = multiline ? std::clamp(sy, 0.0f, std::max(0.0f, float(lines_.size()) * lh - area.h)) : 0.0f;
    scrollX_.Set(sx, t.springFast);
    scrollY_.Set(sy, t.spring);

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
    float lh = LineH();
    float h = std::max(lh, t.controlHeight - layout.padding.VerticalSum());
    if (multiline) h = std::max(h, lh * float(std::max(1, visibleLines)));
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

    if (frameless) {
        // The owning control draws the frame.
    } else if (style.IsEmpty()) {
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

    EnsureLayout();
    const FontPtr& font = t.Font();
    const float size = FontSize();
    const float lh = LineH();
    Rect area = TextArea();
    // Single line: vertically centered. Multiline: from the top, scrolled.
    float y0 = multiline ? area.y - scrollY_.Value() : area.y + (area.h - lh) * 0.5f;
    float x0 = area.x - scrollX_.Value();
    dl.PushClipRect(area.Expanded(Vec2{1.5f, multiline ? 2.0f : 0.0f}));

    size_t first = 0, last = lines_.size() - 1;
    if (multiline && lh > 0.0f) {
        first = size_t(std::clamp(std::floor((area.y - y0) / lh), 0.0f, float(lines_.size() - 1)));
        last = size_t(std::clamp(std::ceil((area.Bottom() - y0) / lh), 0.0f, float(lines_.size() - 1)));
    }
    auto lineExtent = [&](const Line& l) { return std::min(l.hardBreak ? l.next - 1 : l.next, view_.size()); };
    // Highlights a view range [a, b) line by line (selection, composition).
    auto spans = [&](size_t a, size_t b, auto&& fn) {
        for (size_t i = first; i <= last; ++i) {
            const Line& l = lines_[i];
            size_t e = lineExtent(l);
            size_t s0 = std::max(a, l.begin), s1 = std::min(b, e);
            if (s0 > s1 || (s0 == s1 && b <= e)) continue;
            float xa = XOfView(s0), xb = XOfView(s1);
            if (b > e && l.hardBreak) xb += size * 0.3f;  // the selected line break
            fn(Rect{x0 + xa, y0 + float(i) * lh, xb - xa, lh});
        }
    };

    if (HasSelection()) {
        Color sel = t.selection.MultiplyAlpha(IsFocused() ? 1.0f : 0.5f);
        spans(ToView(std::min(anchor_, caret_)), ToView(std::max(anchor_, caret_)),
              [&](const Rect& rr) { dl.FillRect(rr, sel, CornerRadii(2.0f)); });
    }
    const TextSpacing sp = Spacing();
    if (font) {
        // Each row is drawn as a one-line block of height `lh` (the glyphs centered in it).
        if (!view_.empty()) {
            Color color = IsEnabled() ? t.text : t.textDisabled;
            for (size_t i = first; i <= last; ++i) {
                const Line& l = lines_[i];
                if (l.end > l.begin)
                    dl.Text(font, size, Vec2{x0, y0 + float(i) * lh}, std::string_view(view_).substr(l.begin, l.end - l.begin),
                            color, sp);
            }
        } else if (!placeholder.empty()) {
            dl.Text(font, size, Vec2{area.x, y0}, placeholder, t.textMuted.MultiplyAlpha(0.8f), sp);
        }
    }
    if (composing_ && !comp_.empty()) {
        size_t c = ToView(caret_);
        spans(c, c + compViewBytes_, [&](const Rect& rr) {
            dl.FillRect(rr, t.accent.WithAlpha(0.10f), CornerRadii(2.0f));
            dl.FillRect({rr.x, rr.Bottom() - 2.0f, rr.w, 1.5f}, t.text.WithAlpha(0.85f));
        });
    }
    if (IsFocused() && !readOnly) {
        double elapsed = GetContext() ? GetContext()->Time() - blinkStart_ : 0.0;
        bool on = composing_ || std::fmod(std::max(0.0, elapsed), kBlinkPeriod) < kBlinkPeriod * 0.5;
        // The caret spans the glyphs, not the whole row: a tall line height would stretch it.
        const float caretH = std::min(lh, TextLineHeight(font, size)) - 2.0f;
        const float caretY = y0 + caretY_.Value() + (lh - caretH) * 0.5f;
        if (on) dl.FillRect({x0 + caretX_.Value() - 0.75f, caretY, 1.5f, caretH}, t.accent, CornerRadii(0.75f));
    }
    dl.PopClipRect();

    // Vertical scroll indicator.
    float contentH = float(lines_.size()) * lh;
    if (multiline && contentH > area.h + 0.5f && area.h > 0.0f) {
        float trackH = r.h - 8.0f;
        float thumbH = std::max(18.0f, trackH * area.h / contentH);
        float maxScroll = contentH - area.h;
        float ty = r.y + 4.0f + (trackH - thumbH) * std::clamp(scrollY_.Value() / maxScroll, 0.0f, 1.0f);
        dl.FillRect({r.Right() - 6.0f, ty, 3.0f, thumbH}, t.textMuted.WithAlpha(0.25f + 0.25f * hover), CornerRadii(1.5f));
    }
    if (alpha < 1.0f) dl.PopOpacity();
}

// ===========================================================================
// Input
// ===========================================================================
bool TextBox::OnMouseDown(const MouseEvent& e) {
    if (e.button != MouseButton::Left) return false;
    size_t idx = grapheme::Floor(text_, IndexAtPoint(e.pos));
    lastEdit_ = EditKind::None;
    preferredX_ = -1.0f;
    if (e.clickCount >= 3 || (e.clickCount == 2 && password)) {
        if (multiline && !password) {
            anchor_ = grapheme::Floor(text_, LineStart(idx));
            caret_ = grapheme::Floor(text_, LineEnd(idx));
        } else {
            SelectAll();
        }
        Invalidate();
    } else if (e.clickCount == 2) {
        size_t a = idx, b = idx;
        while (a > 0 && !IsSeparator(text_[grapheme::Prev(text_, a)])) a = grapheme::Prev(text_, a);
        while (b < text_.size() && !IsSeparator(text_[b])) b = grapheme::Next(text_, b);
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
    SetCaret(IndexAtPoint(e.pos), true);
    return true;
}

bool TextBox::OnMouseUp(const MouseEvent&) {
    dragging_ = false;
    return true;
}

bool TextBox::OnMouseWheel(const MouseEvent& e) {
    if (!multiline || e.wheel.y == 0.0f) return false;
    EnsureLayout();
    float lh = LineH();
    float maxScroll = std::max(0.0f, float(lines_.size()) * lh - TextArea().h);
    if (maxScroll <= 0.0f) return false;
    float target = std::clamp(scrollY_.Target() - e.wheel.y * lh * 3.0f, 0.0f, maxScroll);
    if (target == scrollY_.Target()) return false;  // at the edge: let an outer scroll view take it
    scrollY_.Set(target, GetTheme().spring);
    Invalidate();
    return true;
}

bool TextBox::OnKeyDown(const KeyEvent& e) {
    const bool ctrl = e.mods.ctrl, shift = e.mods.shift;
    IPlatformServices* platform = GetContext() ? GetContext()->PlatformServices() : nullptr;
    auto pageLines = [&] {
        float lh = LineH();
        return lh > 0.0f ? std::max(1, int(TextArea().h / lh) - 1) : 1;
    };
    switch (e.key) {
    case Key::Left:
        if (HasSelection() && !shift) MoveCaret(std::min(caret_, anchor_), false);
        else MoveCaret(ctrl ? WordLeft(caret_) : grapheme::Prev(text_, caret_), shift);
        return true;
    case Key::Right:
        if (HasSelection() && !shift) MoveCaret(std::max(caret_, anchor_), false);
        else MoveCaret(ctrl ? WordRight(caret_) : grapheme::Next(text_, caret_), shift);
        return true;
    case Key::Up:
    case Key::Down:
    case Key::PageUp:
    case Key::PageDown: {
        if (!multiline) return false;  // single line: free for directional focus navigation
        int n = (e.key == Key::Up || e.key == Key::Down) ? 1 : pageLines();
        if (e.key == Key::Up || e.key == Key::PageUp) n = -n;
        SetCaret(MoveVertical(caret_, n), shift);  // keeps preferredX_ (the goal column)
        lastEdit_ = EditKind::None;
        return true;
    }
    case Key::Home: MoveCaret(ctrl || !multiline ? 0 : LineStart(caret_), shift); return true;
    case Key::End: MoveCaret(ctrl || !multiline ? text_.size() : LineEnd(caret_), shift); return true;
    case Key::Backspace:
        if (readOnly) return true;
        if (HasSelection()) {
            BeginEdit(EditKind::Other);
            DeleteSelection();
        } else if (caret_ > 0) {
            BeginEdit(EditKind::Erase);
            Erase(ctrl ? WordLeft(caret_) : grapheme::Prev(text_, caret_), caret_);
        } else {
            return true;
        }
        Changed();
        return true;
    case Key::Delete:
        if (readOnly) return true;
        if (HasSelection()) {
            BeginEdit(EditKind::Other);
            DeleteSelection();
        } else if (caret_ < text_.size()) {
            BeginEdit(EditKind::Other);
            Erase(caret_, ctrl ? WordRight(caret_) : grapheme::Next(text_, caret_));
        } else {
            return true;
        }
        Changed();
        return true;
    case Key::A:
        if (!ctrl) return false;
        SelectAll();
        return true;
    case Key::C:
    case Key::X:
        if (!ctrl) return false;
        if (password) return true;  // never put a password on the clipboard
        if (HasSelection() && platform) platform->SetClipboardText(SelectedText());
        if (e.key == Key::X && HasSelection() && !readOnly) {
            BeginEdit(EditKind::Other);
            DeleteSelection();
            Changed();
        }
        return true;
    case Key::V:
        if (!ctrl) return false;
        if (platform && !readOnly) InsertText(platform->GetClipboardText());
        return true;
    case Key::Z:
        if (!ctrl) return false;
        if (readOnly) return true;
        if (shift) Redo();
        else Undo();
        return true;
    case Key::Y:
        if (!ctrl) return false;
        if (!readOnly) Redo();
        return true;
    case Key::Enter:
        if (multiline && !ctrl) {
            if (!readOnly) InsertText("\n");
            return true;
        }
        if (onSubmit) onSubmit(text_);
        return true;
    default: return false;
    }
}

bool TextBox::OnTextInput(u32 codepoint) {
    if (readOnly) return true;
    std::string s;
    utf8::Append(s, codepoint);
    std::string insert = Clamped(s);
    if (insert.empty() && !HasSelection()) return true;
    // Typing coalesces into one undo step per word: a new step starts at the first
    // character after a space.
    bool space = TbIsSpace(s[0]);
    if (!space && lastTypedSpace_ && lastEdit_ == EditKind::Typing) lastEdit_ = EditKind::None;
    lastTypedSpace_ = space;
    BeginEdit(HasSelection() ? EditKind::Other : EditKind::Typing);
    if (lastEdit_ == EditKind::Other) lastEdit_ = EditKind::Typing;  // later keystrokes join this step
    DeleteSelection();
    text_.insert(caret_, insert);
    caret_ += insert.size();
    anchor_ = caret_;
    Changed();
    return true;
}

bool TextBox::OnComposition(const CompositionEvent& e) {
    if (readOnly) return true;
    switch (e.type) {
    case CompositionEvent::Type::Start:
        composing_ = true;
        comp_.clear();
        compCaret_ = 0;
        break;
    case CompositionEvent::Type::Update:
        composing_ = true;
        comp_ = e.text;
        compCaret_ = std::min(e.caret, comp_.size());
        break;
    case CompositionEvent::Type::End:
        composing_ = false;
        comp_.clear();
        compCaret_ = 0;
        break;
    }
    Relayout();
    followCaret_ = true;
    RestartBlink();
    Invalidate();
    return true;
}

bool TextBox::TextInputCaret(Rect& screenRect) const {
    if (readOnly) return false;
    auto* self = const_cast<TextBox*>(this);  // layout cache only
    Vec2 c = self->CaretPos(caret_);
    Rect area = TextArea();
    float lh = LineH();
    float y = multiline ? area.y - scrollY_.Target() + c.y : area.y + (area.h - lh) * 0.5f;
    Rect local{area.x - scrollX_.Target() + c.x, y, 1.5f, lh};
    screenRect = LocalToScreen().ApplyBounds(local);
    return true;
}

} // namespace ideX::ui
