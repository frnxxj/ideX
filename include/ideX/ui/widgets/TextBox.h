#pragma once

#include "ControlState.h"

#include <deque>
#include <optional>
#include <vector>

namespace ideX::ui {

// ---------------------------------------------------------------------------
// TextBox: single- or multi-line text input.
//   - caret (smoothly gliding, blinking without continuous redraw), selection with
//     mouse (click, drag across lines, double-click = word, triple-click = all) and
//     keyboard (Shift + arrows / Home / End / PageUp / PageDown, Ctrl = by word, Ctrl+A)
//   - clipboard Ctrl+C / Ctrl+X / Ctrl+V through IPlatformServices
//   - undo / redo (Ctrl+Z, Ctrl+Y or Ctrl+Shift+Z); typing is coalesced word by word
//   - multiline: word wrapping, Enter inserts a line break (Ctrl+Enter submits),
//     vertical scrolling on a spring (wheel, caret kept in view)
//   - password mode (every code point drawn as `passwordChar`, copying disabled)
//   - IME: the composition string is drawn underlined at the caret and the
//     platform places the candidate window there (Context::TextInputCaret)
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
    bool multiline = false;
    bool wrap = true;       // multiline only: wrap long lines at word boundaries
    int visibleLines = 4;   // multiline: rows shown when the height is Auto
    bool password = false;
    u32 passwordChar = 0x2022;  // bullet
    // Combined undo and redo limits, enforced on edit, Undo and Redo. Zero disables history.
    size_t undoLimit = 200;
    size_t undoByteLimit = 32u * 1024u * 1024u;  // UTF-8 snapshot payload, excluding the current text
    bool frameless = false;     // no background / border / focus glow (embedded in other controls)
    // Line height and letter spacing (rows have a uniform height, so paragraph spacing is not used).
    // nullopt = Theme::textSpacing.
    std::optional<TextSpacing> spacing;
    std::function<void(const std::string&)> onChange;
    std::function<void(const std::string&)> onSubmit;  // Enter (Ctrl+Enter in multiline mode)

    const std::string& Text() const { return text_; }
    // Replaces the text, puts the caret at the end and clears the undo history.
    void SetText(std::string text, bool notify = true);
    size_t Caret() const { return caret_; }
    void SetCaret(size_t pos, bool extendSelection = false);
    void SelectAll();
    bool HasSelection() const { return anchor_ != caret_; }
    std::string SelectedText() const;
    void InsertText(std::string_view s);  // replaces the selection (one undo step)

    bool CanUndo() const { return historyPos_ != 0; }
    bool CanRedo() const { return historyPos_ < history_.size(); }
    void Undo();
    void Redo();

    // IME composition in progress (shown at the caret, not yet part of Text()).
    bool IsComposing() const { return composing_; }
    const std::string& CompositionText() const { return comp_; }

    // Visual lines of the current layout (multiline wraps): byte range [begin, end) of Text().
    size_t LineCount();
    size_t LineOfCaret();
    Vec2 ScrollOffset() const { return {scrollX_.Value(), scrollY_.Value()}; }

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnPaint(DrawList& dl) override;
    bool OnMouseDown(const MouseEvent& e) override;
    bool OnMouseMove(const MouseEvent& e) override;
    bool OnMouseUp(const MouseEvent& e) override;
    bool OnMouseWheel(const MouseEvent& e) override;
    bool OnKeyDown(const KeyEvent& e) override;
    bool OnTextInput(u32 codepoint) override;
    bool OnComposition(const CompositionEvent& e) override;
    bool TextInputCaret(Rect& screenRect) const override;
    void OnFocusChanged(bool focused) override;
    AccessibleRole GetAccessibleRole() const override { return AccessibleRole::Edit; }
    std::string GetAccessibleName() const override {
        return !accessibleName.empty() ? accessibleName : !placeholder.empty() ? placeholder : tooltip;
    }
    bool GetAccessibleValue(std::string& value) const override {
        if (password) return false;  // never exposed
        value = text_;
        return true;
    }
    bool SetAccessibleValue(std::string_view value) override {
        if (readOnly) return false;
        SetText(Clamped(value, true));
        return true;
    }
    bool IsAccessibleValueReadOnly() const override { return readOnly; }
    bool IsAccessiblePassword() const override { return password; }

private:
    // A visual line in view bytes: [begin, end) is drawn; positions up to `next` belong to it.
    struct Line {
        size_t begin = 0, end = 0, next = 0;
        bool hardBreak = false;  // ends with '\n'
    };
    enum class EditKind : u8 { None, Typing, Erase, Other };

    float FontSize() const;
    float LineH() const;
    TextSpacing Spacing() const;  // resolved, paragraph spacing removed
    Rect TextArea() const;
    bool Wraps() const { return multiline && wrap && !password; }
    void EnsureLayout();
    void Relayout() { layoutDirty_ = true; }
    // Byte offsets: source text <-> view text (password mask, composition inserted at the caret).
    size_t DisplayOffset(size_t src) const;
    size_t ToView(size_t src) const;
    size_t FromView(size_t view) const;
    size_t LineOfView(size_t v) const;
    float XOfView(size_t v) const;               // x inside its line
    size_t ViewAt(size_t line, float x) const;   // closest position on a line
    size_t IndexAtPoint(Vec2 p);                 // widget-local point -> source offset
    Vec2 CaretPos(size_t src);                   // caret top-left in text space (before scrolling)
    size_t WordLeft(size_t from) const;
    size_t WordRight(size_t from) const;
    size_t LineStart(size_t src);
    size_t LineEnd(size_t src);
    size_t MoveVertical(size_t src, int lines);
    void MoveCaret(size_t pos, bool extend);     // keyboard / mouse navigation (breaks undo coalescing)
    void DeleteSelection();
    void Erase(size_t from, size_t to);
    void BeginEdit(EditKind kind);
    void TrimHistory();
    void RestoreHistory(bool redo);
    void Changed();
    void RestartBlink();
    std::string Clamped(std::string_view s, bool replaceAll = false) const;  // filtered for single-line, cut to maxLength

    struct Snapshot {
        std::string text;
        size_t caret = 0, anchor = 0;
    };

    std::string text_;
    size_t caret_ = 0;
    size_t anchor_ = 0;
    bool dragging_ = false;
    double blinkStart_ = 0.0;
    float preferredX_ = -1.0f;  // goal column for Up / Down
    bool followCaret_ = true;   // scroll the caret into view on the next update
    ControlState state_;
    Animated<float> scrollX_{0.0f};
    Animated<float> scrollY_{0.0f};
    Animated<float> caretX_{0.0f};
    Animated<float> caretY_{0.0f};
    Animated<float> focusGlow_{0.0f};
    bool caretInit_ = false;

    // Layout cache.
    std::string view_;
    std::vector<Line> lines_;
    bool layoutDirty_ = true;
    float layoutWidth_ = -1.0f;
    float layoutSize_ = 0.0f;
    u64 layoutFallbackRevision_ = 0;
    const void* layoutFont_ = nullptr;
    TextSpacing layoutSpacing_;
    u32 layoutFlags_ = 0;
    float contentW_ = 0.0f;

    // Undo.
    // States before the cursor are undo steps, states after it are redo steps.
    std::deque<Snapshot> history_;
    size_t historyPos_ = 0;
    size_t historyBytes_ = 0;
    EditKind lastEdit_ = EditKind::None;
    size_t lastEditCaret_ = 0;
    bool lastTypedSpace_ = false;

    // IME composition.
    bool composing_ = false;
    std::string comp_;
    size_t compViewBytes_ = 0;
    size_t compViewCaret_ = 0;
    size_t compCaret_ = 0;  // caret inside comp_
};

} // namespace ideX::ui
