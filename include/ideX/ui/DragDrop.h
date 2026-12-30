#pragma once

#include "ideX/core/Input.h"

#include <any>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace ideX {
class DrawList;
}

namespace ideX::ui {

class Widget;

// ===========================================================================
// Drag and drop.
//
// Inside the UI: a widget becomes a drag source with onDragStart (called once the mouse moved
// Theme::dragThreshold DIPs with the left button held). Widgets accept drops with onDragOver (return
// the effect, DropEffect::None = not here) and receive them in onDrop. Escape cancels the drag.
//
//     card->onDragStart = [card](DragData& d) {
//         d.type = "app/card";
//         d.value = card;                       // any in-process payload
//         return true;
//     };
//     column->onDragOver = [](const DragEvent& e) {
//         return e.data.Is("app/card") ? (e.mods.ctrl ? DropEffect::Copy : DropEffect::Move) : DropEffect::None;
//     };
//     column->onDrop = [column](const DragEvent& e) { MoveCard(std::any_cast<Widget*>(e.data.value), column); };
//
// From other applications: files and text dragged from Explorer, a browser or an editor arrive the same
// way, with data.type "files" (data.files) or "text" (data.text) and data.source == nullptr. The Win32
// window (ideX::Application / win32::Window) and the ImGui-style ImplWin32 backend register for them.
//
// Which widget starts a drag: the pressed widget or one of its ancestors with onDragStart (nearest
// first), but not above the widget that took the mouse press (a slider or text box inside a draggable
// card keeps its own dragging; a card with onClick still drags). The drop target is the widget under
// the mouse, or its nearest ancestor, whose OnDragOver accepts the data.
// ===========================================================================

inline constexpr std::string_view kDragFiles = "files";  // data.files from the OS (Explorer, ...)
inline constexpr std::string_view kDragText = "text";    // data.text

struct DragData {
    std::string type;                // what is dragged: kDragFiles, kDragText or an app-defined type
    std::string text;
    std::vector<std::string> files;  // UTF-8 paths
    std::any value;                  // in-process payload (pointer, id, struct, ...)

    // The widget the drag started from (set by the context; nullptr for drags from other applications or
    // once the source was removed).
    Widget* source = nullptr;

    // Look under the cursor. By default a translucent copy of the source widget follows the mouse,
    // grabbed where it was pressed; `preview` replaces it (cursor in screen DIPs), ghost = false hides it.
    std::function<void(DrawList& dl, Vec2 cursor)> preview;
    bool ghost = true;

    bool Is(std::string_view t) const { return type == t; }
    bool HasFiles() const { return !files.empty(); }
};

struct DragEvent {
    const DragData& data;
    Vec2 pos;                // mouse position in the target's layout space (like MouseEvent::pos)
    KeyMods mods;            // e.g. Ctrl = copy instead of move
    bool external = false;   // from another application (OS drag and drop)
};

} // namespace ideX::ui
