#pragma once

#include "ideX/render/DrawList.h"
#include "ideX/ui/Theme.h"

#include <string_view>

// Private helpers shared by the UI implementation files.
namespace ideX::ui {

// Starts a new layout pass: invalidates the per-pass measure caches of all widgets.
void BeginLayoutPass();

// Null-font-safe text helpers (the UI works without fonts, it just shows no text). Measuring and drawing
// go through a per-thread cache of TextLayouts, so text that does not change is laid out once.
const TextLayout& CachedTextLayout(const FontPtr& font, float size, std::string_view text, float maxWidth = 0.0f,
                                   const TextSpacing& spacing = {});
Vec2 MeasureText(const FontPtr& font, float size, std::string_view text, float maxWidth = 0.0f,
                 const TextSpacing& spacing = {});
// Height of one line box (the spacing's line height; the font's own for LineHeight::Auto).
float TextLineHeight(const FontPtr& font, float size, const TextSpacing& spacing = {});
void DrawTextIn(DrawList& dl, const FontPtr& font, float size, const Rect& box, std::string_view text, const Paint& paint,
                TextAlign align = TextAlign::Left, TextVAlign valign = TextVAlign::Center, bool wrap = false,
                bool ellipsis = false, const TextSpacing& spacing = {});

// Keyboard focus ring around `r` (alpha 0..1 for fading).
void DrawFocusRing(DrawList& dl, const Rect& r, const CornerRadii& radii, const Theme& theme, float alpha);

} // namespace ideX::ui
