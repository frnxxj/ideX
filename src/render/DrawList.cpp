#include "ideX/render/DrawList.h"

#include "FontSystem.h"
#include "Tessellator.h"

#include "../../third_party/harfbuzz/src/hb.h"
#include "../../third_party/harfbuzz/src/hb-ot.h"

#include <algorithm>

#include <cstring>

namespace ideX {

namespace {

constexpr u32 kWhite = 0xFFFFFFFFu;

// Scratch shared by all draw lists of a thread (keeps DrawList.h free of internal types).
struct Scratch {
    Tessellator tess;
    Path::FlatContours flat;
    std::vector<TessContour> tessContours;
    std::vector<Vec2> points;
    TextLayout layout;  // DrawList::Text(font, ...)
    std::vector<PositionedGlyph> ellipsis;
    std::vector<PositionedGlyph> cutGlyphs;          // ellipsis: reshaped prefix of a right-to-left line
    std::vector<std::pair<u32, float>> clusters;     // ellipsis: (cluster, advance) in logical order
};
Scratch& GetScratch() {
    static thread_local Scratch s;
    return s;
}

bool Overlaps(const Rect& a, const Rect& b) {
    return a.x <= b.x + b.w && b.x <= a.x + a.w && a.y <= b.y + b.h && b.y <= a.y + a.h;
}

void Set4(float* dst, float a, float b, float c, float d) {
    dst[0] = a;
    dst[1] = b;
    dst[2] = c;
    dst[3] = d;
}

void SetRect(float* dst, const Rect& r) { Set4(dst, r.x + r.w * 0.5f, r.y + r.h * 0.5f, r.w * 0.5f, r.h * 0.5f); }

void SetRadii(float* dst, const CornerRadii& r) { Set4(dst, r.topLeft, r.topRight, r.bottomRight, r.bottomLeft); }

u32 AlphaWhite(float a) { return 0x00FFFFFFu | (u32(Saturate(a) * 255.0f + 0.5f) << 24); }

Rect PointsBounds(std::span<const Vec2> pts) {
    if (pts.empty()) return {};
    Vec2 mn = pts[0], mx = pts[0];
    for (Vec2 p : pts) {
        mn = Vec2::Min(mn, p);
        mx = Vec2::Max(mx, p);
    }
    return Rect::FromMinMax(mn, mx);
}

// Flattens a cubic into `out` (excluding p0) with the same segment estimate as Path::Flatten.
void FlattenCubic(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, float tolerance, std::vector<Vec2>& out) {
    float dd = std::max((p0 - p1 * 2.0f + p2).Length(), (p1 - p2 * 2.0f + p3).Length());
    int n = std::clamp(int(std::ceil(std::sqrt(0.75f * dd / std::max(tolerance, 0.01f)))), 1, 256);
    for (int i = 1; i <= n; ++i) {
        float t = float(i) / float(n), u = 1.0f - t;
        out.push_back(p0 * (u * u * u) + p1 * (3.0f * u * u * t) + p2 * (3.0f * u * t * t) + p3 * (t * t * t));
    }
}

bool SameGradient(const GradientData& a, const GradientData& b) {
    if (a.stopCount != b.stopCount || a.interpolation != b.interpolation) return false;
    for (int i = 0; i < a.stopCount; ++i)
        if (a.stops[i].offset != b.stops[i].offset || !(a.stops[i].color == b.stops[i].color)) return false;
    return true;
}

} // namespace

// ===========================================================================
// State
// ===========================================================================
DrawList::DrawList() { Reset(1.0f); }

void DrawList::Reset(float pixelScale) {
    pixelScale_ = pixelScale > 0.0f ? pixelScale : 1.0f;
    vertices_.clear();
    indices_.clear();
    prims_.clear();
    cmds_.clear();
    gradients_.clear();
    clipStack_.clear();
    clipStack_.push_back({Rect::Infinite(), 0.0f});
    transformStack_.clear();
    transformStack_.push_back(Transform2D::Identity());
    opacityStack_.clear();
    opacityStack_.push_back(1.0f);
    layerStack_.clear();
    cmdTextured_ = false;
}

void DrawList::PushClipRect(const Rect& r, float radius, bool intersect) {
    PushClipCorners(r, CornerRadii(radius), intersect);
}

void DrawList::PushClipCorners(const Rect& r, CornerRadii radii, bool intersect) {
    const Transform2D& t = transformStack_.back();
    Rect dev = t.ApplyBounds(r) * pixelScale_;
    CornerRadii rad = radii * (t.AverageScale() * pixelScale_);
    if (intersect) {
        const ClipState& parent = clipStack_.back();
        Rect clipped = dev.Intersect(parent.devRect);
        // Only one rounded clip is evaluated per primitive: keep the parent's rounding when the new
        // rect does not cut into it (e.g. a full-size child of a rounded panel).
        if (rad.IsZero() && clipped == parent.devRect) rad = parent.radii;
        dev = clipped;
    }
    clipStack_.push_back({dev, rad.Fitted(dev.w, dev.h)});
}

void DrawList::PopClipRect() {
    if (clipStack_.size() > 1) clipStack_.pop_back();
}

Rect DrawList::ClipRect() const {
    const Rect& dev = clipStack_.back().devRect;
    Rect dip = {dev.x / pixelScale_, dev.y / pixelScale_, dev.w / pixelScale_, dev.h / pixelScale_};
    return transformStack_.back().Inverse().ApplyBounds(dip);
}

bool DrawList::IsVisible(const Rect& r) const { return !CulledDevice(r); }

bool DrawList::CulledDevice(const Rect& userBounds) const {
    const Rect& clip = clipStack_.back().devRect;
    if (clip.w <= 0.0f || clip.h <= 0.0f) return true;
    Rect dev = transformStack_.back().ApplyBounds(userBounds) * pixelScale_;
    return !Overlaps(dev, clip);
}

void DrawList::PushTransform(const Transform2D& t) { transformStack_.push_back(transformStack_.back() * t); }

void DrawList::PopTransform() {
    if (transformStack_.size() > 1) transformStack_.pop_back();
}

const Transform2D& DrawList::Transform() const { return transformStack_.back(); }

void DrawList::PushOpacity(float alpha) { opacityStack_.push_back(opacityStack_.back() * Saturate(alpha)); }

void DrawList::PopOpacity() {
    if (opacityStack_.size() > 1) opacityStack_.pop_back();
}

float DrawList::Opacity() const { return opacityStack_.back(); }

void DrawList::PushLayer(const LayerDesc& desc) {
    const Transform2D& t = transformStack_.back();
    LayerState st;
    st.desc = desc;
    st.desc.opacity = Saturate(desc.opacity) * Opacity();
    st.blurPx = std::max(0.0f, desc.blur) * t.AverageScale() * pixelScale_;
    Rect dev = clipStack_.back().devRect;
    if (!(desc.bounds == Rect::Infinite())) dev = (t.ApplyBounds(desc.bounds) * pixelScale_).Intersect(dev);
    // A blurred layer spreads beyond its content.
    st.devRect = st.blurPx > 0.0f ? dev.Expanded(st.blurPx * 2.0f) : dev;

    DrawCmd c;
    c.type = DrawCmdType::PushLayer;
    c.rect = st.devRect;
    c.blurRadius = st.blurPx;
    c.layer = st.desc;
    cmds_.push_back(c);
    layerStack_.push_back(st);
    // Content inside the layer starts opaque; the layer opacity is applied when compositing.
    opacityStack_.push_back(1.0f);
}

void DrawList::PopLayer() {
    if (layerStack_.empty()) return;
    const LayerState& st = layerStack_.back();
    DrawCmd c;
    c.type = DrawCmdType::PopLayer;
    c.rect = st.devRect;
    c.blurRadius = st.blurPx;
    c.layer = st.desc;
    cmds_.push_back(c);
    layerStack_.pop_back();
    if (opacityStack_.size() > 1) opacityStack_.pop_back();
}

// ===========================================================================
// Primitive helpers
// ===========================================================================
float DrawList::AaWidth() const {
    float s = transformStack_.back().AverageScale() * pixelScale_;
    return s > 1e-6f ? 1.0f / s : 0.0f;
}

GpuPrim& DrawList::NewPrim(PrimType type, u32 flags, u32& index) {
    index = u32(prims_.size());
    GpuPrim& g = prims_.emplace_back();
    std::memset(&g, 0, sizeof(GpuPrim));
    const ClipState& clip = clipStack_.back();
    Set4(g.clip, clip.devRect.x, clip.devRect.y, clip.devRect.Right(), clip.devRect.Bottom());
    // Keep the 176-byte primitive ABI. Uniform radii use the original float.
    const auto& r = clip.radii;
    const float largest = r.Max();
    g.clipParams[0] = largest;
    if (largest > 0.0f) {
        flags |= kPrimFlagClipRounded;
        if (!r.IsUniform()) {
            auto pack = [largest](float v) { return u32(v / largest * 255.0f + 0.5f); };
            g.info[3] = pack(r.topLeft) | (pack(r.topRight) << 8) |
                        (pack(r.bottomRight) << 16) | (pack(r.bottomLeft) << 24);
        }
    }
    g.info[0] = u32(type) | (flags << 8);
    g.info[1] = u32(PaintType::Solid);
    return g;
}

u32 DrawList::AddGradient(const Paint& p) {
    GradientData d;
    d.stopCount = p.stopCount;
    d.interpolation = p.interpolation;
    for (int i = 0; i < p.stopCount; ++i) d.stops[i] = p.stops[i];
    // Consecutive draws commonly share a gradient.
    if (!gradients_.empty() && SameGradient(gradients_.back(), d)) return u32(gradients_.size() - 1);
    gradients_.push_back(d);
    return u32(gradients_.size() - 1);
}

void DrawList::SetPaint(GpuPrim& g, const Paint& p, const Rect& bounds) {
    Color tint = p.color;
    tint.a *= Opacity();
    auto solid = [&](const Color& c) {
        Set4(g.color, c.r, c.g, c.b, c.a);
        g.info[1] = u32(PaintType::Solid);
    };
    if (!p.IsGradient() || p.stopCount == 0) return solid(tint);
    if (p.stopCount == 1) return solid(p.stops[0].color * tint);

    // Affine map from paint space (user space, or 0..1 of `bounds` when relative) to gradient space.
    float ax, cx, tx, by, dy, ty;  // g.x = ax*x + cx*y + tx ; g.y = by*x + dy*y + ty
    switch (p.type) {
    case PaintType::Linear: {
        Vec2 d = p.p1 - p.p0;
        float l2 = d.LengthSq();
        if (l2 < 1e-12f) return solid(p.stops[p.stopCount - 1].color * tint);
        ax = d.x / l2;
        cx = d.y / l2;
        tx = -Vec2::Dot(p.p0, d) / l2;
        by = dy = ty = 0.0f;
        break;
    }
    default: {
        // Radial / Diamond: rotate by -angle, divide by radii. Angular: rotate only.
        float rx = 1.0f, ry = 1.0f;
        if (p.type != PaintType::Angular) {
            rx = std::fabs(p.p1.x) > 1e-6f ? p.p1.x : 1e-6f;
            ry = std::fabs(p.p1.y) > 1e-6f ? p.p1.y : 1e-6f;
        }
        float cs = std::cos(p.angle), sn = std::sin(p.angle);
        ax = cs / rx;
        cx = sn / rx;
        tx = -(cs * p.p0.x + sn * p.p0.y) / rx;
        by = -sn / ry;
        dy = cs / ry;
        ty = -(-sn * p.p0.x + cs * p.p0.y) / ry;
        break;
    }
    }
    if (p.relative) {
        // rel = (pos - bounds.min) / bounds.size, composed into both rows.
        float bw = std::fabs(bounds.w) > 1e-6f ? bounds.w : 1.0f;
        float bh = std::fabs(bounds.h) > 1e-6f ? bounds.h : 1.0f;
        tx -= ax * bounds.x / bw + cx * bounds.y / bh;
        ty -= by * bounds.x / bw + dy * bounds.y / bh;
        ax /= bw;
        cx /= bh;
        by /= bw;
        dy /= bh;
    }
    Set4(g.color, tint.r, tint.g, tint.b, tint.a);
    Set4(g.paintX, ax, cx, tx, 1.0f);   // w: dither amplitude (in 1/255 steps)
    Set4(g.paintY, by, dy, ty, 0.0f);   // w: LUT v coordinate, filled by the Renderer
    g.info[1] = u32(p.type);
    g.info[2] = AddGradient(p);
}

void DrawList::CommitDraw(u32 indexStart, ITexture* texture, bool textured) {
    u32 count = u32(indices_.size()) - indexStart;
    if (count == 0) return;
    if (!cmds_.empty()) {
        DrawCmd& c = cmds_.back();
        if (c.type == DrawCmdType::Draw && c.indexOffset + c.indexCount == indexStart) {
            if (!textured || (cmdTextured_ && c.texture == texture)) {
                c.indexCount += count;
                return;
            }
            if (!cmdTextured_) {
                c.texture = texture;
                cmdTextured_ = true;
                c.indexCount += count;
                return;
            }
        }
    }
    DrawCmd c;
    c.type = DrawCmdType::Draw;
    c.texture = textured ? texture : nullptr;
    c.indexOffset = indexStart;
    c.indexCount = count;
    cmds_.push_back(c);
    cmdTextured_ = textured;
}

void DrawList::PushQuad(u32 prim, const Vec2 corners[4], Vec2 localOrigin, const Vec2 uvs[4], const u32 colors[4]) {
    const Transform2D& t = transformStack_.back();
    u32 base = u32(vertices_.size());
    for (int i = 0; i < 4; ++i)
        vertices_.push_back({t.Apply(corners[i]), uvs ? uvs[i] : Vec2{}, corners[i] - localOrigin, colors[i], prim});
    indices_.insert(indices_.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
}

void DrawList::SdfQuad(u32 prim, Vec2 center, Vec2 half, u32 color) {
    const Vec2 corners[4] = {center + Vec2(-half.x, -half.y), center + Vec2(half.x, -half.y),
                             center + Vec2(half.x, half.y), center + Vec2(-half.x, half.y)};
    const u32 colors[4] = {color, color, color, color};
    u32 start = u32(indices_.size());
    PushQuad(prim, corners, center, nullptr, colors);
    CommitDraw(start, nullptr, false);
}

void DrawList::EmitMesh(const Paint& p, const Rect& paintBounds) {
    const Tessellator& tess = GetScratch().tess;
    EmitMesh(tess.vertices.data(), tess.vertices.size(), tess.indices.data(), tess.indices.size(), p, paintBounds);
}

void DrawList::EmitMesh(const TessVertex* verts, size_t vertexCount, const u32* idx, size_t indexCount,
                        const Paint& p, const Rect& paintBounds) {
    if (indexCount == 0) return;
    u32 prim;
    GpuPrim& g = NewPrim(PrimType::Mesh, 0, prim);
    Set4(g.shape, 0.0f, 0.0f, paintBounds.w * 0.5f, paintBounds.h * 0.5f);
    SetPaint(g, p, paintBounds);
    const Transform2D& t = transformStack_.back();
    u32 base = u32(vertices_.size());
    for (size_t i = 0; i < vertexCount; ++i)
        vertices_.push_back({t.Apply(verts[i].pos), {}, verts[i].pos, AlphaWhite(verts[i].alpha), prim});
    u32 start = u32(indices_.size());
    for (size_t i = 0; i < indexCount; ++i) indices_.push_back(base + idx[i]);
    CommitDraw(start, nullptr, false);
}

// ===========================================================================
// Shapes
// ===========================================================================
void DrawList::FillRect(const Rect& r, const Paint& p, const CornerRadii& radii) {
    float aa = AaWidth();
    if (r.IsEmpty() || aa <= 0.0f || p.IsFullyTransparent() || Opacity() <= 0.0f) return;
    if (CulledDevice(r.Expanded(aa))) return;
    u32 prim;
    GpuPrim& g = NewPrim(PrimType::RoundRect, 0, prim);
    SetRect(g.shape, r);
    SetRadii(g.radii, radii.Fitted(r.w, r.h));
    SetPaint(g, p, r);
    SdfQuad(prim, r.Center(), r.Size() * 0.5f + Vec2(aa));
}

void DrawList::FillRect4(const Rect& r, Color tl, Color tr, Color br, Color bl, const CornerRadii& radii) {
    float aa = AaWidth();
    if (r.IsEmpty() || aa <= 0.0f || Opacity() <= 0.0f) return;
    if (tl.a <= 0.0f && tr.a <= 0.0f && br.a <= 0.0f && bl.a <= 0.0f) return;
    if (CulledDevice(r.Expanded(aa))) return;
    u32 prim;
    GpuPrim& g = NewPrim(PrimType::RoundRect, 0, prim);
    SetRect(g.shape, r);
    SetRadii(g.radii, radii.Fitted(r.w, r.h));
    SetPaint(g, Colors::White, r);
    // Corner colors bilinearly extended to the AA margin of the quad.
    Rect q = r.Expanded(aa);
    const Vec2 corners[4] = {q.TopLeft(), q.TopRight(), q.BottomRight(), q.BottomLeft()};
    auto at = [&](Vec2 pt) {
        float u = Saturate((pt.x - r.x) / r.w), v = Saturate((pt.y - r.y) / r.h);
        Color top = Lerp(tl, tr, u), bottom = Lerp(bl, br, u);
        return Lerp(top, bottom, v).PackRGBA();
    };
    const u32 colors[4] = {at(corners[0]), at(corners[1]), at(corners[2]), at(corners[3])};
    u32 start = u32(indices_.size());
    PushQuad(prim, corners, r.Center(), nullptr, colors);
    CommitDraw(start, nullptr, false);
}

void DrawList::StrokeRect(const Rect& r, const Paint& p, float width, const CornerRadii& radii, StrokeAlign align) {
    float aa = AaWidth();
    if (r.w < 0.0f || r.h < 0.0f || !(width > 0.0f) || aa <= 0.0f || p.IsFullyTransparent() || Opacity() <= 0.0f)
        return;
    float offset = align == StrokeAlign::Inside ? width * 0.5f : align == StrokeAlign::Outside ? -width * 0.5f : 0.0f;
    float outside = width * 0.5f - offset;  // how far the stroke reaches beyond the outline
    Rect bounds = r.Expanded(outside + aa);
    if (CulledDevice(bounds)) return;
    u32 prim;
    GpuPrim& g = NewPrim(PrimType::RoundRect, 0, prim);
    SetRect(g.shape, r);
    SetRadii(g.radii, radii.Fitted(r.w, r.h));
    g.params[0] = width;
    g.params[1] = offset;
    SetPaint(g, p, r);
    SdfQuad(prim, r.Center(), r.Size() * 0.5f + Vec2(outside + aa));
}

void DrawList::FillCircle(Vec2 center, float radius, const Paint& p) { FillEllipse(center, {radius, radius}, p); }

void DrawList::StrokeCircle(Vec2 center, float radius, const Paint& p, float width) {
    StrokeEllipse(center, {radius, radius}, p, width);
}

void DrawList::FillEllipse(Vec2 center, Vec2 radii, const Paint& p) {
    float aa = AaWidth();
    if (!(radii.x > 0.0f) || !(radii.y > 0.0f) || aa <= 0.0f || p.IsFullyTransparent() || Opacity() <= 0.0f) return;
    Rect r = Rect::FromCenter(center, radii * 2.0f);
    if (CulledDevice(r.Expanded(aa))) return;
    u32 prim;
    GpuPrim& g = NewPrim(PrimType::Ellipse, 0, prim);
    SetRect(g.shape, r);
    SetPaint(g, p, r);
    SdfQuad(prim, center, radii + Vec2(aa));
}

void DrawList::StrokeEllipse(Vec2 center, Vec2 radii, const Paint& p, float width) {
    float aa = AaWidth();
    if (!(radii.x > 0.0f) || !(radii.y > 0.0f) || !(width > 0.0f) || aa <= 0.0f || p.IsFullyTransparent() ||
        Opacity() <= 0.0f)
        return;
    Rect r = Rect::FromCenter(center, radii * 2.0f);
    float m = width * 0.5f + aa;
    if (CulledDevice(r.Expanded(m))) return;
    u32 prim;
    GpuPrim& g = NewPrim(PrimType::Ellipse, 0, prim);
    SetRect(g.shape, r);
    g.params[0] = width;
    g.params[1] = 0.0f;  // centered on the outline
    SetPaint(g, p, r);
    SdfQuad(prim, center, radii + Vec2(m));
}

void DrawList::Line(Vec2 a, Vec2 b, const Paint& p, float width, LineCap cap) {
    float aa = AaWidth();
    if (!(width > 0.0f) || aa <= 0.0f || p.IsFullyTransparent() || Opacity() <= 0.0f) return;
    float hw = width * 0.5f;
    Rect paintBounds = Rect::FromMinMax(Vec2::Min(a, b), Vec2::Max(a, b)).Expanded(hw);
    if (CulledDevice(paintBounds.Expanded(aa))) return;
    u32 flags = cap == LineCap::Round ? kPrimFlagCapRound : cap == LineCap::Square ? kPrimFlagCapSquare : 0u;
    u32 prim;
    GpuPrim& g = NewPrim(PrimType::Line, flags, prim);
    Vec2 c = (a + b) * 0.5f;
    Set4(g.shape, c.x, c.y, paintBounds.w * 0.5f, paintBounds.h * 0.5f);
    Set4(g.radii, a.x - c.x, a.y - c.y, b.x - c.x, b.y - c.y);
    g.params[0] = width;
    SetPaint(g, p, paintBounds);

    // Quad oriented along the segment.
    Vec2 d = (b - a).Normalized();
    if (d.LengthSq() == 0.0f) d = {1.0f, 0.0f};
    Vec2 n = d.Perp() * (hw + aa);
    Vec2 along = d * ((cap == LineCap::Butt ? 0.0f : hw) + aa);
    const Vec2 corners[4] = {a - along + n, b + along + n, b + along - n, a - along - n};
    const u32 colors[4] = {kWhite, kWhite, kWhite, kWhite};
    u32 start = u32(indices_.size());
    PushQuad(prim, corners, c, nullptr, colors);
    CommitDraw(start, nullptr, false);
}

void DrawList::Arc(Vec2 center, float radius, float startAngle, float sweepAngle, const Paint& p, float width,
                   LineCap cap) {
    float aa = AaWidth();
    if (!(width > 0.0f) || !(radius >= 0.0f) || aa <= 0.0f || p.IsFullyTransparent() || Opacity() <= 0.0f) return;
    if (sweepAngle < 0.0f) {
        startAngle += sweepAngle;
        sweepAngle = -sweepAngle;
    }
    if (sweepAngle <= 0.0f) return;
    sweepAngle = std::min(sweepAngle, kTau);
    startAngle = std::fmod(startAngle, kTau);
    if (startAngle < 0.0f) startAngle += kTau;

    float hw = width * 0.5f;
    Rect circle = Rect::FromCenter(center, Vec2((radius + hw) * 2.0f));
    // Tight bounds: arc end points and the axis extremes it passes, grown by the stroke and caps.
    Vec2 mn = center + Vec2::FromAngle(startAngle, radius), mx = mn;
    auto add = [&](float ang) {
        Vec2 q = center + Vec2::FromAngle(ang, radius);
        mn = Vec2::Min(mn, q);
        mx = Vec2::Max(mx, q);
    };
    add(startAngle + sweepAngle);
    for (int k = 1; k <= 8; ++k) {
        float axis = float(k) * kPi * 0.5f;
        if (axis > startAngle && axis < startAngle + sweepAngle) add(axis);
    }
    float grow = (cap == LineCap::Square ? hw * 1.41422f : hw) + aa;
    Rect quad = Rect::FromMinMax(mn, mx).Expanded(grow);
    if (CulledDevice(quad)) return;

    u32 flags = cap == LineCap::Round ? kPrimFlagCapRound : cap == LineCap::Square ? kPrimFlagCapSquare : 0u;
    u32 prim;
    GpuPrim& g = NewPrim(PrimType::Arc, flags, prim);
    Set4(g.shape, center.x, center.y, radius + hw, radius + hw);
    Set4(g.radii, radius, width, startAngle, sweepAngle);
    SetPaint(g, p, circle);
    const Vec2 corners[4] = {quad.TopLeft(), quad.TopRight(), quad.BottomRight(), quad.BottomLeft()};
    const u32 colors[4] = {kWhite, kWhite, kWhite, kWhite};
    u32 start = u32(indices_.size());
    PushQuad(prim, corners, center, nullptr, colors);
    CommitDraw(start, nullptr, false);
}

void DrawList::Polyline(std::span<const Vec2> points, const Paint& p, const StrokeStyle& style, bool closed) {
    float aa = AaWidth();
    if (points.empty() || !(style.width > 0.0f) || aa <= 0.0f || p.IsFullyTransparent() || Opacity() <= 0.0f) return;
    Rect bounds = PointsBounds(points);
    float grow = style.width * 0.5f * std::max(1.0f, style.join == LineJoin::Miter ? style.miterLimit : 1.0f);
    if (style.cap == LineCap::Square) grow = std::max(grow, style.width * 0.71f);
    if (CulledDevice(bounds.Expanded(grow + aa))) return;
    Scratch& s = GetScratch();
    s.tess.Clear();
    TessContour c{points, closed};
    s.tess.Stroke({&c, 1}, style, aa, aa * 0.25f);
    EmitMesh(p, bounds.Expanded(style.width * 0.5f));
}

void DrawList::FillPolygon(std::span<const Vec2> points, const Paint& p) {
    float aa = AaWidth();
    if (points.size() < 3 || aa <= 0.0f || p.IsFullyTransparent() || Opacity() <= 0.0f) return;
    Rect bounds = PointsBounds(points);
    if (CulledDevice(bounds.Expanded(aa))) return;
    Scratch& s = GetScratch();
    s.tess.Clear();
    TessContour c{points, true};
    s.tess.Fill({&c, 1}, aa);
    EmitMesh(p, bounds);
}

void DrawList::Bezier(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, const Paint& p, const StrokeStyle& style) {
    float aa = AaWidth();
    if (!(style.width > 0.0f) || aa <= 0.0f || p.IsFullyTransparent() || Opacity() <= 0.0f) return;
    Scratch& s = GetScratch();
    s.points.clear();
    s.points.push_back(p0);
    FlattenCubic(p0, p1, p2, p3, aa * 0.25f, s.points);
    Polyline(std::span<const Vec2>(s.points), p, style, false);
}

void DrawList::FillPath(const Path& path, const Paint& p, FillRule rule) {
    float aa = AaWidth();
    if (path.Empty() || aa <= 0.0f || p.IsFullyTransparent() || Opacity() <= 0.0f) return;
    Rect bounds = path.Bounds();
    if (CulledDevice(bounds.Expanded(aa))) return;
    Scratch& s = GetScratch();
    path.Flatten(s.flat, aa * 0.25f);
    s.tessContours.clear();
    for (const auto& c : s.flat.contours) s.tessContours.push_back({s.flat.Points(c), true});
    s.tess.Clear();
    s.tess.Fill(s.tessContours, aa, rule);
    EmitMesh(p, bounds);
}

void DrawList::StrokePath(const Path& path, const Paint& p, const StrokeStyle& style) {
    float aa = AaWidth();
    if (path.Empty() || !(style.width > 0.0f) || aa <= 0.0f || p.IsFullyTransparent() || Opacity() <= 0.0f) return;
    Rect bounds = path.Bounds();
    float grow = style.width * 0.5f * std::max(1.0f, style.join == LineJoin::Miter ? style.miterLimit : 1.0f);
    if (style.cap == LineCap::Square) grow = std::max(grow, style.width * 0.71f);
    if (CulledDevice(bounds.Expanded(grow + aa))) return;
    Scratch& s = GetScratch();
    path.Flatten(s.flat, aa * 0.25f);
    s.tessContours.clear();
    for (const auto& c : s.flat.contours) s.tessContours.push_back({s.flat.Points(c), c.closed});
    s.tess.Clear();
    s.tess.Stroke(s.tessContours, style, aa, aa * 0.25f);
    EmitMesh(p, bounds.Expanded(style.width * 0.5f));
}

// ===========================================================================
// Effects
// ===========================================================================
void DrawList::Shadow(const Rect& shape, const CornerRadii& radii, const ShadowDesc& shadow) {
    float aa = AaWidth();
    Color color = shadow.color;
    color.a *= Opacity();
    if (shape.IsEmpty() || aa <= 0.0f || color.a <= 0.0f) return;
    float sigma = std::max(0.0f, shadow.blur) * 0.5f;
    CornerRadii rr = radii.Fitted(shape.w, shape.h);
    Rect moved = shape.Translated(shadow.offset);
    u32 prim;
    if (!shadow.inset) {
        // shape = casting rect moved by the offset (spread applied by the shader), extra = the
        // original shape for knockout.
        Rect quad = moved.Expanded(std::max(0.0f, shadow.spread) + sigma * 3.0f + aa);
        if (CulledDevice(quad)) return;
        GpuPrim& g = NewPrim(PrimType::Shadow, shadow.knockout ? kPrimFlagKnockout : 0u, prim);
        SetRect(g.shape, moved);
        SetRadii(g.radii, rr);
        SetRect(g.extra, shape);
        SetRadii(g.extraRadii, rr);
        g.params[2] = sigma;
        g.clipParams[1] = shadow.spread;
        Set4(g.color, color.r, color.g, color.b, color.a);
        SdfQuad(prim, quad.Center(), quad.Size() * 0.5f);
    } else {
        // shape = the visible area (inside the shape), extra = the moved rect whose outside casts
        // the shadow (shrunk by the spread in the shader).
        Rect quad = shape.Expanded(aa);
        if (CulledDevice(quad)) return;
        GpuPrim& g = NewPrim(PrimType::Shadow, kPrimFlagInset, prim);
        SetRect(g.shape, shape);
        SetRadii(g.radii, rr);
        SetRect(g.extra, moved);
        SetRadii(g.extraRadii, rr);
        g.params[2] = sigma;
        g.clipParams[1] = shadow.spread;
        Set4(g.color, color.r, color.g, color.b, color.a);
        SdfQuad(prim, shape.Center(), quad.Size() * 0.5f);
    }
}

void DrawList::BackdropBlur(const Rect& r, float radius, const CornerRadii& radii) {
    float aa = AaWidth();
    if (r.IsEmpty() || aa <= 0.0f || Opacity() <= 0.0f) return;
    Rect quad = r.Expanded(aa);
    if (CulledDevice(quad)) return;
    const Transform2D& t = transformStack_.back();
    float blurPx = std::max(0.0f, radius) * t.AverageScale() * pixelScale_;
    // Capture the device area under the shape plus the blur reach (sampling stays inside it).
    Rect dev = t.ApplyBounds(quad) * pixelScale_;
    Rect capture = dev.Expanded(blurPx).Intersect(clipStack_.back().devRect.Expanded(blurPx));
    Vec2 mn = capture.Min().Floor(), mx = Vec2(std::ceil(capture.Right()), std::ceil(capture.Bottom()));
    capture = Rect::FromMinMax(mn, mx);
    if (capture.IsEmpty()) return;

    DrawCmd c;
    c.type = DrawCmdType::Backdrop;
    c.rect = capture;
    c.blurRadius = blurPx;
    cmds_.push_back(c);

    u32 prim;
    GpuPrim& g = NewPrim(PrimType::Backdrop, 0, prim);
    SetRect(g.shape, r);
    SetRadii(g.radii, radii.Fitted(r.w, r.h));
    Set4(g.color, 1.0f, 1.0f, 1.0f, Opacity());
    // uv = position inside the captured region (0..1).
    const Vec2 corners[4] = {quad.TopLeft(), quad.TopRight(), quad.BottomRight(), quad.BottomLeft()};
    Vec2 uvs[4];
    for (int i = 0; i < 4; ++i) uvs[i] = (t.Apply(corners[i]) * pixelScale_ - capture.Min()) / capture.Size();
    const u32 colors[4] = {kWhite, kWhite, kWhite, kWhite};
    u32 start = u32(indices_.size());
    PushQuad(prim, corners, r.Center(), uvs, colors);
    CommitDraw(start, nullptr, false);
}

void DrawList::Noise(const Rect& r, const NoiseDesc& noise, const CornerRadii& radii) {
    float aa = AaWidth();
    if (r.IsEmpty() || aa <= 0.0f || !(noise.opacity > 0.0f) || Opacity() <= 0.0f) return;
    if (CulledDevice(r.Expanded(aa))) return;
    u32 prim;
    GpuPrim& g = NewPrim(PrimType::Noise, noise.colored ? kPrimFlagColorNoise : 0u, prim);
    SetRect(g.shape, r);
    SetRadii(g.radii, radii.Fitted(r.w, r.h));
    g.params[3] = noise.opacity;
    g.clipParams[2] = std::max(noise.scale, 1e-3f);
    g.clipParams[3] = noise.seed;
    Set4(g.color, 1.0f, 1.0f, 1.0f, Opacity());
    SdfQuad(prim, r.Center(), r.Size() * 0.5f + Vec2(aa));
}

// ===========================================================================
// Images & text
// ===========================================================================
void DrawList::Image(ITexture* texture, const Rect& dst, const Rect& uv, Color tint, const CornerRadii& radii) {
    float aa = AaWidth();
    tint.a *= Opacity();
    if (!texture || dst.IsEmpty() || aa <= 0.0f || tint.a <= 0.0f) return;
    Rect quad = dst.Expanded(aa);
    if (CulledDevice(quad)) return;
    u32 prim;
    GpuPrim& g = NewPrim(PrimType::Image, 0, prim);
    SetRect(g.shape, dst);
    SetRadii(g.radii, radii.Fitted(dst.w, dst.h));
    Set4(g.color, tint.r, tint.g, tint.b, tint.a);
    const Vec2 corners[4] = {quad.TopLeft(), quad.TopRight(), quad.BottomRight(), quad.BottomLeft()};
    Vec2 uvs[4];
    for (int i = 0; i < 4; ++i) uvs[i] = uv.Pos() + (corners[i] - dst.Pos()) / dst.Size() * uv.Size();
    const u32 colors[4] = {kWhite, kWhite, kWhite, kWhite};
    u32 start = u32(indices_.size());
    PushQuad(prim, corners, dst.Center(), uvs, colors);
    CommitDraw(start, texture, true);
}

void DrawList::Text(const FontPtr& font, float size, Vec2 topLeft, std::string_view text, const Paint& p,
                    const TextSpacing& spacing) {
    TextOptions o;
    o.spacing = spacing;
    TextLines(font, size, Rect(topLeft, Vec2(0.0f)), text, p, o, false);
}

void DrawList::Text(const FontPtr& font, float size, const Rect& box, std::string_view text, const Paint& p,
                    const TextOptions& options) {
    TextLines(font, size, box, text, p, options, true);
}

void DrawList::Text(const TextLayout& layout, Vec2 topLeft, const Paint& p) {
    DrawLayout(layout, Rect(topLeft, Vec2(0.0f)), p, TextOptions{}, false);
}

void DrawList::Text(const TextLayout& layout, const Rect& box, const Paint& p, const TextOptions& options) {
    DrawLayout(layout, box, p, options, true);
}

void DrawList::TextLines(const FontPtr& fontIn, float size, const Rect& box, std::string_view text, const Paint& p,
                         const TextOptions& options, bool boxed) {
    const FontPtr& fontPtr = fontIn ? fontIn : Font::Default();
    if (!fontPtr || text.empty() || !(size > 0.0f) || AaWidth() <= 0.0f || p.IsFullyTransparent() ||
        Opacity() <= 0.0f)
        return;
    TextLayout& layout = GetScratch().layout;
    bool wrap = boxed && options.wrap && box.w > 0.0f;
    layout.Set(fontPtr, size, text, wrap ? box.w : 0.0f, options.spacing);
    DrawLayout(layout, box, p, options, boxed);
    layout.Clear();  // keeps the buffers, releases the font
}

void DrawList::DrawLayout(const TextLayout& layout, const Rect& box, const Paint& p, const TextOptions& options,
                          bool boxed) {
    const Font* fontRaw = layout.GetFont().get();
    const float size = layout.FontSize();
    const std::vector<TextLine>& lines = layout.Lines();
    if (!fontRaw || layout.Text().empty() || lines.empty() || !(size > 0.0f) || AaWidth() <= 0.0f ||
        p.IsFullyTransparent() || Opacity() <= 0.0f)
        return;
    const Font& font = *fontRaw;
    const std::string_view text = layout.Text();
    const std::vector<PositionedGlyph>& glyphs = layout.Glyphs();

    FontMetrics m = font.GetMetrics(size);
    // Line boxes come from the layout (its spacing's line height, paragraph spacing in the line tops);
    // the glyphs sit centered in each box: half of the extra space above, half below (Figma / CSS).
    const float lh = layout.LineHeight() > 0.0f ? layout.LineHeight() : m.lineHeight;
    const float halfLeading = (lh - m.ascent - m.descent) * 0.5f;
    const float letterSpacing = layout.Spacing().letterSpacing.Resolve(size);
    const bool wrapped = layout.MaxWidth() > 0.0f;

    // Ellipsis: cut overflowing lines (no wrap) or the last line that fits in the box (wrap).
    size_t lineCount = lines.size();
    size_t ellipsisFrom = lineCount;  // lines at or after this index get "..." when they overflow
    bool forceLastEllipsis = false;
    if (boxed && options.ellipsis) {
        if (wrapped) {
            size_t maxLines = 1;  // lines whose box fits into the box height (at least one)
            while (maxLines < lineCount && lines[maxLines].top + lh <= box.h + 0.01f) ++maxLines;
            if (lineCount > maxLines) {
                lineCount = maxLines;
                forceLastEllipsis = true;
                ellipsisFrom = maxLines - 1;
            }
        } else {
            ellipsisFrom = 0;
        }
    }
    if (boxed && options.maxLines && lineCount > options.maxLines) {
        lineCount = options.maxLines;
        if (options.ellipsis) {
            forceLastEllipsis = true;
            ellipsisFrom = std::min(ellipsisFrom, lineCount - 1);
        }
    }
    Scratch& s = GetScratch();
    std::vector<PositionedGlyph>& ellipsis = s.ellipsis;
    float ellipsisW = 0.0f;
    if (boxed && options.ellipsis) {
        const bool hasEllipsisGlyph = font.FindGlyph(0x2026).index != 0;
        ellipsisW = LayoutRun(font, hasEllipsisGlyph ? std::string_view("\xE2\x80\xA6") : std::string_view("..."), size,
                              ellipsis, letterSpacing);
    }

    const float blockH = lines[lineCount - 1].top + lh;
    float y0 = box.y;
    if (boxed) {
        if (options.valign == TextVAlign::Center) y0 += (box.h - blockH) * 0.5f;
        else if (options.valign == TextVAlign::Bottom) y0 += box.h - blockH;
    }
    Rect paintBounds = box;
    if (!boxed) {
        float w = 0.0f;
        for (size_t i = 0; i < lineCount; ++i) w = std::max(w, lines[i].width);
        paintBounds = Rect(box.Pos(), Vec2(w, blockH));
    }

    u32 prim = ~0u;
    for (size_t i = 0; i < lineCount; ++i) {
        const TextLine& line = lines[i];
        const float y = y0 + line.top;
        std::span<const PositionedGlyph> run(glyphs.data() + line.glyphBegin, line.glyphEnd - line.glyphBegin);
        float width = line.width;
        bool cut = false;
        if (i >= ellipsisFrom && (width > box.w || (forceLastEllipsis && i + 1 == lineCount))) {
            // Longest logical prefix [line.begin, keepEnd) that leaves room for the ellipsis; spaces before
            // the ellipsis are dropped. Cluster widths are summed in logical order, so this works for
            // right-to-left and mixed lines too.
            std::vector<std::pair<u32, float>>& clusters = s.clusters;
            clusters.clear();
            for (const PositionedGlyph& g : run) clusters.push_back({g.cluster, g.advance});
            std::sort(clusters.begin(), clusters.end());
            size_t keepEnd = line.begin;
            float keepW = 0.0f, acc = 0.0f;
            bool anyRtl = line.rtl;
            for (const PositionedGlyph& g : run) anyRtl |= g.rtl;
            for (size_t k = 0; k < clusters.size();) {
                const u32 c = clusters[k].first;
                float a = 0.0f;
                while (k < clusters.size() && clusters[k].first == c) a += clusters[k++].second;
                if (acc + a + ellipsisW > box.w) break;
                acc += a;
                const char ch = c < text.size() ? text[c] : '\0';
                if (ch != ' ' && ch != '\t') {
                    keepEnd = k < clusters.size() ? clusters[k].first : line.end;
                    keepW = acc;
                }
            }
            if (!anyRtl) {
                size_t keep = 0;  // left-to-right: the logical prefix is a visual prefix
                while (keep < run.size() && run[keep].cluster < keepEnd) ++keep;
                run = run.first(keep);
            } else {
                keepW = LayoutRun(font, text.substr(line.begin, keepEnd - line.begin), size, s.cutGlyphs, letterSpacing);
                run = s.cutGlyphs;
            }
            width = keepW + ellipsisW;
            cut = true;
        }
        float x = box.x;
        if (boxed) {
            if (options.align == TextAlign::Center) x += (box.w - width) * 0.5f;
            else if (options.align == TextAlign::Right) x += box.w - width;
        }
        if (CulledDevice(Rect(x, y, std::max(width, 1.0f), lh))) continue;
        Vec2 pen(x, y + halfLeading + m.ascent);
        if (!cut) {
            GlyphRun(size, pen, run, prim, p, paintBounds);
        } else if (line.rtl) {  // right-to-left paragraph: the ellipsis ends the line on the left
            GlyphRun(size, pen, ellipsis, prim, p, paintBounds);
            GlyphRun(size, pen + Vec2(ellipsisW, 0.0f), run, prim, p, paintBounds);
        } else {
            GlyphRun(size, pen, run, prim, p, paintBounds);
            GlyphRun(size, pen + Vec2(width - ellipsisW, 0.0f), ellipsis, prim, p, paintBounds);
        }
    }
}

namespace {

// CPAL palette 0 of a font with color glyphs, as RGBA8 (straight alpha).
const std::vector<u32>& ColorPalette(const Font::Impl& im) {
    if (!im.paletteLoaded) {
        im.paletteLoaded = true;
        unsigned count = hb_ot_color_palette_get_colors(im.hbFace, 0, 0, nullptr, nullptr);
        std::vector<hb_color_t> colors(count);
        hb_ot_color_palette_get_colors(im.hbFace, 0, 0, &count, colors.data());
        im.palette.resize(count);
        for (unsigned i = 0; i < count; ++i) {
            const hb_color_t c = colors[i];
            im.palette[i] = u32(hb_color_get_red(c)) | (u32(hb_color_get_green(c)) << 8) |
                            (u32(hb_color_get_blue(c)) << 16) | (u32(hb_color_get_alpha(c)) << 24);
        }
    }
    return im.palette;
}

} // namespace

void DrawList::GlyphRun(float size, Vec2 pen, std::span<const PositionedGlyph> run, u32& prim, const Paint& p,
                        const Rect& paintBounds) {
    if (run.empty()) return;
    const Transform2D& t = transformStack_.back();
    const bool snap = t.IsTranslationOnly();
    const float scale = snap ? 1.0f : t.AverageScale();
    const float devSize = size * pixelScale_ * scale;  // rasterization size in device pixels
    const float q = FontSystem::QuantizeSize(devSize);
    FontSystem& fs = FontSystem::Get();
    const u32 start = u32(indices_.size());
    u32 colorPrim = ~0u;  // color glyph layers: white paint (keeps the text opacity), color in the vertices

    // Baseline origin in device pixels (snapped vertically for crisp text).
    Vec2 baseDev = t.Apply(pen) * pixelScale_;
    baseDev.y = std::round(baseDev.y);

    auto emit = [&](const AtlasGlyph* ag, const PositionedGlyph& g, float gx, float gy, u32 primIndex, u32 color) {
        const Vec2 uvs[4] = {{ag->u0, ag->v0}, {ag->u1, ag->v0}, {ag->u1, ag->v1}, {ag->u0, ag->v1}};
        const u32 colors[4] = {color, color, color, color};
        u32 base = u32(vertices_.size());
        if (snap) {
            // Device-pixel aligned quad, texels map 1:1.
            float x0 = gx + float(ag->left), y0 = gy - float(ag->top);
            float x1 = x0 + float(ag->width), y1 = y0 + float(ag->height);
            const Vec2 dev[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
            Vec2 offset(t.tx, t.ty);
            for (int i = 0; i < 4; ++i) {
                Vec2 pos = dev[i] / pixelScale_;
                vertices_.push_back({pos, uvs[i], pos - offset, colors[i], primIndex});
            }
            indices_.insert(indices_.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
        } else {
            // Transformed text: bitmap pixels scaled back to user units.
            float f = size / q;
            float x0 = pen.x + g.x + float(ag->left) * f, y0 = pen.y + g.y - float(ag->top) * f;
            float x1 = x0 + float(ag->width) * f, y1 = y0 + float(ag->height) * f;
            const Vec2 corners[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
            PushQuad(primIndex, corners, Vec2(), uvs, colors);
        }
    };
    auto textPrim = [&]() {
        if (prim == ~0u) {
            GpuPrim& gp = NewPrim(PrimType::Glyph, 0, prim);
            Set4(gp.shape, 0.0f, 0.0f, paintBounds.w * 0.5f, paintBounds.h * 0.5f);
            SetPaint(gp, p, paintBounds);
        }
        return prim;
    };

    for (const PositionedGlyph& g : run) {
        if (!g.font) continue;
        int sub = 0;
        float gx = 0.0f, gy = 0.0f;
        if (snap) {
            gx = baseDev.x + g.x * pixelScale_;
            float fx = std::floor(gx);
            sub = int((gx - fx) * float(FontSystem::kSubpixelBins) + 0.5f);
            if (sub >= FontSystem::kSubpixelBins) {
                fx += 1.0f;
                sub = 0;
            }
            gx = fx;
            gy = baseDev.y + std::round(g.y * pixelScale_);
        }
        const Font::Impl& im = *g.font->GetImpl();
        if (im.hasColorLayers) {
            // COLR v0 color glyph (emoji): stacked monochrome layers, each in a CPAL palette color
            // (0xFFFF = the text color).
            hb_ot_color_layer_t layers[16];
            unsigned total = hb_ot_color_glyph_get_layers(im.hbFace, g.index, 0, nullptr, nullptr);
            if (total > 0) {
                const std::vector<u32>& palette = ColorPalette(im);
                for (unsigned offset = 0; offset < total;) {
                    unsigned count = 16;
                    hb_ot_color_glyph_get_layers(im.hbFace, g.index, offset, &count, layers);
                    if (count == 0) break;
                    for (unsigned k = 0; k < count; ++k) {
                        const AtlasGlyph* ag = fs.GetGlyph(im, layers[k].glyph, devSize, sub);
                        if (!ag) continue;
                        const unsigned ci = layers[k].color_index;
                        if (ci == 0xFFFF || ci >= palette.size()) {
                            emit(ag, g, gx, gy, textPrim(), kWhite);
                            continue;
                        }
                        if (colorPrim == ~0u) {
                            GpuPrim& gp = NewPrim(PrimType::Glyph, 0, colorPrim);
                            Set4(gp.shape, 0.0f, 0.0f, paintBounds.w * 0.5f, paintBounds.h * 0.5f);
                            SetPaint(gp, Paint(Colors::White.WithAlpha(p.color.a)), paintBounds);
                        }
                        emit(ag, g, gx, gy, colorPrim, palette[ci]);
                    }
                    offset += count;
                }
                continue;
            }
        }
        const AtlasGlyph* ag = fs.GetGlyph(im, g.index, devSize, sub);
        if (!ag) continue;
        emit(ag, g, gx, gy, textPrim(), kWhite);
    }
    CommitDraw(start, nullptr, true);
}

} // namespace ideX
