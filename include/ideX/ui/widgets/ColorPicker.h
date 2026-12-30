#pragma once

#include "ControlState.h"

#include <memory>
#include <string>
#include <string_view>

namespace ideX::ui {

class Button;
class ComboBox;
class Menu;
class TextBox;

// How a ColorPicker shows (and copies) its color.
enum class ColorFormat : u8 {
    Hex,    // #915151 / #91515180
    Rgb,    // 145, 81, 81        rgb(145 81 81)
    Hsl,    // 0, 28%, 44%        hsl(0 28% 44%)
    Hsv,    // 0, 44%, 57%        hsv(0 44% 57%)
    Oklch,  // 52.4%, 0.090, 22.3 oklch(52.4% 0.090 22.3)
    Count
};

// "HEX", "RGB", "HSL", "HSV", "OKLCH".
const char* ColorFormatName(ColorFormat format);
// The color as text. `css`: the CSS function form (rgb(...), hsl(...), ...) that is copied to the clipboard;
// otherwise the compact form shown in the field. Alpha is added when `withAlpha` and the color is translucent.
std::string FormatColor(Color color, ColorFormat format, bool withAlpha = true, bool css = false);
// Parses "#rgb[a]" / "#rrggbb[aa]", CSS-style functions (rgb(), rgba(), hsl(), hsla(), hsv(), hsb(), oklch(),
// commas or spaces, optional "/ alpha") and bare component lists ("145, 81, 81" or "0 28% 44%"), which are
// read in `assumed`. Returns false for anything else.
bool ParseColor(std::string_view text, Color& out, ColorFormat assumed = ColorFormat::Hex);

// ---------------------------------------------------------------------------
// ColorPicker: saturation / value square, hue bar, alpha bar, then a row with the
// preview swatch, an eyedropper (pick a color anywhere on screen), the format
// selector (HEX / RGB / HSL / HSV / OKLCH) and the value field, which accepts any
// format. Thumbs follow the value on springs.
//   - mouse: drag inside any of the areas; right click: copy the color in any format,
//     paste, pick from screen
//   - keyboard (focused): Left / Right = saturation, Up / Down = value,
//     Ctrl+Left / Ctrl+Right = hue, Ctrl+Up / Ctrl+Down = alpha (Shift = bigger steps),
//     Ctrl+C / Ctrl+V = copy / paste in the current format, Shift+F10 = the menu
//
//     auto* picker = panel->Add<ColorPicker>(Colors::Violet);
//     picker->onChange = [](Color c) { ... };
// ---------------------------------------------------------------------------
class ColorPicker : public Widget {
public:
    IDEX_WIDGET_TYPE(ColorPicker, Widget)

    explicit ColorPicker(Color color = Color::Hex(0x5B8CFFu));
    ~ColorPicker() override;

    bool showAlpha = true;
    std::function<void(Color)> onChange;

    Color GetColor() const;
    void SetColor(Color c, bool notify = true);
    HSV GetHSV() const { return {hue_, sat_, val_, alpha_}; }
    void SetHSV(const HSV& hsv, bool notify = true);

    ColorFormat GetFormat() const { return format_; }
    void SetFormat(ColorFormat format);

    // The color in the current format, CSS form (what Ctrl+C copies).
    std::string ColorText() const { return FormatColor(GetColor(), format_, showAlpha, true); }
    void CopyToClipboard(ColorFormat format) const;
    bool PasteFromClipboard();  // false when the clipboard holds no color
    // Starts the eyedropper (false when the platform has none). The picked color keeps the current alpha.
    bool PickFromScreen();

    Rect SVRect() const;
    Rect HueRect() const;
    Rect AlphaRect() const;
    Rect SwatchRect() const;

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnArrange(const Rect& content) override;
    void OnPaint(DrawList& dl) override;
    bool OnMouseDown(const MouseEvent& e) override;
    bool OnMouseMove(const MouseEvent& e) override;
    bool OnMouseUp(const MouseEvent& e) override;
    bool OnKeyDown(const KeyEvent& e) override;

private:
    enum class Part : u8 { None, SV, Hue, Alpha };
    void DragTo(Vec2 p);
    void Changed(bool notify);
    void SyncText();
    void RebuildMenu();
    IPlatformServices* Platform() const;

    float hue_ = 0.0f, sat_ = 0.0f, val_ = 0.0f, alpha_ = 1.0f;
    ColorFormat format_ = ColorFormat::Hex;
    Part drag_ = Part::None;
    TextBox* text_ = nullptr;
    ComboBox* formatBox_ = nullptr;
    Button* eyedropper_ = nullptr;
    std::shared_ptr<Menu> menu_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);  // guards the eyedropper callback
    ControlState state_;
    Animated<Vec2> svThumb_{Vec2{}};
    Animated<float> hueThumb_{0.0f};
    Animated<float> alphaThumb_{1.0f};
    Animated<float> grab_{0.0f};
    bool init_ = false;
    bool textFocused_ = false;
};

} // namespace ideX::ui
