#pragma once

#include "ideX/render/Font.h"

#include <string>
#include <string_view>

namespace ideX::win32 {

// Full path of an installed font file (the system font folder, then the per-user one), or "" when
// it is not installed. Example: SystemFontPath("segoeui.ttf").
std::string SystemFontPath(std::string_view fileName);

struct SystemFonts {
    FontPtr ui;     // Segoe UI (regular), with the fallbacks below attached
    FontPtr icons;  // Segoe Fluent Icons (Windows 11) or Segoe MDL2 Assets (Windows 10), may be null
};

// Loads Segoe UI and attaches fallbacks: the icon font (Segoe Fluent Icons / MDL2 Assets), Segoe UI
// Symbol and Segoe UI Emoji (monochrome outlines). With `setDefault` the UI font becomes Font::Default().
SystemFonts LoadSystemFonts(bool setDefault = true);

// Attaches CJK fallbacks to `font` (IME input, Asian text): Yu Gothic UI (Japanese), Microsoft YaHei UI
// (Simplified Chinese) and Malgun Gothic (Korean). Opt-in: each face is a 13-20 MB file kept in memory.
// Returns the number of fallbacks attached.
int AddCjkFallbacks(const FontPtr& font, bool japanese = true, bool chinese = true, bool korean = true);

} // namespace ideX::win32
