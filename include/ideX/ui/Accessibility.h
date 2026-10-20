#pragma once

#include "ideX/core/Base.h"

namespace ideX::ui {

// Platform-neutral accessibility description of a widget (mapped to UI Automation on Windows,
// see ideX/platform/win32/Win32Accessibility.h). Widgets report it through the
// Widget::GetAccessible* virtuals; containers without a role are flattened away.
enum class AccessibleRole : u8 {
    None,         // not exposed (its accessible descendants are)
    Group,        // a named container
    Text,         // static text
    Button,
    CheckBox,     // also switches (Toggle)
    RadioButton,
    Slider,
    Spinner,      // numeric input
    Edit,         // text input
    ComboBox,
    List,
    Tree,
    Table,
    Tab,
    MenuBar,
    Menu,
    Window,
    Dialog,
    ProgressBar,
    Image,
    Pane,
};

enum class AccessibleToggle : u8 { Off, On, Indeterminate };

struct AccessibleRange {
    double value = 0.0;
    double min = 0.0;
    double max = 1.0;
    double smallStep = 0.0;
    double largeStep = 0.0;
};

} // namespace ideX::ui
