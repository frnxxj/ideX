#pragma once

#include "Paint.h"
#include "Path.h"

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ideX {

// One painted element of an SVG document (path, rect, circle, polygon, ...), in image space:
// 0..SvgImage::Size(), the viewBox already mapped by preserveAspectRatio.
struct SvgShape {
    std::string id;  // `id` of the element or of its group
    Path path;
    FillRule fillRule = FillRule::NonZero;

    bool hasFill = false;
    Paint fill;                     // solid or gradient (image-space coordinates)
    bool fillCurrentColor = false;  // fill="currentColor": color supplied at draw time

    bool hasStroke = false;
    Paint stroke;
    bool strokeCurrentColor = false;
    StrokeStyle strokeStyle;        // width, caps, joins, miter limit, dashes (already scaled)
    bool strokeFirst = false;       // paint-order: stroke below the fill

    float opacity = 1.0f;  // `opacity` of the element and its groups (applied to fill and stroke)
    Rect bounds;           // geometry bounds, without the stroke
};

enum class SvgFit : u8 {
    Contain,  // whole image visible, aspect ratio kept
    Cover,    // fills the box, aspect ratio kept, the overflow is clipped
    Stretch,  // fills the box exactly
};

struct SvgDrawOptions {
    SvgFit fit = SvgFit::Contain;
    Vec2 align{0.5f, 0.5f};             // position inside the box when aspect ratios differ (0..1 per axis)
    std::optional<Color> tint;          // replaces every color, alpha multiplied (single-color icons)
    Color currentColor = Colors::Black; // value of `currentColor` when there is no tint
    float opacity = 1.0f;
};

// ===========================================================================
// SvgImage: a parsed SVG document (nanosvg) converted into ideX paths and paints.
//
//     SvgImage icon;
//     icon.LoadFromMemory(R"(<svg viewBox="0 0 24 24">...</svg>)");
//     dl.Svg(icon, {x, y, 24, 24}, {.tint = theme.text});
//
// Supported: path / rect / circle / ellipse / line / polyline / polygon, groups with transforms,
// solid colors, linear and radial gradients (with gradientTransform and objectBoundingBox units),
// fill-rule, stroke width / caps / joins / miter limit / dashes, opacity and fill/stroke-opacity,
// `currentColor`, basic <style> sheets. Not supported: <text>, <image>, <use>, clipPath, mask,
// filters, patterns, markers, gradient spread reflect / repeat and focal points.
//
// Drawing tessellates the shapes once per device-pixel scale and caches the meshes, so a static
// icon costs no parsing or flattening per frame. The cache lives in the image (not thread-safe:
// draw a given SvgImage from one thread).
// ===========================================================================
struct SvgMeshCache;  // internal (src/render/Svg.cpp)

class SvgImage {
public:
    SvgImage();
    ~SvgImage();
    SvgImage(SvgImage&&) noexcept;
    SvgImage& operator=(SvgImage&&) noexcept;
    SvgImage(const SvgImage&) = delete;
    SvgImage& operator=(const SvgImage&) = delete;

    // Replace the current content. On failure the image is empty and the call returns false.
    bool LoadFromMemory(std::string_view svg);
    bool LoadFromFile(const std::string& utf8Path);

    static std::shared_ptr<SvgImage> FromMemory(std::string_view svg);  // nullptr on failure
    static std::shared_ptr<SvgImage> FromFile(const std::string& utf8Path);

    bool IsValid() const { return size_.x > 0.0f && size_.y > 0.0f; }
    // Intrinsic size (width / height attributes, else the viewBox size), in px at 96 dpi.
    Vec2 Size() const { return size_; }
    // The viewBox in document units (informational: shapes are already mapped into 0..Size()).
    Rect ViewBox() const { return viewBox_; }
    std::span<const SvgShape> Shapes() const { return shapes_; }

    // Number of device-pixel scales with tessellated meshes in the cache (diagnostics, tests).
    size_t CachedScaleCount() const;
    // Drops cached meshes (call after editing shapes through MutableShapes()).
    void InvalidateCache();
    std::vector<SvgShape>& MutableShapes() {
        InvalidateCache();
        return shapes_;
    }

private:
    friend class DrawList;

    void Clear();

    Vec2 size_;
    Rect viewBox_;
    std::vector<SvgShape> shapes_;
    mutable std::unique_ptr<SvgMeshCache> cache_;  // tessellated meshes per device-pixel scale
};

using SvgImagePtr = std::shared_ptr<SvgImage>;

} // namespace ideX
