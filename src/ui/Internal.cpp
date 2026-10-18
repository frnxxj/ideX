#include "Internal.h"

namespace ideX::ui {

Vec2 MeasureText(const FontPtr& font, float size, std::string_view text, float maxWidth) {
    if (!font) return {0.0f, size * 1.3f};
    if (text.empty()) return {0.0f, font->LineHeight(size)};
    return font->Measure(text, size, maxWidth);
}

float LineHeight(const FontPtr& font, float size) { return font ? font->LineHeight(size) : size * 1.3f; }

void DrawTextIn(DrawList& dl, const FontPtr& font, float size, const Rect& box, std::string_view text, const Paint& paint,
                TextAlign align, TextVAlign valign, bool wrap, bool ellipsis) {
    if (!font || text.empty() || paint.IsFullyTransparent()) return;
    TextOptions o;
    o.align = align;
    o.valign = valign;
    o.wrap = wrap;
    o.ellipsis = ellipsis;
    dl.Text(font, size, box, text, paint, o);
}

void DrawFocusRing(DrawList& dl, const Rect& r, const CornerRadii& radii, const Theme& theme, float alpha) {
    if (alpha <= 0.01f) return;
    float w = theme.focusRingWidth;
    CornerRadii outer = radii + CornerRadii(w + 1.0f);
    dl.StrokeRect(r.Expanded(w + 1.0f), theme.focusRing.MultiplyAlpha(alpha), w, outer, StrokeAlign::Inside);
}

} // namespace ideX::ui
