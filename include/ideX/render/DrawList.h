#pragma once

#include "Font.h"
#include "Paint.h"
#include "Path.h"
#include "RenderBackend.h"
#include "Svg.h"

#include <span>
#include <string_view>
#include <vector>

namespace ideX {

struct TessVertex;  // internal (src/render/Tessellator.h)

struct ShadowDesc {
    Vec2 offset{0.0f, 4.0f};
    float blur = 8.0f;     // Figma blur radius (sigma = blur / 2)
    float spread = 0.0f;
    Color color = Color::Black(0.25f);
    bool inset = false;    // inner shadow
    bool knockout = true;  // drop shadow hidden under the shape (Figma: "show behind transparent areas" off)
};

struct NoiseDesc {
    float opacity = 0.05f;
    float scale = 1.0f;    // grain size in DIPs
    bool colored = false;  // RGB noise instead of monochrome grain
    float seed = 0.0f;
};

struct TextOptions {
    TextAlign align = TextAlign::Left;
    TextVAlign valign = TextVAlign::Top;
    bool wrap = false;      // wrap at word boundaries to the box width
    bool ellipsis = false;  // cut overflowing single line with "..."
    // Line height, letter spacing, paragraph spacing. Used when drawing a string; a TextLayout carries
    // its own spacing (TextLayout::Set / Update), so this field is ignored for it.
    TextSpacing spacing;
    size_t maxLines = 0;  // 0 = limited only by the box when using ellipsis
};

// Gradient stops referenced by primitives (GpuPrim::info.z); resolved to LUT rows by the Renderer.
struct GradientData {
    std::array<GradientStop, kMaxGradientStops> stops{};
    u8 stopCount = 0;
    ColorSpace interpolation = ColorSpace::sRGB;
};

// ===========================================================================
// DrawList: records 2D drawing commands for one frame (or a cached chunk).
// Everything the UI draws goes through here, and it is fully usable on its own
// (immediate-style drawing in widgets' OnPaint, overlays, custom tools).
//
// Coordinates are DIPs in user space (after PushTransform). Colors are any color
// format or a Paint (gradients). Shapes are anti-aliased analytically.
// ===========================================================================
class DrawList {
public:
    DrawList();

    // Clears all recorded data. `pixelScale` = DIP -> device pixels (DPI scale).
    void Reset(float pixelScale = 1.0f);
    float PixelScale() const { return pixelScale_; }

    // --- State stacks -------------------------------------------------------
    void PushClipRect(const Rect& r, float radius = 0.0f, bool intersect = true);
    void PushClipCorners(const Rect& r, CornerRadii radii, bool intersect = true);
    void PopClipRect();
    // Current clip in user space (axis-aligned bounds).
    Rect ClipRect() const;
    // Cheap culling test against the current clip.
    bool IsVisible(const Rect& r) const;

    void PushTransform(const Transform2D& t);  // multiplied onto the current transform
    void PopTransform();
    const Transform2D& Transform() const;

    void PushOpacity(float alpha);  // multiplied onto the current opacity
    void PopOpacity();
    float Opacity() const;

    // Offscreen group: opacity, blur and blend modes applied to everything inside.
    void PushLayer(const LayerDesc& desc);
    void PopLayer();

    // --- Shapes -------------------------------------------------------------
    void FillRect(const Rect& r, const Paint& p, const CornerRadii& radii = {});
    // Per-corner colors (color pickers, mesh-like gradients).
    void FillRect4(const Rect& r, Color tl, Color tr, Color br, Color bl, const CornerRadii& radii = {});
    void StrokeRect(const Rect& r, const Paint& p, float width, const CornerRadii& radii = {},
                    StrokeAlign align = StrokeAlign::Inside);

    void FillCircle(Vec2 center, float radius, const Paint& p);
    void StrokeCircle(Vec2 center, float radius, const Paint& p, float width);
    void FillEllipse(Vec2 center, Vec2 radii, const Paint& p);
    void StrokeEllipse(Vec2 center, Vec2 radii, const Paint& p, float width);

    void Line(Vec2 a, Vec2 b, const Paint& p, float width = 1.0f, LineCap cap = LineCap::Round);
    // Angles in radians, 0 = +X, clockwise on screen.
    void Arc(Vec2 center, float radius, float startAngle, float sweepAngle, const Paint& p, float width,
             LineCap cap = LineCap::Round);
    void Polyline(std::span<const Vec2> points, const Paint& p, const StrokeStyle& style, bool closed = false);
    void FillPolygon(std::span<const Vec2> points, const Paint& p);  // convex or concave
    void Bezier(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, const Paint& p, const StrokeStyle& style);
    // `rule` decides which regions of overlapping / nested contours are filled (SVG fill-rule).
    void FillPath(const Path& path, const Paint& p, FillRule rule = FillRule::EvenOdd);
    void StrokePath(const Path& path, const Paint& p, const StrokeStyle& style);

    // --- Effects ------------------------------------------------------------
    // Drop or inner shadow of a rounded rectangle.
    void Shadow(const Rect& shape, const CornerRadii& radii, const ShadowDesc& shadow);
    // Blurs what is already drawn behind `r` (glass / acrylic). Draw a translucent fill on top.
    void BackdropBlur(const Rect& r, float radius, const CornerRadii& radii = {});
    void Noise(const Rect& r, const NoiseDesc& noise, const CornerRadii& radii = {});

    // --- Images & text --------------------------------------------------------
    void Image(ITexture* texture, const Rect& dst, const Rect& uv = {0, 0, 1, 1}, Color tint = Colors::White,
               const CornerRadii& radii = {});
    // Single or multi-line ('\n') text, `topLeft` is the top of the first line box.
    void Text(const FontPtr& font, float size, Vec2 topLeft, std::string_view text, const Paint& p,
              const TextSpacing& spacing = {});
    // Text laid out inside a box (alignment, wrapping, ellipsis).
    void Text(const FontPtr& font, float size, const Rect& box, std::string_view text, const Paint& p,
              const TextOptions& options);
    // Pre-built layout (kept by the caller, see TextLayout): only the glyphs are emitted, nothing is
    // measured or broken again. `options.wrap` is ignored: the layout's wrap width decides the lines.
    void Text(const TextLayout& layout, Vec2 topLeft, const Paint& p);
    void Text(const TextLayout& layout, const Rect& box, const Paint& p, const TextOptions& options = {});

    // --- Vector images ---------------------------------------------------------
    // Draws an SVG into `dst` (fit, alignment, tint, opacity in `options`). Tessellated meshes are
    // cached in the image per device-pixel scale, so repeated draws do not re-flatten anything.
    void Svg(const SvgImage& image, const Rect& dst, const SvgDrawOptions& options = {});

    // --- Recorded data (consumed by Renderer) ----------------------------------
    const std::vector<DrawVertex>& Vertices() const { return vertices_; }
    const std::vector<u32>& Indices() const { return indices_; }
    const std::vector<GpuPrim>& Prims() const { return prims_; }
    const std::vector<DrawCmd>& Cmds() const { return cmds_; }
    const std::vector<GradientData>& Gradients() const { return gradients_; }
    bool Empty() const { return cmds_.empty(); }

private:
    struct ClipState {
        Rect devRect;  // device pixels
        CornerRadii radii;
    };
    struct LayerState {
        LayerDesc desc;  // opacity already multiplied by the enclosing opacity
        Rect devRect;
        float blurPx = 0.0f;
    };

    // 1 device pixel in user units (0 when the transform collapses everything).
    float AaWidth() const;
    bool CulledDevice(const Rect& userBounds) const;
    GpuPrim& NewPrim(PrimType type, u32 flags, u32& index);
    // Fills color / paint transform / paint type of `g`; relative paints resolve against `bounds`.
    void SetPaint(GpuPrim& g, const Paint& p, const Rect& bounds);
    u32 AddGradient(const Paint& p);
    // Axis-aligned SDF quad around `center` with half extents `half` (user space).
    void SdfQuad(u32 prim, Vec2 center, Vec2 half, u32 color = 0xFFFFFFFFu);
    void PushQuad(u32 prim, const Vec2 corners[4], Vec2 localOrigin, const Vec2 uvs[4], const u32 colors[4]);
    void EmitMesh(const Paint& p, const Rect& paintBounds);
    void EmitMesh(const TessVertex* vertices, size_t vertexCount, const u32* indices, size_t indexCount,
                  const Paint& p, const Rect& paintBounds);
    // Merges indices_[indexStart..] into the current Draw command or opens a new one.
    void CommitDraw(u32 indexStart, ITexture* texture, bool textured);
    void TextLines(const FontPtr& font, float size, const Rect& box, std::string_view text, const Paint& p,
                   const TextOptions& options, bool boxed);
    void DrawLayout(const TextLayout& layout, const Rect& box, const Paint& p, const TextOptions& options, bool boxed);
    void GlyphRun(float size, Vec2 pen, std::span<const PositionedGlyph> run, u32& prim, const Paint& p,
                  const Rect& paintBounds);

    float pixelScale_ = 1.0f;
    std::vector<DrawVertex> vertices_;
    std::vector<u32> indices_;
    std::vector<GpuPrim> prims_;
    std::vector<DrawCmd> cmds_;
    std::vector<GradientData> gradients_;

    std::vector<ClipState> clipStack_;
    std::vector<Transform2D> transformStack_;
    std::vector<float> opacityStack_;
    std::vector<LayerState> layerStack_;
    bool cmdTextured_ = false;  // the last Draw command already has a texture bound by its prims
};

} // namespace ideX
