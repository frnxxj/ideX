#pragma once

#include "ideX/core/Math.h"

#include <limits>

namespace ideX::ui {

// ---------------------------------------------------------------------------
// Length: size of a widget along one axis.
//
//     w->layout.width = 120;                  // pixels (DIPs)
//     w->layout.width = Length::Fill();       // share the free space (flex-grow 1)
//     w->layout.width = Length::Fill(2);      // twice the share
//     w->layout.width = Length::Percent(50);  // half of the parent's content box
//     w->layout.width = Length::Auto();       // fit the content (default)
// ---------------------------------------------------------------------------
struct Length {
    enum class Unit : u8 { Auto, Px, Fill, Percent };

    Unit unit = Unit::Auto;
    float value = 0.0f;

    constexpr Length() = default;
    constexpr Length(float px) : unit(Unit::Px), value(px) {}
    constexpr Length(int px) : unit(Unit::Px), value(float(px)) {}
    constexpr Length(double px) : unit(Unit::Px), value(float(px)) {}
    constexpr Length(Unit u, float v) : unit(u), value(v) {}

    static constexpr Length Auto() { return {}; }
    static constexpr Length Px(float v) { return {Unit::Px, v}; }
    static constexpr Length Fill(float weight = 1.0f) { return {Unit::Fill, weight}; }
    static constexpr Length Percent(float percent) { return {Unit::Percent, percent}; }

    constexpr bool IsAuto() const { return unit == Unit::Auto; }
    constexpr bool IsFill() const { return unit == Unit::Fill; }
    constexpr bool operator==(const Length&) const = default;
};

// How a container places its children.
enum class LayoutMode : u8 {
    Column,    // top to bottom (default)
    Row,       // left to right
    Stack,     // on top of each other, each aligned inside the content box
    Absolute,  // at their layout.position, with their own size
};

// Distribution along the main axis.
enum class Justify : u8 { Start, Center, End, SpaceBetween, SpaceAround, SpaceEvenly };
// Placement on the cross axis.
enum class Align : u8 { Start, Center, End, Stretch };
enum class AlignSelf : u8 { Auto, Start, Center, End, Stretch };

inline constexpr float kInfinity = std::numeric_limits<float>::infinity();

// ---------------------------------------------------------------------------
// Layout: flexbox-like sizing and placement properties, a public field of every
// widget. Recomputed each frame, so changing any field takes effect immediately.
// ---------------------------------------------------------------------------
struct Layout {
    // Container behaviour.
    LayoutMode mode = LayoutMode::Column;
    Justify justify = Justify::Start;
    Align align = Align::Stretch;
    float gap = 0.0f;
    EdgeInsets padding;

    // Own size inside the parent.
    Length width;
    Length height;
    float minWidth = 0.0f, minHeight = 0.0f;
    float maxWidth = kInfinity, maxHeight = kInfinity;
    EdgeInsets margin;
    AlignSelf alignSelf = AlignSelf::Auto;

    // Out of flow: placed at `position` (relative to the parent's content box) with its own size,
    // like CSS position:absolute. Children of an Absolute container are always floating.
    bool floating = false;
    Vec2 position;

    // --- Chainable helpers ---------------------------------------------------------
    Layout& Size(Length w, Length h) { width = w; height = h; return *this; }
    Layout& Row() { mode = LayoutMode::Row; return *this; }
    Layout& Column() { mode = LayoutMode::Column; return *this; }
    Layout& Gap(float g) { gap = g; return *this; }
    Layout& Padding(const EdgeInsets& p) { padding = p; return *this; }
    Layout& Margin(const EdgeInsets& m) { margin = m; return *this; }
    Layout& Center() { justify = Justify::Center; align = Align::Center; return *this; }
};

} // namespace ideX::ui
