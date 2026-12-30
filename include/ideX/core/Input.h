#pragma once

#include "Color.h"
#include "Math.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ideX {

enum class MouseButton : u8 { Left, Right, Middle, X1, X2, Count };

enum class Key : u16 {
    None = 0,
    Tab, Left, Right, Up, Down, PageUp, PageDown, Home, End, Insert, Delete, Backspace,
    Space, Enter, Escape,
    A, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Num0, Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
    LeftShift, RightShift, LeftCtrl, RightCtrl, LeftAlt, RightAlt, LeftSuper, RightSuper,
    Count
};

struct KeyMods {
    bool ctrl = false, shift = false, alt = false, super = false;
};

enum class Cursor : u8 { Arrow, IBeam, Hand, ResizeEW, ResizeNS, ResizeNWSE, ResizeNESW, ResizeAll, NotAllowed, Wait };

struct MouseEvent {
    Vec2 pos;                          // position in DIPs (window client space)
    Vec2 delta;                        // movement since previous event
    Vec2 wheel;                        // wheel delta in "lines" (x: horizontal, y: vertical, + = up)
    MouseButton button = MouseButton::Left;
    int clickCount = 1;                // 2 = double click
    KeyMods mods;
};

struct KeyEvent {
    Key key = Key::None;
    bool repeat = false;
    KeyMods mods;
};

// IME composition (CJK input methods): the text being composed before it is committed.
// The committed result arrives as ordinary text input (OnTextInput), not through this event.
struct CompositionEvent {
    enum class Type : u8 { Start, Update, End };
    Type type = Type::Update;
    std::string text;  // UTF-8 composition string (empty for Start / End)
    size_t caret = 0;  // caret byte offset inside `text`
};

// What a drop does with the dragged data (the target decides; the source learns the result).
enum class DropEffect : u8 { None, Copy, Move, Link };

// Contents of a drag coming from another application (OS drag and drop: Explorer, a browser, an editor).
struct ExternalDragData {
    std::vector<std::string> files;  // UTF-8 paths
    std::string text;                // UTF-8 text (when no files are dragged)
};

// Services the UI asks from the host platform (cursor, clipboard, ...).
class IPlatformServices {
public:
    virtual ~IPlatformServices() = default;
    virtual void SetCursor(Cursor cursor) = 0;
    virtual std::string GetClipboardText() = 0;
    virtual void SetClipboardText(std::string_view text) = 0;
    virtual double TimeSeconds() = 0;
    // Eyedropper: the user clicks anywhere on screen (Escape / right click cancel) and `done` receives that
    // pixel's color, or nullopt when cancelled. It runs later, from the platform's message loop. Platforms
    // without one keep the defaults (CanPickScreenColor() false, PickScreenColor() returns false).
    virtual bool CanPickScreenColor() const { return false; }
    virtual bool PickScreenColor(std::function<void(std::optional<Color>)> /*done*/) { return false; }
};

// ---------------------------------------------------------------------------
// UTF-8 helpers
// ---------------------------------------------------------------------------
namespace utf8 {
// Decodes one code point starting at s[i]; advances i. Invalid bytes yield U+FFFD.
u32 Decode(std::string_view s, size_t& i);
// Appends the UTF-8 encoding of `cp` to `out`.
void Append(std::string& out, u32 cp);
// Byte offset of the previous / next code point boundary.
size_t Prev(std::string_view s, size_t i);
size_t Next(std::string_view s, size_t i);
} // namespace utf8

} // namespace ideX
