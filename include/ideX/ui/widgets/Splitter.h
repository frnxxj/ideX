#pragma once

#include "ControlState.h"

namespace ideX::ui {

class SplitterHandle;

// ---------------------------------------------------------------------------
// Splitter: two panes with a draggable divider. The handle is focusable: arrow
// keys move it (Shift = bigger steps), Home / End collapse to the minimum sizes,
// Enter or a double click restores the initial ratio. Programmatic and keyboard
// changes glide on a spring.
//
//     auto* split = root->Add<Splitter>(Splitter::Orientation::Horizontal, 0.3f);
//     split->First()->Add<TreeView>();
//     split->Second()->Add<Label>("Details");
// Add<T>() fills the first pane while it is empty, then the second one.
// ---------------------------------------------------------------------------
class Splitter : public Widget {
public:
    IDEX_WIDGET_TYPE(Splitter, Widget)

    enum class Orientation : u8 {
        Horizontal,  // panes side by side, vertical divider
        Vertical,    // panes stacked, horizontal divider
    };

    explicit Splitter(Orientation orientation = Orientation::Horizontal, float ratio = 0.5f);

    Orientation orientation;
    float minFirst = 60.0f;   // DIPs
    float minSecond = 60.0f;
    float handleSize = 8.0f;
    float defaultRatio;
    std::function<void(float)> onChange;

    Widget* First() const { return first_; }
    Widget* Second() const { return second_; }
    Widget* Handle() const;
    Widget* ChildHost() override;

    float Ratio() const { return ratio_; }
    void SetRatio(float ratio, bool animate = true);
    // Divider position (DIPs from the start of the content box) for a ratio, respecting the minimums.
    float SplitPosition(float ratio) const;

    void OnUpdate(float dt) override;
    Vec2 OnMeasure(Vec2 available) override;
    void OnArrange(const Rect& content) override;

private:
    friend class SplitterHandle;
    bool Horizontal() const { return orientation == Orientation::Horizontal; }
    float ClampRatio(float r) const;

    Widget* first_ = nullptr;
    Widget* second_ = nullptr;
    SplitterHandle* handle_ = nullptr;
    float ratio_ = 0.5f;
    Animated<float> visual_{0.5f};
};

} // namespace ideX::ui
