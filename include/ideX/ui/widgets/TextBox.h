#pragma once

#include "ControlState.h"

namespace ideX::ui {

// ---------------------------------------------------------------------------
// TextBox: single-line text input.
//   - caret (smoothly gliding, blinking without continuous redraw), selection with
//     mouse (click, drag, double-click = word, triple-click = all) and keyboard
//     (Shift + arrows / Home / End, Ctrl = by word, Ctrl+A)
//   - clipboard Ctrl+C / Ctrl+X / Ctrl+V through IPlatformServices
//   - horizontal scrolling that keeps the caret in view
// Positions are UTF-8 byte offsets on code point boundaries.
// ---------------------------------------------------------------------------
class TextBox : public Widget {
public:
    IDEX_WIDGET_TYPE(TextBox, Widget)

    explicit TextBox(std::string text = {}, std::string placeholder = {});

    std::string placeholder;
    size_t maxLength = 0;   // in code points, 0 = unlimited
    bool readOnly = false;
    float fontSize = 0.0f;  // 0 = theme
    std::function<void(const std::string&)> onChange;
    std::function<void(const std::string&)> onSubmit;  // Enter

    const std::string& Text() const { return text_; }
    void SetText(std::string text, bool notify = true);
    size_t Caret() const { return caret_; }
    void SetCaret(size_t pos, bool extendSelection = false);
    void SelectAll();
    bool HasSelection() const { return anchor_ != caret_; }
    std::string SelectedText() const;
    void InsertText(std::string_view s);  // replaces the selection

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;
    bool OnMouseDown(const MouseEvent& e) override;
    bool OnMouseMove(const MouseEvent& e) override;
    bool OnMouseUp(const MouseEvent& e) override;
    bool OnKeyDown(const KeyEvent& e) override;
    bool OnTextInput(u32 codepoint) override;
    void OnFocusChanged(bool focused) override;

private:
    float FontSize() const;
    float CaretX(size_t index) const;      // text space
    size_t IndexAtX(float x) const;        // text space
    Rect TextArea() const;
    size_t WordLeft(size_t from) const;
    size_t WordRight(size_t from) const;
    void DeleteSelection();
    void Changed();
    void RestartBlink();

    std::string text_;
    size_t caret_ = 0;
    size_t anchor_ = 0;
    bool dragging_ = false;
    double blinkStart_ = 0.0;
    ControlState state_;
    Animated<float> scroll_{0.0f};
    Animated<float> caretX_{0.0f};
    Animated<float> focusGlow_{0.0f};
};

} // namespace ideX::ui
