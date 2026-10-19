#include "ideX/ui/Style.h"

#include <algorithm>
#include <cmath>

namespace ideX::ui {

bool BoxStyle::IsEmpty() const {
    if (opacity <= 0.0f) return true;
    for (const Paint& p : fills)
        if (!p.IsFullyTransparent()) return false;
    if (strokeWidth > 0.0f && !stroke.IsFullyTransparent()) return false;
    if (!shadows.Empty() || backdropBlur > 0.0f || noise.opacity > 0.0f) return false;
    return true;
}

float BoxStyle::VisualExtent() const {
    float e = 0.0f;
    for (const ShadowDesc& s : shadows) {
        if (s.inset) continue;
        float reach = s.blur + std::max(0.0f, s.spread) + std::max(std::fabs(s.offset.x), std::fabs(s.offset.y));
        e = std::max(e, reach);
    }
    if (strokeWidth > 0.0f && strokeAlign != StrokeAlign::Inside)
        e = std::max(e, strokeAlign == StrokeAlign::Outside ? strokeWidth : strokeWidth * 0.5f);
    return e + layerBlur * 2.0f;
}

BoxStyle BoxStyle::Glass(float r, bool dark) {
    BoxStyle s;
    s.radius = r;
    s.backdropBlur = 24.0f;
    if (dark) {
        s.Fill(Color::Hex(0x1A1E27u).WithAlpha(0.55f));
        s.Fill(Paint::Vertical(Color::White(0.08f), Color::White(0.02f)));
        s.Stroke(Paint::Vertical(Color::White(0.22f), Color::White(0.06f)), 1.0f);
        s.Shadow({{0.0f, 16.0f}, 40.0f, 0.0f, Color::Black(0.40f)});
    } else {
        s.Fill(Color::White(0.55f));
        s.Fill(Paint::Vertical(Color::White(0.35f), Color::White(0.10f)));
        s.Stroke(Paint::Vertical(Color::White(0.85f), Color::White(0.35f)), 1.0f);
        s.Shadow({{0.0f, 16.0f}, 40.0f, 0.0f, Color::Black(0.14f)});
    }
    s.Noise(0.035f);
    return s;
}

BoxStyle BoxStyle::Card(Color fill, float r, Color border, float elevation) {
    BoxStyle s;
    s.radius = r;
    s.Fill(fill);
    if (border.a > 0.0f) s.Stroke(border, 1.0f);
    if (elevation > 0.0f) AddElevation(s, elevation);
    return s;
}

void AddElevation(BoxStyle& style, float level, Color shadowColor) {
    if (level <= 0.0f) return;
    float a = std::min(level, 5.0f);
    // Key light: offset and blurred; ambient: tight and soft.
    style.Shadow({{0.0f, 1.0f + a * 2.5f}, 2.0f + a * 6.0f, -a * 0.5f, shadowColor.MultiplyAlpha(0.10f + a * 0.035f)});
    style.Shadow({{0.0f, 0.5f * a}, 1.0f + a, 0.0f, shadowColor.MultiplyAlpha(0.08f + a * 0.01f)});
}

void DrawBox(DrawList& dl, const Rect& rect, const BoxStyle& s) {
    if (s.opacity <= 0.0f || rect.IsEmpty()) return;
    CornerRadii radii = s.radius.Fitted(rect.w, rect.h);

    bool layer = s.layerBlur > 0.0f || s.blend != BlendMode::Normal;
    bool fade = !layer && s.opacity < 1.0f;
    if (layer) {
        LayerDesc d;
        d.opacity = s.opacity;
        d.blend = s.blend;
        d.blur = s.layerBlur;
        d.bounds = rect.Expanded(s.VisualExtent() + 2.0f);
        dl.PushLayer(d);
    } else if (fade) {
        dl.PushOpacity(s.opacity);
    }

    // 1. Drop shadows.
    for (const ShadowDesc& sh : s.shadows)
        if (!sh.inset) dl.Shadow(rect, radii, sh);
    // 2. Background blur.
    if (s.backdropBlur > 0.0f) dl.BackdropBlur(rect, s.backdropBlur, radii);
    // 3. Fills, bottom to top.
    for (const Paint& p : s.fills)
        if (!p.IsFullyTransparent()) dl.FillRect(rect, p, radii);
    // 4. Grain.
    if (s.noise.opacity > 0.0f) dl.Noise(rect, s.noise, radii);
    // 5. Inner shadows.
    for (const ShadowDesc& sh : s.shadows)
        if (sh.inset) dl.Shadow(rect, radii, sh);
    // 6. Stroke.
    if (s.strokeWidth > 0.0f && !s.stroke.IsFullyTransparent())
        dl.StrokeRect(rect, s.stroke, s.strokeWidth, radii, s.strokeAlign);

    if (layer) dl.PopLayer();
    else if (fade) dl.PopOpacity();
}

} // namespace ideX::ui
