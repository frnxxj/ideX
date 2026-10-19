#include "ideX/render/Svg.h"

#include "ideX/render/DrawList.h"

#include "Tessellator.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>

// nanosvg is compiled into its own namespace (C++ linkage), so an application that embeds its own
// copy of nanosvg does not collide with ours. The C headers it includes are already included above.
#ifdef _MSC_VER
// C4702 (unreachable code in nanosvg) is reported by the optimizer after the push/pop below has ended,
// so it is disabled for the rest of this file.
#pragma warning(disable : 4702)
#pragma warning(push, 0)
#endif
#define NANOSVG_CPLUSPLUS
#define NANOSVG_IMPLEMENTATION
namespace ideX::nsvg {
#include "../../third_party/nanosvg/nanosvg.h"
} // namespace ideX::nsvg
#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace ideX {

using namespace nsvg;

// ===========================================================================
// Mesh cache
// ===========================================================================
struct SvgMeshCache {
    struct Mesh {
        std::vector<TessVertex> vertices;
        std::vector<u32> indices;
    };
    struct Entry {
        float scale = 0.0f;  // device pixels per image unit the meshes were built for
        u64 lastUse = 0;
        std::vector<Mesh> fills, strokes;  // per shape
    };
    std::vector<Entry> entries;
    u64 tick = 0;
};

namespace {

// A cached mesh is reused while the device-pixel scale stays within this factor: the AA fringe is
// then within 10% of one pixel and the flattening error well under the visible threshold.
constexpr float kScaleTolerance = 1.1f;
constexpr size_t kMaxCacheEntries = 4;  // e.g. the same icon drawn at a few sizes per frame

struct BuildScratch {
    Tessellator tess;
    std::vector<Path::Contour> contours;
    std::vector<TessContour> tessContours;
};

void Tessellate(const SvgShape& s, float aa, SvgMeshCache::Mesh& fill, SvgMeshCache::Mesh& stroke) {
    static thread_local BuildScratch b;
    b.contours.clear();
    s.path.Flatten(b.contours, aa * 0.25f);
    auto copy = [&](SvgMeshCache::Mesh& m) {
        m.vertices.assign(b.tess.vertices.begin(), b.tess.vertices.end());
        m.indices.assign(b.tess.indices.begin(), b.tess.indices.end());
    };
    if (s.hasFill) {
        b.tessContours.clear();
        for (const Path::Contour& c : b.contours) b.tessContours.push_back({c.points, true});
        b.tess.Clear();
        b.tess.Fill(b.tessContours, aa, s.fillRule);
        copy(fill);
    }
    if (s.hasStroke) {
        b.tessContours.clear();
        for (const Path::Contour& c : b.contours) b.tessContours.push_back({c.points, c.closed});
        b.tess.Clear();
        b.tess.Stroke(b.tessContours, s.strokeStyle, aa, aa * 0.25f);
        copy(stroke);
    }
}

const SvgMeshCache::Entry& MeshesFor(SvgMeshCache& cache, std::span<const SvgShape> shapes, float scale) {
    ++cache.tick;
    for (SvgMeshCache::Entry& e : cache.entries) {
        float ratio = scale / e.scale;
        if (ratio <= kScaleTolerance && ratio >= 1.0f / kScaleTolerance) {
            e.lastUse = cache.tick;
            return e;
        }
    }
    SvgMeshCache::Entry* e = nullptr;
    if (cache.entries.size() < kMaxCacheEntries) {
        e = &cache.entries.emplace_back();
    } else {
        e = &*std::min_element(cache.entries.begin(), cache.entries.end(),
                               [](const auto& a, const auto& b) { return a.lastUse < b.lastUse; });
    }
    e->scale = scale;
    e->lastUse = cache.tick;
    e->fills.resize(shapes.size());
    e->strokes.resize(shapes.size());
    for (size_t i = 0; i < shapes.size(); ++i) Tessellate(shapes[i], 1.0f / scale, e->fills[i], e->strokes[i]);
    return *e;
}

// ===========================================================================
// nanosvg -> ideX conversion
// ===========================================================================
Color ToColor(unsigned int abgr) {
    return Color(RGBA8{u8(abgr & 0xFFu), u8((abgr >> 8) & 0xFFu), u8((abgr >> 16) & 0xFFu), u8(abgr >> 24)});
}

// `currentColor` is not understood by nanosvg: the source is rewritten to use a color that does not
// otherwise occur in it, and paints of that color are flagged.
struct CurrentColor {
    bool used = false;
    unsigned int rgb = 0;  // nanosvg layout 0x00BBGGRR
};

// nanosvg reads unitless gradient coordinates as pixels even in objectBoundingBox units (the default),
// where they are fractions of the shape's bounds: x2="1" must become x2="100%".
void FixBoundingBoxUnits(std::string& text) {
    static constexpr const char* kAttrs[] = {"x1", "y1", "x2", "y2", "cx", "cy", "r", "fx", "fy"};
    for (size_t pos = text.find('<'); pos != std::string::npos; pos = text.find('<', pos + 1)) {
        std::string_view rest = std::string_view(text).substr(pos + 1);
        if (!rest.starts_with("linearGradient") && !rest.starts_with("radialGradient")) continue;
        size_t end = text.find('>', pos);
        if (end == std::string::npos) return;
        std::string tag = text.substr(pos, end - pos);
        if (tag.find("userSpaceOnUse") != std::string::npos) continue;
        bool changed = false;
        for (const char* name : kAttrs) {
            size_t len = std::strlen(name);
            for (size_t a = tag.find(name); a != std::string::npos; a = tag.find(name, a + 1)) {
                if (!std::isspace(static_cast<unsigned char>(tag[a - 1]))) continue;
                size_t q = a + len;
                while (q < tag.size() && std::isspace(static_cast<unsigned char>(tag[q]))) ++q;
                if (q >= tag.size() || tag[q] != '=') continue;
                ++q;
                while (q < tag.size() && std::isspace(static_cast<unsigned char>(tag[q]))) ++q;
                if (q >= tag.size() || (tag[q] != '"' && tag[q] != '\'')) continue;
                size_t close = tag.find(tag[q], q + 1);
                if (close == std::string::npos) break;
                std::string value = tag.substr(q + 1, close - q - 1);
                char* parsedEnd = nullptr;
                double v = std::strtod(value.c_str(), &parsedEnd);
                while (parsedEnd && *parsedEnd && std::isspace(static_cast<unsigned char>(*parsedEnd))) ++parsedEnd;
                if (parsedEnd == value.c_str() || !parsedEnd || *parsedEnd) continue;  // has a unit or %
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%g%%", v * 100.0);
                tag.replace(q + 1, close - q - 1, buf);
                changed = true;
                break;
            }
        }
        if (changed) text.replace(pos, end - pos, tag);
    }
}

std::string PrepareSource(std::string_view svg, CurrentColor& cc) {
    std::string text(svg);
    FixBoundingBoxUnits(text);
    constexpr std::string_view kKeyword = "currentColor";
    if (text.find(kKeyword) == std::string::npos) return text;
    auto containsNoCase = [&](const char* hex) {
        auto it = std::search(text.begin(), text.end(), hex, hex + 7, [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
        });
        return it != text.end();
    };
    char hex[8] = {};
    unsigned r = 0, g = 0, b = 0;
    for (unsigned k = 0; k < 64; ++k) {
        r = 0xFEu - k;
        g = 0x01u + k;
        b = 0xFDu - k * 2u;
        std::snprintf(hex, sizeof(hex), "#%02X%02X%02X", r, g, b);
        if (!containsNoCase(hex)) break;
    }
    cc.used = true;
    cc.rgb = r | (g << 8) | (b << 16);
    std::string out;
    out.reserve(text.size());
    for (size_t pos = 0;;) {
        size_t hit = text.find(kKeyword, pos);
        out.append(text, pos, hit == std::string::npos ? std::string::npos : hit - pos);
        if (hit == std::string::npos) break;
        out.append(hex);
        pos = hit + kKeyword.size();
    }
    return out;
}

void SetStops(Paint& p, const NSVGgradient& g) {
    // Paint holds up to kMaxGradientStops: longer gradients are resampled (first and last kept).
    int n = g.nstops;
    if (n <= kMaxGradientStops) {
        for (int i = 0; i < n; ++i) p.AddStop(g.stops[i].offset, ToColor(g.stops[i].color));
        return;
    }
    for (int k = 0; k < kMaxGradientStops; ++k) {
        int i = int(std::lround(float(k) * float(n - 1) / float(kMaxGradientStops - 1)));
        p.AddStop(g.stops[i].offset, ToColor(g.stops[i].color));
    }
}

// Returns false for "none". nanosvg stores the inverse gradient transform (image space -> gradient
// space: linear gradients run along y from 0 to 1, radial ones are the unit circle).
bool ToPaint(const NSVGpaint& src, const CurrentColor& cc, Paint& out, bool& current) {
    current = false;
    switch (src.type) {
    case NSVG_PAINT_COLOR:
        out = Paint(ToColor(src.color));
        current = cc.used && (src.color & 0xFFFFFFu) == cc.rgb;
        return true;
    case NSVG_PAINT_LINEAR_GRADIENT:
    case NSVG_PAINT_RADIAL_GRADIENT: {
        const NSVGgradient& g = *src.gradient;
        const float* m = g.xform;  // x' = m0 x + m2 y + m4, y' = m1 x + m3 y + m5
        out = Paint();
        out.color = Colors::White;
        SetStops(out, g);
        if (out.stopCount == 0) return false;
        if (src.type == NSVG_PAINT_LINEAR_GRADIENT) {
            // t = dot(row, x) + m5. Any affine map keeps the iso-lines parallel, so it is a plain
            // linear gradient from the point where t = 0 along row / |row|^2.
            Vec2 row(m[1], m[3]);
            float l2 = row.LengthSq();
            if (l2 < 1e-12f) {
                out = Paint(out.stops[out.stopCount - 1].color);
                return true;
            }
            Vec2 d = row / l2;
            out.type = PaintType::Linear;
            out.p0 = d * -m[5];
            out.p1 = out.p0 + d;
            return true;
        }
        // Radial: the unit circle mapped back to image space is an ellipse. Its axes are the
        // eigenvectors of M M^T, M being the inverse of the stored matrix.
        float det = m[0] * m[3] - m[2] * m[1];
        if (std::fabs(det) < 1e-12f) {
            out = Paint(out.stops[out.stopCount - 1].color);
            return true;
        }
        float a = m[3] / det, c = -m[2] / det, b = -m[1] / det, d = m[0] / det;  // M = [a c; b d]
        Vec2 center(-(a * m[4] + c * m[5]), -(b * m[4] + d * m[5]));
        float s00 = a * a + c * c, s01 = a * b + c * d, s11 = b * b + d * d;
        float half = (s00 + s11) * 0.5f, disc = std::sqrt(((s00 - s11) * 0.5f) * ((s00 - s11) * 0.5f) + s01 * s01);
        out.type = PaintType::Radial;
        out.p0 = center;
        out.p1 = Vec2(std::sqrt(half + disc), std::sqrt(std::max(half - disc, 0.0f)));
        out.angle = 0.5f * std::atan2(2.0f * s01, s00 - s11);
        return true;
    }
    default: return false;
    }
}

void BuildPath(const NSVGshape& s, Path& path) {
    for (const NSVGpath* p = s.paths; p; p = p->next) {
        if (p->npts < 1) continue;
        const float* pts = p->pts;
        Vec2 cur(pts[0], pts[1]);
        path.MoveTo(cur);
        for (int i = 0; i + 3 < p->npts; i += 3) {
            Vec2 c1(pts[(i + 1) * 2], pts[(i + 1) * 2 + 1]);
            Vec2 c2(pts[(i + 2) * 2], pts[(i + 2) * 2 + 1]);
            Vec2 e(pts[(i + 3) * 2], pts[(i + 3) * 2 + 1]);
            // nanosvg stores lines as cubics with controls at 1/3 and 2/3.
            float eps = 1e-4f * ((e - cur).Length() + 1.0f);
            bool line = (c1 - Lerp(cur, e, 1.0f / 3.0f)).LengthSq() <= eps * eps &&
                        (c2 - Lerp(cur, e, 2.0f / 3.0f)).LengthSq() <= eps * eps;
            if (line) path.LineTo(e);
            else path.CubicTo(c1, c2, e);
            cur = e;
        }
        if (p->closed) path.Close();
    }
}

bool StrokeBeforeFill(unsigned char order) {
    int fillPos = 3, strokePos = 3;
    for (int k = 0; k < 3; ++k) {
        int v = (order >> (k * 2)) & 3;
        if (v == NSVG_PAINT_FILL && fillPos == 3) fillPos = k;
        if (v == NSVG_PAINT_STROKE && strokePos == 3) strokePos = k;
    }
    return strokePos < fillPos;
}

// Same as nsvgParse, but keeps the viewBox the parser resolved.
NSVGimage* Parse(char* text, Rect& viewBox) {
    NSVGparser* p = nsvg__createParser();
    if (!p) return nullptr;
    p->dpi = 96.0f;
    nsvg__parseXML(text, nsvg__startElement, nsvg__endElement, nsvg__content, p);
    nsvg__createGradients(p);
    nsvg__scaleToViewbox(p, "px");
    viewBox = {p->viewMinx, p->viewMiny, p->viewWidth, p->viewHeight};
    NSVGimage* image = p->image;
    p->image = nullptr;
    nsvg__deleteParser(p);
    return image;
}

Paint ResolvePaint(const Paint& src, bool current, const SvgDrawOptions& o, float opacity) {
    Paint p = src;
    if (o.tint) {
        const Color& t = *o.tint;
        if (p.IsGradient()) {
            for (int i = 0; i < p.stopCount; ++i) p.stops[i].color = t.WithAlpha(p.stops[i].color.a);
            p.color.a *= t.a;
        } else {
            p.color = t.WithAlpha(p.color.a * t.a);
        }
    } else if (current) {
        p.color = o.currentColor.WithAlpha(p.color.a * o.currentColor.a);
    }
    return p.WithOpacity(opacity);
}

} // namespace

// ===========================================================================
// SvgImage
// ===========================================================================
SvgImage::SvgImage() = default;
SvgImage::~SvgImage() = default;
SvgImage::SvgImage(SvgImage&&) noexcept = default;
SvgImage& SvgImage::operator=(SvgImage&&) noexcept = default;

void SvgImage::Clear() {
    size_ = {};
    viewBox_ = {};
    shapes_.clear();
    InvalidateCache();
}

void SvgImage::InvalidateCache() {
    if (cache_) cache_->entries.clear();
}

size_t SvgImage::CachedScaleCount() const { return cache_ ? cache_->entries.size() : 0; }

bool SvgImage::LoadFromMemory(std::string_view svg) {
    Clear();
    CurrentColor cc;
    std::string text = PrepareSource(svg, cc);
    NSVGimage* image = Parse(text.data(), viewBox_);
    if (!image) return false;
    for (const NSVGshape* s = image->shapes; s; s = s->next) {
        if (!(s->flags & NSVG_FLAGS_VISIBLE)) continue;
        SvgShape out;
        out.id = s->id;
        BuildPath(*s, out.path);
        if (out.path.Empty()) continue;
        out.hasFill = ToPaint(s->fill, cc, out.fill, out.fillCurrentColor);
        out.hasStroke = s->strokeWidth > 0.0f && ToPaint(s->stroke, cc, out.stroke, out.strokeCurrentColor);
        if (!out.hasFill && !out.hasStroke) continue;
        out.fillRule = s->fillRule == NSVG_FILLRULE_EVENODD ? FillRule::EvenOdd : FillRule::NonZero;
        StrokeStyle& st = out.strokeStyle;
        st.width = s->strokeWidth;
        st.cap = s->strokeLineCap == NSVG_CAP_ROUND ? LineCap::Round
                 : s->strokeLineCap == NSVG_CAP_SQUARE ? LineCap::Square : LineCap::Butt;
        st.join = s->strokeLineJoin == NSVG_JOIN_ROUND ? LineJoin::Round
                  : s->strokeLineJoin == NSVG_JOIN_BEVEL ? LineJoin::Bevel : LineJoin::Miter;
        st.miterLimit = s->miterLimit;
        st.dashCount = u8(std::clamp(int(s->strokeDashCount), 0, int(st.dashes.size())));
        for (int i = 0; i < st.dashCount; ++i) st.dashes[size_t(i)] = s->strokeDashArray[i];
        st.dashOffset = s->strokeDashOffset;
        out.strokeFirst = StrokeBeforeFill(s->paintOrder);
        out.opacity = s->opacity;
        out.bounds = Rect::FromMinMax({s->bounds[0], s->bounds[1]}, {s->bounds[2], s->bounds[3]});
        shapes_.push_back(std::move(out));
    }
    size_ = {image->width, image->height};
    nsvgDelete(image);
    if (!IsValid()) {
        Clear();
        return false;
    }
    return true;
}

bool SvgImage::LoadFromFile(const std::string& utf8Path) {
    std::ifstream file(std::filesystem::path(reinterpret_cast<const char8_t*>(utf8Path.c_str())), std::ios::binary);
    if (!file) {
        Clear();
        return false;
    }
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    return LoadFromMemory(text);
}

std::shared_ptr<SvgImage> SvgImage::FromMemory(std::string_view svg) {
    auto image = std::make_shared<SvgImage>();
    return image->LoadFromMemory(svg) ? image : nullptr;
}

std::shared_ptr<SvgImage> SvgImage::FromFile(const std::string& utf8Path) {
    auto image = std::make_shared<SvgImage>();
    return image->LoadFromFile(utf8Path) ? image : nullptr;
}

// ===========================================================================
// DrawList::Svg
// ===========================================================================
void DrawList::Svg(const SvgImage& image, const Rect& dst, const SvgDrawOptions& o) {
    if (!image.IsValid() || dst.IsEmpty() || !(o.opacity > 0.0f) || Opacity() <= 0.0f || AaWidth() <= 0.0f) return;
    Vec2 size = image.Size();
    Vec2 scale = dst.Size() / size;
    if (o.fit == SvgFit::Contain) scale = Vec2(std::min(scale.x, scale.y));
    else if (o.fit == SvgFit::Cover) scale = Vec2(std::max(scale.x, scale.y));
    Vec2 drawn = size * scale;
    Vec2 origin = dst.Pos() + (dst.Size() - drawn) * Vec2(Saturate(o.align.x), Saturate(o.align.y));
    const bool clip = o.fit == SvgFit::Cover;
    if (clip && CulledDevice(dst)) return;

    if (clip) PushClipRect(dst);
    PushTransform(Transform2D{scale.x, 0.0f, 0.0f, scale.y, origin.x, origin.y});
    PushOpacity(o.opacity);
    float pixels = Transform().AverageScale() * pixelScale_;  // device pixels per image unit
    if (!image.cache_) image.cache_ = std::make_unique<SvgMeshCache>();
    const SvgMeshCache::Entry& meshes = MeshesFor(*image.cache_, image.Shapes(), pixels);

    std::span<const SvgShape> shapes = image.Shapes();
    for (size_t i = 0; i < shapes.size(); ++i) {
        const SvgShape& s = shapes[i];
        float grow = 0.0f;
        if (s.hasStroke) {
            grow = s.strokeStyle.width * 0.5f *
                   std::max(1.0f, s.strokeStyle.join == LineJoin::Miter ? s.strokeStyle.miterLimit : 1.0f);
            if (s.strokeStyle.cap == LineCap::Square) grow = std::max(grow, s.strokeStyle.width * 0.71f);
        }
        if (CulledDevice(s.bounds.Expanded(grow + 1.0f / pixels))) continue;
        auto fill = [&] {
            const SvgMeshCache::Mesh& m = meshes.fills[i];
            if (!s.hasFill || m.indices.empty()) return;
            Paint p = ResolvePaint(s.fill, s.fillCurrentColor, o, s.opacity);
            if (!p.IsFullyTransparent())
                EmitMesh(m.vertices.data(), m.vertices.size(), m.indices.data(), m.indices.size(), p, s.bounds);
        };
        auto stroke = [&] {
            const SvgMeshCache::Mesh& m = meshes.strokes[i];
            if (!s.hasStroke || m.indices.empty()) return;
            Paint p = ResolvePaint(s.stroke, s.strokeCurrentColor, o, s.opacity);
            if (!p.IsFullyTransparent())
                EmitMesh(m.vertices.data(), m.vertices.size(), m.indices.data(), m.indices.size(), p,
                         s.bounds.Expanded(s.strokeStyle.width * 0.5f));
        };
        if (s.strokeFirst) {
            stroke();
            fill();
        } else {
            fill();
            stroke();
        }
    }
    PopOpacity();
    PopTransform();
    if (clip) PopClipRect();
}

} // namespace ideX
