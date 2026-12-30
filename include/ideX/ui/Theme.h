#pragma once

#include "ideX/anim/Easing.h"
#include "ideX/anim/Spring.h"
#include "ideX/core/Color.h"
#include "ideX/render/Font.h"

namespace ideX::ui {

// ---------------------------------------------------------------------------
// Theme: colors, metrics, fonts and motion shared by all built-in widgets.
//
// Widgets read the theme of their Context every frame and animate towards it,
// so switching themes (ctx.SetTheme(Theme::Light())) cross-fades the whole UI.
// ---------------------------------------------------------------------------
struct Theme {
    bool dark = true;

    // --- Colors ---------------------------------------------------------------------
    Color accent;          // primary brand color
    Color accentHover;
    Color accentPressed;
    Color onAccent;        // text / icons on accent fills

    Color background;      // window background
    Color surface;         // panels, cards
    Color surfaceRaised;   // popups, windows, menus
    Color control;         // secondary button / input fill
    Color controlHover;
    Color controlPressed;
    Color track;           // slider / progress / toggle track
    Color border;
    Color borderStrong;
    Color text;
    Color textMuted;
    Color textDisabled;
    Color focusRing;
    Color selection;       // text selection highlight
    Color hoverOverlay;    // subtle highlight for list items / ghost buttons
    Color shadow;
    Color tooltipBackground;
    Color tooltipText;
    Color danger;
    Color success;
    Color warning;

    // --- Metrics ----------------------------------------------------------------------
    float radiusSmall = 4.0f;
    float radius = 6.0f;
    float radiusLarge = 10.0f;
    float borderWidth = 1.0f;
    float controlHeight = 32.0f;
    float controlPaddingX = 12.0f;
    float spacing = 8.0f;
    float focusRingWidth = 2.0f;
    float scrollbarWidth = 6.0f;
    float dragThreshold = 4.0f;  // DIPs the mouse moves with the button held before a drag and drop starts

    // --- Typography ---------------------------------------------------------------------
    FontPtr font;       // nullptr = Font::Default()
    FontPtr fontBold;   // nullptr = font
    FontPtr fontMono;   // nullptr = font
    float fontSize = 14.0f;
    float fontSizeSmall = 12.0f;
    float fontSizeLarge = 17.0f;
    float fontSizeTitle = 24.0f;
    // Line height, letter spacing and paragraph spacing of body text: the default for Label and TextBox
    // (each can override it with its own `spacing`). Controls (buttons, menus, tabs, ...) keep the font's
    // metrics so their sizes stay compact.
    TextSpacing textSpacing;

    // --- Motion ---------------------------------------------------------------------------
    Spring springFast = Spring::Snappy();   // hover / press feedback
    Spring spring = Spring::Default();      // general movement
    Spring springBouncy = Spring::Bouncy(); // playful elements (toggle knob, checks)
    Spring springGentle = Spring::Gentle(); // large surfaces (popups, windows)
    float durationFast = 0.12f;
    float duration = 0.22f;
    Easing easing = Easing::Standard();
    float tooltipDelay = 0.55f;

    // Font helpers (fall back to Font::Default()).
    const FontPtr& Font() const;
    const FontPtr& BoldFont() const;
    const FontPtr& MonoFont() const;

    static Theme Dark(Color accent = Color::Hex(0x5B8CFFu));
    static Theme Light(Color accent = Color::Hex(0x3B6FF5u));
    // Recomputes the accent-derived colors (hover/pressed/on-accent/focus/selection).
    void SetAccent(Color accent);
};

} // namespace ideX::ui
