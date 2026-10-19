#pragma once

#include "ideX/render/DrawList.h"

#include <array>
#include <initializer_list>

namespace ideX::ui {

// Fixed-capacity inline list: styles are rebuilt and copied every frame, so they
// must not allocate.
template <class T, int N>
class FixedList {
public:
    FixedList() = default;
    FixedList(std::initializer_list<T> items) {
        for (const T& v : items) Add(v);
    }
    // Ignored when full.
    FixedList& Add(const T& v) {
        if (count_ < N) items_[count_++] = v;
        return *this;
    }
    void Clear() { count_ = 0; }
    int Size() const { return count_; }
    bool Empty() const { return count_ == 0; }
    static constexpr int Capacity() { return N; }
    T& operator[](int i) { return items_[size_t(i)]; }
    const T& operator[](int i) const { return items_[size_t(i)]; }
    T* begin() { return items_.data(); }
    T* end() { return items_.data() + count_; }
    const T* begin() const { return items_.data(); }
    const T* end() const { return items_.data() + count_; }

private:
    std::array<T, N> items_{};
    int count_ = 0;
};

// ---------------------------------------------------------------------------
// BoxStyle: the look of a rectangle, modelled after a Figma frame.
// Layers are drawn in Figma order:
//   drop shadows -> background blur -> fills (bottom to top) -> noise -> inner shadows -> stroke.
//
//     BoxStyle glass;
//     glass.Radius(16).BackdropBlur(24)
//          .Fill(Color::White(0.08f))
//          .Fill(Paint::Vertical(Color::White(0.10f), Color::White(0.02f)))
//          .Stroke(Color::White(0.18f), 1)
//          .Shadow({.offset = {0, 12}, .blur = 32, .color = Color::Black(0.35f)})
//          .Noise(0.03f);
//     DrawBox(dl, rect, glass);
// ---------------------------------------------------------------------------
struct BoxStyle {
    FixedList<Paint, 4> fills;
    Paint stroke = Colors::Transparent;
    float strokeWidth = 0.0f;
    StrokeAlign strokeAlign = StrokeAlign::Inside;
    CornerRadii radius;
    FixedList<ShadowDesc, 4> shadows;  // drop and inner (ShadowDesc::inset)
    float backdropBlur = 0.0f;         // background blur radius (glass)
    NoiseDesc noise{0.0f};             // grain, disabled while opacity == 0
    float opacity = 1.0f;
    float layerBlur = 0.0f;            // blurs the whole box (draws it into a layer)
    BlendMode blend = BlendMode::Normal;

    BoxStyle& Fill(const Paint& p) { fills.Add(p); return *this; }
    BoxStyle& Stroke(const Paint& p, float width, StrokeAlign align = StrokeAlign::Inside) {
        stroke = p;
        strokeWidth = width;
        strokeAlign = align;
        return *this;
    }
    BoxStyle& Radius(const CornerRadii& r) { radius = r; return *this; }
    BoxStyle& Shadow(const ShadowDesc& s) { shadows.Add(s); return *this; }
    BoxStyle& BackdropBlur(float r) { backdropBlur = r; return *this; }
    BoxStyle& Noise(float amount, float scale = 1.0f, bool colored = false) {
        noise.opacity = amount;
        noise.scale = scale;
        noise.colored = colored;
        return *this;
    }
    BoxStyle& Opacity(float a) { opacity = a; return *this; }
    BoxStyle& LayerBlur(float r) { layerBlur = r; return *this; }
    BoxStyle& Blend(BlendMode m) { blend = m; return *this; }

    bool IsEmpty() const;
    // How far drop shadows reach outside the box (for culling).
    float VisualExtent() const;

    // Ready-made looks.
    static BoxStyle Glass(float radius = 16.0f, bool dark = true);
    static BoxStyle Card(Color fill, float radius, Color border = Colors::Transparent, float elevation = 1.0f);
};

// Draws a BoxStyle into `rect`.
void DrawBox(DrawList& dl, const Rect& rect, const BoxStyle& style);

// Elevation shadow pair (ambient + key light), level 0..5.
void AddElevation(BoxStyle& style, float level, Color shadowColor = Color::Black(1.0f));

} // namespace ideX::ui
