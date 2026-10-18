#pragma once

#include "ideX/ui/Widget.h"

namespace ideX::ui {

// Smoothed interaction state shared by the built-in controls: each flag eases
// between 0 and 1 so visuals can blend (hover glow, press squash, focus ring).
struct ControlState {
    Animated<float> hover{0.0f};
    Animated<float> press{0.0f};
    Animated<float> focus{0.0f};
    Animated<float> disabled{0.0f};

    void Update(const Widget& w) {
        const Theme& t = w.GetTheme();
        bool enabled = w.IsEnabled();
        hover.Set(enabled && w.IsHovered() ? 1.0f : 0.0f, Transition(t.durationFast, Easing::OutCubic()));
        press.Set(enabled && w.IsPressed() ? 1.0f : 0.0f, t.springFast);
        focus.Set(w.IsFocusVisible() ? 1.0f : 0.0f, Transition(t.durationFast, Easing::OutCubic()));
        disabled.Set(enabled ? 0.0f : 1.0f, Transition(t.duration, Easing::OutCubic()));
    }
    // Overall opacity multiplier for disabled controls.
    float Alpha() const { return 1.0f - 0.55f * disabled.Value(); }
};

} // namespace ideX::ui
