#include "ideX/ui/widgets/Label.h"

#include "../Internal.h"

namespace ideX::ui {

Label::Label(std::string t, Role r) : text(std::move(t)), role(r) { hitTestVisible = false; }

float Label::ResolvedFontSize() const {
    if (fontSize > 0.0f) return fontSize;
    const Theme& t = GetTheme();
    switch (role) {
    case Role::Small: return t.fontSizeSmall;
    case Role::Large: return t.fontSizeLarge;
    case Role::Title: return t.fontSizeTitle;
    default: return t.fontSize;
    }
}

const FontPtr& Label::ResolvedFont() const {
    if (font) return font;
    const Theme& t = GetTheme();
    return role == Role::Title || role == Role::Large ? t.BoldFont() : t.Font();
}

const TextSpacing& Label::ResolvedSpacing() const { return spacing ? *spacing : GetTheme().textSpacing; }

void Label::OnUpdate(float) {
    const Theme& t = GetTheme();
    Color target = color ? *color : (role == Role::Muted || role == Role::Small ? t.textMuted : t.text);
    if (!IsEnabled()) target = t.textDisabled;
    if (!colorInit_) {
        color_.Snap(target);
        colorInit_ = true;
    } else {
        color_.Set(target, Transition(t.duration, Easing::OutCubic()));
    }
}

Vec2 Label::OnMeasure(Vec2 available) {
    const FontPtr& resolved = ResolvedFont();
    const float size = ResolvedFontSize();
    const TextSpacing& sp = ResolvedSpacing();
    if (!resolved) return {0.0f, sp.lineHeight.Resolve(size, size * 1.3f)};
    layout_.Update(resolved, size, text, wrap ? available.x : 0.0f, sp);
    Vec2 s = layout_.Extent();
    if (maxLines && layout_.Lines().size() > maxLines)
        s.y = layout_.Lines()[maxLines - 1].top + layout_.LineHeight();
    if (ellipsis && available.x < s.x) s.x = available.x;
    return s;
}

void Label::OnPaint(DrawList& dl) {
    Widget::OnPaint(dl);
    const FontPtr& resolved = ResolvedFont();
    if (!resolved || text.empty()) return;
    const Rect box = ContentRect();
    const float size = ResolvedFontSize();
    const float wrapWidth = wrap && box.w > 0.0f ? box.w : 0.0f;
    const TextSpacing& sp = ResolvedSpacing();
    // Greedy wrapping gives the same lines for any width between the widest line and the width the
    // layout was wrapped at, so the measured layout is reused when the box is a little narrower.
    const bool reuse = wrapWidth > 0.0f && layout_.Matches(resolved, size, text, layout_.MaxWidth(), sp) &&
                       layout_.MaxWidth() >= wrapWidth && layout_.Extent().x <= wrapWidth;
    if (!reuse) layout_.Update(resolved, size, text, wrapWidth, sp);
    TextOptions o;
    o.align = align;
    o.valign = valign;
    o.wrap = wrap;
    o.ellipsis = ellipsis;
    o.maxLines = maxLines;
    dl.Text(layout_, box, color_.Value(), o);
}

} // namespace ideX::ui
