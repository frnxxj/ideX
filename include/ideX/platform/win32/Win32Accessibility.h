#pragma once

#include "Win32Platform.h"

namespace ideX::ui {
class Context;
}

namespace ideX::win32 {

// ---------------------------------------------------------------------------
// UI Automation (screen readers such as Narrator / NVDA, Inspect.exe, test tools) for a
// ui::Context hosted in a window. The widget tree is exposed as a UIA fragment tree:
// widgets with an accessible role (Widget::GetAccessibleRole) become elements, plain
// containers are flattened. Elements report control type, name, automation id (Widget::id),
// class name, bounds, focus / enabled state, and the Invoke, Toggle, Value and RangeValue
// patterns (buttons, check boxes / toggles / radio buttons, text boxes, sliders / number boxes /
// progress bars). Focus changes raise UIA focus events.
//
// win32::Window does this automatically. Other hosts call it from their WndProc:
//
//     LResult r;
//     if (ideX::win32::HandleAccessibilityMessage(ctx, hwnd, msg, wParam, lParam, r)) return r;
//
// Returns true (with the LRESULT in `result`) for WM_GETOBJECT requests it answered. The
// provider of a window is released on WM_NCDESTROY (or ShutdownAccessibility).
// ---------------------------------------------------------------------------
bool HandleAccessibilityMessage(ui::Context& ctx, HWND__* hwnd, unsigned msg, WParam wp, LParam lp, LResult& result);
void ShutdownAccessibility(HWND__* hwnd);

} // namespace ideX::win32
