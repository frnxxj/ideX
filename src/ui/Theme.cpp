#include "ideX/ui/Theme.h"

namespace ideX::ui {

const FontPtr& Theme::Font() const { return font ? font : ideX::Font::Default(); }
const FontPtr& Theme::BoldFont() const { return fontBold ? fontBold : Font(); }
const FontPtr& Theme::MonoFont() const { return fontMono ? fontMono : Font(); }

void Theme::SetAccent(Color a) {
    accent = a;
    // Perceptual adjustments keep hover / pressed states consistent for any hue.
    Oklch lch = a.ToOklch();
    float hoverL = dark ? 0.06f : -0.05f;
    accentHover = Color(Oklch{Saturate(lch.L + hoverL), lch.C, lch.h, a.a});
    accentPressed = Color(Oklch{Saturate(lch.L - 0.07f), lch.C, lch.h, a.a});
    onAccent = a.ContrastingText();
    focusRing = a.WithAlpha(0.65f);
    selection = a.WithAlpha(dark ? 0.40f : 0.28f);
}

Theme Theme::Dark(Color accentColor) {
    Theme t;
    t.dark = true;
    t.background = Color::Hex(0x0F1115u);
    t.surface = Color::Hex(0x171A21u);
    t.surfaceRaised = Color::Hex(0x1E222Bu);
    t.control = Color::Hex(0x262B36u);
    t.controlHover = Color::Hex(0x2E3441u);
    t.controlPressed = Color::Hex(0x232833u);
    t.track = Color::Hex(0x2C323Eu);
    t.border = Color::White(0.08f);
    t.borderStrong = Color::White(0.16f);
    t.text = Color::Hex(0xE8EAEFu);
    t.textMuted = Color::Hex(0x9AA1AFu);
    t.textDisabled = Color::Hex(0x5C6370u);
    t.hoverOverlay = Color::White(0.06f);
    t.shadow = Color::Black(0.45f);
    t.tooltipBackground = Color::Hex(0x2A2F3Au);
    t.tooltipText = Color::Hex(0xF1F3F7u);
    t.danger = Color::Hex(0xF2555Au);
    t.success = Color::Hex(0x3CCB7Fu);
    t.warning = Color::Hex(0xF5B841u);
    t.SetAccent(accentColor);
    return t;
}

Theme Theme::Light(Color accentColor) {
    Theme t;
    t.dark = false;
    t.background = Color::Hex(0xF4F5F8u);
    t.surface = Color::Hex(0xFFFFFFu);
    t.surfaceRaised = Color::Hex(0xFFFFFFu);
    t.control = Color::Hex(0xECEEF2u);
    t.controlHover = Color::Hex(0xE2E5EBu);
    t.controlPressed = Color::Hex(0xD7DBE3u);
    t.track = Color::Hex(0xDDE1E8u);
    t.border = Color::Black(0.09f);
    t.borderStrong = Color::Black(0.18f);
    t.text = Color::Hex(0x1A1D24u);
    t.textMuted = Color::Hex(0x5F6673u);
    t.textDisabled = Color::Hex(0xA6ACB8u);
    t.hoverOverlay = Color::Black(0.05f);
    t.shadow = Color::Black(0.16f);
    t.tooltipBackground = Color::Hex(0x22262Fu);
    t.tooltipText = Color::Hex(0xF4F5F8u);
    t.danger = Color::Hex(0xE5484Du);
    t.success = Color::Hex(0x2BA56Au);
    t.warning = Color::Hex(0xD9930Du);
    t.SetAccent(accentColor);
    return t;
}

} // namespace ideX::ui
