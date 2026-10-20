#pragma once

#include "ControlState.h"

namespace ideX::ui {

class TextBox;

// ---------------------------------------------------------------------------
// ColorPicker: saturation / value square, hue bar, alpha bar, preview swatch and
// a hex field (#rrggbb or #rrggbbaa). Thumbs follow the value on springs.
//   - mouse: drag inside any of the areas
//   - keyboard (focused): Left / Right = saturation, Up / Down = value,
//     Ctrl+Left / Ctrl+Right = hue, Ctrl+Up / Ctrl+Down = alpha (Shift = bigger steps)
//
//     auto* picker = panel->Add<ColorPicker>(Colors::Violet);
//     picker->onChange = [](Color c) { ... };
// ---------------------------------------------------------------------------
class ColorPicker : public Widget {
public:
    IDEX_WIDGET_TYPE(ColorPicker, Widget)

    explicit ColorPicker(Color color = Color::Hex(0x5B8CFFu));

    bool showAlpha = true;
    std::function<void(Color)> onChange;

    Color GetColor() const;
    void SetColor(Color c, bool notify = true);
    HSV GetHSV() const { return {hue_, sat_, val_, alpha_}; }
    void SetHSV(const HSV& hsv, bool notify = true);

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
    void SyncHex();

    float hue_ = 0.0f, sat_ = 0.0f, val_ = 0.0f, alpha_ = 1.0f;
    Part drag_ = Part::None;
    TextBox* hex_ = nullptr;
    ControlState state_;
    Animated<Vec2> svThumb_{Vec2{}};
    Animated<float> hueThumb_{0.0f};
    Animated<float> alphaThumb_{1.0f};
    Animated<float> grab_{0.0f};
    bool init_ = false;
    bool hexFocused_ = false;
};

} // namespace ideX::ui
