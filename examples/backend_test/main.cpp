// backend_test: exercises dx11::Backend (dx12::Backend with --dx12), dx11::SwapChain and the Win32 layer
// without DrawList/Renderer.
// The RenderFrame (vertices, GpuPrims, DrawCmds), the gradient LUT and an R8 "font atlas" (labels drawn
// with GDI) are built by hand here, following the contract in include/ideX/render/RenderBackend.h.
//
//   backend_test                      interactive window (animated blur radius, mouse-follow ring)
//   backend_test --screenshot a.png   render a fixed frame, save it as PNG and exit
//   backend_test --log-input          print translated input events to the console
//   --warp                            use the WARP software rasterizer (reference images)
//   --device-loss                     with --screenshot: recreate the device and check the frame is unchanged
//   --debug-shaders                   compile the HLSL at runtime (BackendOptions::debugShaders)
//   --embedded-out <dir>              with --screenshot: also save the embedded-mode host targets there
//   --compare golden.png              with --screenshot: compare the frame with a reference image; fails when
//     [--tolerance 8]                 more than --max-diff-percent of the texels differ by more than
//     [--max-diff-percent 0.5]        --tolerance in a channel; --diff writes |golden - frame| x 8
//     [--diff diff.png]
//   --strict-debug-layer              fail when the D3D11 debug layer reports warnings (or is missing)
//   --scale <s>                       with --screenshot: render at this pixel scale instead of the DPI's
//   --dx12                            with --screenshot: render through dx12::Backend into an offscreen target
//                                     (same scene, reference image and checks; the debug layer is D3D12's)
#include "ideX/backends/dx11/DX11Backend.h"
#include "ideX/backends/dx11/DX11SwapChain.h"
#if defined(IDEX_BACKEND_DX12)
#include "ideX/backends/dx12/DX12Backend.h"
#endif
#include "ideX/platform/win32/Win32Platform.h"
#include "ideX/render/Path.h"  // StrokeAlign

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <d3d11.h>
#if defined(IDEX_BACKEND_DX12)
#include <d3d12.h>
#endif
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

using namespace ideX;
using Microsoft::WRL::ComPtr;

namespace {

u32 Pack(const Color& c) {
    auto b = [](float v) { return (u32)std::lround(Saturate(v) * 255.0f); };
    return b(c.r) | (b(c.g) << 8) | (b(c.b) << 16) | (b(c.a) << 24);
}

// ===========================================================================
// Gradient LUT rows (straight alpha, 256 x 256 RGBA8)
// ===========================================================================
enum LutRow : int { kRowVioletSkyEmerald, kRowSunset, kRowRainbow, kRowAmberRedIndigo, kRowText, kRowFade, kRowCount };

std::vector<u8> BuildLut() {
    std::vector<u8> px(256 * 256 * 4, 0);
    auto row = [&](int r, std::initializer_list<GradientStop> stops) {
        std::vector<GradientStop> s(stops);
        for (int x = 0; x < 256; ++x) {
            float t = (float)x / 255.0f;
            Color c = s.front().color;
            for (size_t i = 1; i < s.size(); ++i) {
                if (t <= s[i].offset) {
                    float k = InverseLerp(s[i - 1].offset, s[i].offset, t);
                    // Interpolate premultiplied, store straight (like the Renderer will).
                    Color a = s[i - 1].color.Premultiplied(), b = s[i].color.Premultiplied();
                    c = Color(Lerp(a.r, b.r, k), Lerp(a.g, b.g, k), Lerp(a.b, b.b, k), Lerp(a.a, b.a, k)).Unpremultiplied();
                    break;
                }
                c = s[i].color;
            }
            u32 v = Pack(c);
            std::memcpy(&px[(size_t(r) * 256 + x) * 4], &v, 4);
        }
    };
    row(kRowVioletSkyEmerald, {{0, Colors::Violet}, {0.5f, Colors::Sky}, {1, Colors::Emerald}});
    row(kRowSunset, {{0, Colors::Amber}, {0.55f, Color::Hex(0xEC4899)}, {1, Color::Hex(0xEC4899).WithAlpha(0)}});
    row(kRowRainbow, {{0, Colors::Red}, {0.17f, Colors::Amber}, {0.33f, Colors::Lime}, {0.5f, Colors::Cyan},
                      {0.67f, Colors::Blue}, {0.83f, Colors::Violet}, {1, Colors::Red}});
    row(kRowAmberRedIndigo, {{0, Colors::Amber}, {0.5f, Colors::Red}, {1, Colors::Indigo}});
    row(kRowText, {{0, Colors::Cyan}, {1, Color::Hex(0xF0ABFC)}});
    row(kRowFade, {{0, Colors::White}, {1, Colors::White.WithAlpha(0)}});
    return px;
}

float LutV(int row) { return ((float)row + 0.5f) / 256.0f; }

// ===========================================================================
// R8 atlas with labels rendered by GDI (stands in for the FreeType atlas of track A)
// ===========================================================================
class LabelAtlas {
public:
    static constexpr int kSize = 1024;

    // Renders every label at `scale` (DIP -> px) into an R8 buffer.
    void Build(float scale, const std::vector<std::pair<std::string, float>>& labels) {
        entries_.clear();
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = kSize;
        bi.bmiHeader.biHeight = -kSize;  // top-down
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        HGDIOBJ oldBmp = SelectObject(dc, bmp);
        std::memset(bits, 0, size_t(kSize) * kSize * 4);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        int x = 1, y = 1, rowH = 0;
        for (const auto& [text, sizeDip] : labels) {
            const int px = (int)std::lround(sizeDip * scale);
            HFONT font = CreateFontW(-px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                                     CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            HGDIOBJ oldFont = SelectObject(dc, font);
            std::wstring w = win32::Utf8ToWide(text);
            SIZE s{};
            GetTextExtentPoint32W(dc, w.c_str(), (int)w.size(), &s);
            if (x + s.cx + 2 > kSize) {
                x = 1;
                y += rowH + 2;
                rowH = 0;
            }
            TextOutW(dc, x, y, w.c_str(), (int)w.size());
            entries_[Key(text, sizeDip)] = Rect((float)x, (float)y, (float)s.cx, (float)s.cy);
            x += s.cx + 2;
            rowH = std::max(rowH, (int)s.cy);
            SelectObject(dc, oldFont);
            DeleteObject(font);
        }
        GdiFlush();
        pixels_.resize(size_t(kSize) * kSize);
        const u8* src = static_cast<const u8*>(bits);
        for (size_t i = 0; i < pixels_.size(); ++i) pixels_[i] = src[i * 4 + 1];  // gray AA: any channel
        SelectObject(dc, oldBmp);
        DeleteObject(bmp);
        DeleteDC(dc);
    }

    const std::vector<u8>& Pixels() const { return pixels_; }
    // Atlas pixel rect of a label (empty if unknown).
    Rect Find(const std::string& text, float sizeDip) const {
        auto it = entries_.find(Key(text, sizeDip));
        return it == entries_.end() ? Rect{} : it->second;
    }

private:
    static std::string Key(const std::string& t, float s) { return t + "@" + std::to_string((int)(s * 10)); }
    std::unordered_map<std::string, Rect> entries_;
    std::vector<u8> pixels_;
};

// ===========================================================================
// Scene builder: a tiny hand-written stand-in for DrawList
// ===========================================================================
class Scene {
public:
    std::vector<DrawVertex> vertices;
    std::vector<u32> indices;
    std::vector<GpuPrim> prims;
    std::vector<DrawCmd> cmds;
    float scale = 1.0f;  // DIP -> device px
    Transform2D xf;
    const LabelAtlas* atlas = nullptr;
    ITexture* imageTexture = nullptr;
    ITexture* iconTexture = nullptr;
    ITexture* dotTexture = nullptr;

    void Reset(float pixelScale) {
        vertices.clear();
        indices.clear();
        prims.clear();
        cmds.clear();
        scale = pixelScale;
        xf = {};
        ClearClip();
    }

    // --- state ---
    void SetClip(const Rect& dip, float radiusDip) {
        clip_ = {dip.x * scale, dip.y * scale, dip.Right() * scale, dip.Bottom() * scale};
        clipRadius_ = radiusDip * scale;
    }
    void ClearClip() {
        clip_ = {-1e7f, -1e7f, 1e7f, 1e7f};
        clipRadius_ = 0;
    }
    float Px() const { return 1.0f / scale; }  // one device pixel in DIPs

    // --- prim construction ---
    GpuPrim Prim(PrimType type, Vec2 center, Vec2 half, const Color& color, u32 flags = 0) const {
        GpuPrim p{};
        p.shape[0] = center.x;
        p.shape[1] = center.y;
        p.shape[2] = half.x;
        p.shape[3] = half.y;
        std::memcpy(p.clip, clip_.data(), sizeof(p.clip));
        p.clipParams[0] = clipRadius_;
        if (clipRadius_ > 0) flags |= kPrimFlagClipRounded;
        p.color[0] = color.r;
        p.color[1] = color.g;
        p.color[2] = color.b;
        p.color[3] = color.a;
        p.info[0] = (u32)type | (flags << 8);
        p.info[1] = (u32)PaintType::Solid;
        return p;
    }
    static void Radii(GpuPrim& p, const CornerRadii& r) {
        p.radii[0] = r.topLeft;
        p.radii[1] = r.topRight;
        p.radii[2] = r.bottomRight;
        p.radii[3] = r.bottomLeft;
    }
    static void PaintLinear(GpuPrim& p, Vec2 a, Vec2 b, int row) {
        Vec2 d = b - a;
        float l2 = d.LengthSq();
        Set(p.paintX, d.x / l2, d.y / l2, -(a.x * d.x + a.y * d.y) / l2, 1.0f);
        Set(p.paintY, 0, 0, 0, LutV(row));
        p.info[1] = (u32)PaintType::Linear;
    }
    static void PaintRadial(GpuPrim& p, Vec2 c, float r, int row) {
        Set(p.paintX, 1 / r, 0, -c.x / r, 1.0f);
        Set(p.paintY, 0, 1 / r, -c.y / r, LutV(row));
        p.info[1] = (u32)PaintType::Radial;
    }
    static void PaintAngular(GpuPrim& p, Vec2 c, float start, int row) {
        float cs = std::cos(start), sn = std::sin(start);
        Set(p.paintX, cs, sn, -(cs * c.x + sn * c.y), 1.0f);
        Set(p.paintY, -sn, cs, sn * c.x - cs * c.y, LutV(row));
        p.info[1] = (u32)PaintType::Angular;
    }
    static void PaintDiamond(GpuPrim& p, Vec2 c, Vec2 half, int row) {
        Set(p.paintX, 1 / half.x, 0, -c.x / half.x, 1.0f);
        Set(p.paintY, 0, 1 / half.y, -c.y / half.y, LutV(row));
        p.info[1] = (u32)PaintType::Diamond;
    }

    // Emits a quad covering the prim's shape + margin (local space), transformed by `xf`.
    void Quad(const GpuPrim& p, float margin, ITexture* texture = nullptr, Rect uv = {}) {
        const u32 primIndex = (u32)prims.size();
        prims.push_back(p);
        const Vec2 c{p.shape[0], p.shape[1]};
        const Vec2 h{p.shape[2] + margin, p.shape[3] + margin};
        const Vec2 corners[4] = {{-h.x, -h.y}, {h.x, -h.y}, {h.x, h.y}, {-h.x, h.y}};
        const u32 base = (u32)vertices.size();
        for (const Vec2& l : corners) {
            DrawVertex v{};
            v.pos = xf.Apply(c + l);
            v.local = l;
            // uv spans the shape itself (without the margin)
            Vec2 t = (l + Vec2(p.shape[2], p.shape[3])) / (Vec2(p.shape[2], p.shape[3]) * 2.0f);
            v.uv = Vec2(uv.x + t.x * uv.w, uv.y + t.y * uv.h);
            v.color = 0xFFFFFFFFu;
            v.prim = primIndex;
            vertices.push_back(v);
        }
        AddIndices(texture, {base, base + 1, base + 2, base, base + 2, base + 3});
    }

    // --- shapes ---
    void FillRect(const Rect& r, const Color& c, const CornerRadii& radii = {}) {
        GpuPrim p = Prim(PrimType::RoundRect, r.Center(), r.Size() * 0.5f, c);
        Radii(p, radii);
        Quad(p, 2 * Px());
    }
    GpuPrim& LastPrim() { return prims.back(); }
    void StrokeRect(const Rect& r, const Color& c, float width, StrokeAlign align, const CornerRadii& radii = {}) {
        GpuPrim p = Prim(PrimType::RoundRect, r.Center(), r.Size() * 0.5f, c);
        Radii(p, radii);
        p.params[0] = width;
        p.params[1] = align == StrokeAlign::Inside ? width * 0.5f : align == StrokeAlign::Outside ? -width * 0.5f : 0.0f;
        Quad(p, 2 * Px() + width);
    }
    void Ellipse(Vec2 c, Vec2 radii, const Color& col, float strokeWidth = 0) {
        GpuPrim p = Prim(PrimType::Ellipse, c, radii, col);
        p.params[0] = strokeWidth;
        Quad(p, 2 * Px() + strokeWidth);
    }
    void Arc(Vec2 c, float radius, float thickness, float start, float sweep, const Color& col, u32 capFlags) {
        GpuPrim p = Prim(PrimType::Arc, c, Vec2(radius + thickness * 0.5f), col, capFlags);
        Set(p.radii, radius, thickness, start, sweep);
        Quad(p, 2 * Px() + thickness * 0.5f);
    }
    void Line(Vec2 a, Vec2 b, float width, const Color& col, u32 capFlags) {
        Vec2 c = (a + b) * 0.5f;
        Vec2 half = (b - a).Abs() * 0.5f;
        GpuPrim p = Prim(PrimType::Line, c, half, col, capFlags);
        Set(p.radii, a.x - c.x, a.y - c.y, b.x - c.x, b.y - c.y);
        p.params[0] = width;
        Quad(p, 2 * Px() + width);
    }
    void DropShadow(const Rect& r, float radius, Vec2 offset, float sigma, float spread, const Color& col, bool knockout) {
        GpuPrim p = Prim(PrimType::Shadow, r.Center() + offset, r.Size() * 0.5f, col, knockout ? kPrimFlagKnockout : 0);
        Radii(p, radius);
        p.params[2] = sigma;
        p.clipParams[1] = spread;
        Set(p.extra, r.Center().x, r.Center().y, r.w * 0.5f, r.h * 0.5f);
        Set(p.extraRadii, radius, radius, radius, radius);
        Quad(p, 3 * sigma + std::max(spread, 0.0f) + 2 * Px());
    }
    void InnerShadow(const Rect& r, float radius, Vec2 offset, float sigma, float spread, const Color& col) {
        GpuPrim p = Prim(PrimType::Shadow, r.Center(), r.Size() * 0.5f, col, kPrimFlagInset);
        Radii(p, radius);
        p.params[2] = sigma;
        p.clipParams[1] = spread;
        Set(p.extra, r.Center().x + offset.x, r.Center().y + offset.y, r.w * 0.5f, r.h * 0.5f);
        Set(p.extraRadii, radius, radius, radius, radius);
        Quad(p, 2 * Px());
    }
    void Noise(const Rect& r, float radius, float amount, float grain, bool colored, float seed) {
        GpuPrim p = Prim(PrimType::Noise, r.Center(), r.Size() * 0.5f, Colors::White, colored ? kPrimFlagColorNoise : 0);
        Radii(p, radius);
        p.params[3] = amount;
        p.clipParams[2] = grain;
        p.clipParams[3] = seed;
        Quad(p, 2 * Px());
    }
    void Image(const Rect& r, float radius, ITexture* tex, const Color& tint = Colors::White) {
        GpuPrim p = Prim(PrimType::Image, r.Center(), r.Size() * 0.5f, tint);
        Radii(p, radius);
        Quad(p, 2 * Px(), tex, Rect(0, 0, 1, 1));
    }
    void BackdropPanel(const Rect& r, float radius) {
        GpuPrim p = Prim(PrimType::Backdrop, r.Center(), r.Size() * 0.5f, Colors::White);
        Radii(p, radius);
        Quad(p, 2 * Px());
    }
    // Per-vertex colored quad (Mesh prim): FillRect4-like.
    void MeshQuad(const Rect& r, Color tl, Color tr, Color br, Color bl) {
        const u32 primIndex = (u32)prims.size();
        prims.push_back(Prim(PrimType::Mesh, {}, {}, Colors::White));
        const Vec2 pts[4] = {r.TopLeft(), r.TopRight(), r.BottomRight(), r.BottomLeft()};
        const Color cols[4] = {tl, tr, br, bl};
        const u32 base = (u32)vertices.size();
        for (int i = 0; i < 4; ++i) {
            DrawVertex v{};
            v.pos = xf.Apply(pts[i]);
            v.local = pts[i];
            v.color = Pack(cols[i]);
            v.prim = primIndex;
            vertices.push_back(v);
        }
        AddIndices(nullptr, {base, base + 1, base + 2, base, base + 2, base + 3});
    }
    // Text from the label atlas: a Glyph prim (shape.xy = 0, local = user coordinate).
    void Text(const std::string& s, float sizeDip, Vec2 topLeft, const Color& col, int gradientRow = -1) {
        Rect a = atlas ? atlas->Find(s, sizeDip) : Rect{};
        if (a.IsEmpty()) return;
        // Snap to device pixels so the atlas maps 1:1.
        Vec2 tl((std::round(topLeft.x * scale)) / scale, (std::round(topLeft.y * scale)) / scale);
        Vec2 size = a.Size() / scale;
        GpuPrim p = Prim(PrimType::Glyph, {}, {}, col);
        if (gradientRow >= 0) PaintLinear(p, tl, tl + Vec2(size.x, 0), gradientRow);
        const u32 primIndex = (u32)prims.size();
        prims.push_back(p);
        const float inv = 1.0f / (float)LabelAtlas::kSize;
        const Vec2 pts[4] = {tl, tl + Vec2(size.x, 0), tl + size, tl + Vec2(0, size.y)};
        const Vec2 uvs[4] = {a.TopLeft() * inv, a.TopRight() * inv, a.BottomRight() * inv, a.BottomLeft() * inv};
        const u32 base = (u32)vertices.size();
        for (int i = 0; i < 4; ++i) {
            DrawVertex v{};
            v.pos = xf.Apply(pts[i]);
            v.local = pts[i];
            v.uv = uvs[i];
            v.color = 0xFFFFFFFFu;
            v.prim = primIndex;
            vertices.push_back(v);
        }
        AddIndices(nullptr, {base, base + 1, base + 2, base, base + 2, base + 3});
    }

    // --- commands ---
    void Backdrop(const Rect& dip, float radiusDip) {
        DrawCmd c;
        c.type = DrawCmdType::Backdrop;
        c.rect = dip * scale;
        c.blurRadius = radiusDip * scale;
        cmds.push_back(c);
    }
    void PushLayer(const LayerDesc& d, const Rect& dip) {
        DrawCmd c;
        c.type = DrawCmdType::PushLayer;
        c.layer = d;
        c.rect = dip * scale;
        c.blurRadius = d.blur * scale;
        cmds.push_back(c);
        layerCmds_.push_back(c);
    }
    void PopLayer() {
        DrawCmd c = layerCmds_.back();
        layerCmds_.pop_back();
        c.type = DrawCmdType::PopLayer;
        cmds.push_back(c);
    }

    RenderFrame Frame(int w, int h, ITexture* atlasTex, ITexture* lut, Color clear) const {
        RenderFrame f;
        f.vertices = vertices.data();
        f.vertexCount = (u32)vertices.size();
        f.indices = indices.data();
        f.indexCount = (u32)indices.size();
        f.prims = prims.data();
        f.primCount = (u32)prims.size();
        f.cmds = cmds.data();
        f.cmdCount = (u32)cmds.size();
        f.fontAtlas = atlasTex;
        f.gradientLut = lut;
        f.targetWidth = w;
        f.targetHeight = h;
        f.pixelScale = scale;
        f.clear = true;
        f.clearColor = clear;
        return f;
    }

private:
    static void Set(float* d, float a, float b, float c, float e) {
        d[0] = a;
        d[1] = b;
        d[2] = c;
        d[3] = e;
    }
    void AddIndices(ITexture* tex, std::initializer_list<u32> idx) {
        const u32 first = (u32)indices.size();
        indices.insert(indices.end(), idx);
        if (!cmds.empty() && cmds.back().type == DrawCmdType::Draw && cmds.back().texture == tex) {
            cmds.back().indexCount += (u32)idx.size();
            return;
        }
        DrawCmd c;
        c.type = DrawCmdType::Draw;
        c.texture = tex;
        c.indexOffset = first;
        c.indexCount = (u32)idx.size();
        cmds.push_back(c);
    }

    std::array<float, 4> clip_{};
    float clipRadius_ = 0;
    std::vector<DrawCmd> layerCmds_;
};

// ===========================================================================
// Test content
// ===========================================================================
const char* kBlendNames[] = {"Normal", "Multiply", "Screen", "Overlay", "Darken", "Lighten", "ColorDodge", "ColorBurn",
                             "HardLight", "SoftLight", "Difference", "Exclusion", "Hue", "Saturation", "Color",
                             "Luminosity", "Add"};

std::vector<std::pair<std::string, float>> AllLabels() {
    std::vector<std::pair<std::string, float>> l = {
        {"RoundRect: fill, per-corner radii, stroke inside / center / outside, hairlines, rotated, rounded clip", 13.0f},
        {"Ellipse, Arc (round / butt / square caps, negative sweep, ring, hairline), Line caps", 13.0f},
        {"Gradients: linear, radial, angular, diamond, mesh (vertex colors), gradient stroke", 13.0f},
        {"Shadows: drop, knockout on / off, inner, spread  |  calibration: shadow s=10 vs layer blur r=20", 13.0f},
        {"Glyph (R8 atlas), Image (premultiplied, mipmapped), Noise mono / color", 13.0f},
        {"Backdrop blur (animated radius) + layers: blend modes, opacity, layer blur", 13.0f},
        {"ideX: Привет, мир! 0123", 28.0f},
        {"Gradient text from the LUT", 22.0f},
        {"Small text 11px: The quick brown fox jumps over the lazy dog.", 11.0f},
        {"Glass panel", 16.0f},
        {"layer blur 6", 12.0f},
        {"opacity 0.5", 12.0f},
    };
    for (const char* n : kBlendNames) l.push_back({n, 11.0f});
    return l;
}

float fi_mod(float v) { return std::fmod(v, 360.0f); }

void BuildScene(Scene& s, float time, Vec2 mouse, Vec2 viewDip) {
    const float px = s.Px();
    // Background: vertical mesh gradient.
    s.MeshQuad(Rect(0, 0, viewDip.x, viewDip.y), Color::Hex(0x0F172A), Color::Hex(0x0F172A), Color::Hex(0x1E1B4B),
               Color::Hex(0x1E1B4B));
    const Color label = Color::Hex(0x94A3B8);

    // --- Row 1: round rects -----------------------------------------------------
    float y = 16;
    s.Text("RoundRect: fill, per-corner radii, stroke inside / center / outside, hairlines, rotated, rounded clip", 13,
           {20, y}, label);
    y += 26;
    s.FillRect(Rect(20, y, 120, 80), Colors::Sky, 16);
    s.FillRect(Rect(160, y, 120, 80), Colors::Violet, CornerRadii(0, 30, 8, 40));
    const StrokeAlign aligns[3] = {StrokeAlign::Inside, StrokeAlign::Center, StrokeAlign::Outside};
    const Color strokeCols[3] = {Colors::Amber, Colors::Emerald, Colors::Red};
    for (int i = 0; i < 3; ++i) {
        Rect r(300 + i * 140.0f, y, 120, 80);
        float rad = i == 2 ? 0.0f : 16.0f;  // outside stroke on sharp corners must stay sharp
        s.StrokeRect(r, strokeCols[i], 8, aligns[i], rad);
        s.StrokeRect(r, Colors::White, px, StrokeAlign::Center, rad);  // hairline: the geometric edge
    }
    // Hairlines: 0.5px, 1px, 2px (device px).
    s.StrokeRect(Rect(720, y, 120, 80), Colors::White, 0.5f * px, StrokeAlign::Inside, 8);
    s.StrokeRect(Rect(730, y + 10, 100, 60), Colors::White, 1.0f * px, StrokeAlign::Inside, 6);
    s.StrokeRect(Rect(740, y + 20, 80, 40), Colors::White, 2.0f * px, StrokeAlign::Inside, 4);
    // Rotated (transform applies to positions, SDF stays in local space).
    {
        Rect r(870, y + 5, 100, 70);
        s.xf = Transform2D::Around(r.Center(), Transform2D::Rotation(Radians(20) + time * 0.5f));
        s.FillRect(r, Colors::Teal, 14);
        s.StrokeRect(r, Colors::White, 3, StrokeAlign::Inside, 14);
        s.xf = {};
    }
    // Rounded clip (device px) cutting a gradient circle.
    {
        Rect clip(1000, y, 120, 80);
        s.SetClip(clip, 24);
        GpuPrim p = s.Prim(PrimType::Ellipse, clip.Center() + Vec2(30, 20), Vec2(70, 70), Colors::White);
        Scene::PaintRadial(p, clip.Center() + Vec2(30, 20), 70, kRowSunset);
        s.Quad(p, 2 * px);
        s.ClearClip();
        s.StrokeRect(clip, Colors::White.WithAlpha(0.35f), px, StrokeAlign::Outside, 24);
    }
    // Subpixel positions: 1-px squares stepping by 0.25 px.
    for (int i = 0; i < 8; ++i) s.FillRect(Rect(1150 + i * 12 + i * 0.25f * px, y + 30, 6, 6), Colors::White);

    // --- Row 2: ellipse, arc, line ---------------------------------------------------------
    y += 104;
    s.Text("Ellipse, Arc (round / butt / square caps, negative sweep, ring, hairline), Line caps", 13, {20, y}, label);
    y += 26;
    const float cy = y + 45;
    s.Ellipse({70, cy}, {50, 32}, Color::Hex(0xEC4899));
    s.Ellipse({175, cy}, {40, 40}, Colors::Sky, 4);
    s.Ellipse({280, cy}, {50, 28}, Colors::Lime, 2.5f);
    s.Arc({390, cy}, 34, 8, Radians(-90), Radians(270) * (0.6f + 0.4f * std::sin(time)), Colors::Sky, kPrimFlagCapRound);
    s.Arc({480, cy}, 34, 10, Radians(-150), Radians(120), Colors::Amber, 0);
    s.Arc({570, cy}, 34, 10, Radians(-30), Radians(-200), Colors::Lime, kPrimFlagCapSquare);
    s.Arc({660, cy}, 34, 1, 0, kTau, Colors::White, 0);
    s.Arc({660, cy}, 26, 0.5f * px, Radians(200), Radians(300), Colors::White, kPrimFlagCapRound);
    s.Arc({750, cy}, 30, 14, Radians(-90), Radians(330), Colors::Violet, kPrimFlagCapRound);
    s.Line({820, cy - 30}, {900, cy + 30}, 10, Colors::Sky, kPrimFlagCapRound);
    s.Line({930, cy - 30}, {930, cy + 30}, 10, Colors::Amber, 0);
    s.Line({960, cy - 30}, {960, cy + 30}, 10, Colors::Lime, kPrimFlagCapSquare);
    s.Line({990, cy + 30}, {1060, cy - 30}, px, Colors::White, 0);
    s.Line({1000, cy + 30}, {1070, cy - 30}, 0.5f * px, Colors::White, 0);
    s.Line({1090.5f, cy - 30}, {1090.5f, cy + 30}, px, Colors::White, 0);
    s.Line({1110, cy}, {1250, cy - 20}, 3, Colors::Red, kPrimFlagCapRound);
    {
        GpuPrim p = s.Prim(PrimType::Line, {1180, cy + 25}, {70, 0}, Colors::White, kPrimFlagCapRound);
        p.radii[0] = -70; p.radii[1] = 0; p.radii[2] = 70; p.radii[3] = 0;
        p.params[0] = 8;
        Scene::PaintLinear(p, {1110, 0}, {1250, 0}, kRowRainbow);
        s.Quad(p, 2 * px + 8);
    }

    // --- Row 3: gradients -------------------------------------------------------------------
    y += 110;
    s.Text("Gradients: linear, radial, angular, diamond, mesh (vertex colors), gradient stroke", 13, {20, y}, label);
    y += 26;
    {
        Rect r(20, y, 160, 100);
        GpuPrim p = s.Prim(PrimType::RoundRect, r.Center(), r.Size() * 0.5f, Colors::White);
        Scene::Radii(p, 12);
        Scene::PaintLinear(p, r.TopLeft(), r.BottomRight(), kRowVioletSkyEmerald);
        s.Quad(p, 2 * px);

        r = Rect(200, y, 160, 100);
        p = s.Prim(PrimType::RoundRect, r.Center(), r.Size() * 0.5f, Colors::White);
        Scene::Radii(p, 12);
        Scene::PaintRadial(p, r.Center(), 80, kRowSunset);
        s.Quad(p, 2 * px);

        r = Rect(380, y, 100, 100);
        p = s.Prim(PrimType::Ellipse, r.Center(), r.Size() * 0.5f, Colors::White);
        Scene::PaintAngular(p, r.Center(), time * 0.7f, kRowRainbow);
        s.Quad(p, 2 * px);

        r = Rect(500, y, 160, 100);
        p = s.Prim(PrimType::RoundRect, r.Center(), r.Size() * 0.5f, Colors::White);
        Scene::Radii(p, 12);
        Scene::PaintDiamond(p, r.Center(), r.Size() * 0.5f, kRowAmberRedIndigo);
        s.Quad(p, 2 * px);

        s.MeshQuad(Rect(680, y, 160, 100), Colors::Red, Colors::Amber, Colors::Blue, Colors::Emerald);

        r = Rect(860, y, 160, 100);
        p = s.Prim(PrimType::RoundRect, r.Center(), r.Size() * 0.5f, Colors::White);
        Scene::Radii(p, 20);
        p.params[0] = 10;
        p.params[1] = 5;  // inside
        Scene::PaintAngular(p, r.Center(), 0, kRowRainbow);
        s.Quad(p, 2 * px + 10);

        // Gradient alpha fade (straight alpha LUT row, white -> transparent) over a checker.
        for (int i = 0; i < 8; ++i)
            for (int j = 0; j < 5; ++j)
                if ((i + j) % 2 == 0) s.FillRect(Rect(1040 + i * 20.0f, y + j * 20.0f, 20, 20), Color::Gray(0.35f));
        r = Rect(1040, y, 160, 100);
        p = s.Prim(PrimType::RoundRect, r.Center(), r.Size() * 0.5f, Colors::White);
        Scene::PaintLinear(p, r.TopLeft(), r.TopRight(), kRowFade);
        s.Quad(p, 2 * px);
    }

    // --- Row 4: shadows ---------------------------------------------------------------------
    y += 126;
    s.Text("Shadows: drop, knockout on / off, inner, spread  |  calibration: shadow s=10 vs layer blur r=20", 13, {20, y},
           label);
    y += 34;
    {
        Rect a(30, y, 120, 80);
        s.DropShadow(a, 16, {0, 8}, 10, 0, Color::Black(0.6f), false);
        s.FillRect(a, Color::Hex(0xE2E8F0), 16);

        Rect b(180, y, 120, 80);  // translucent card, knockout: no shadow under it
        s.DropShadow(b, 16, {0, 10}, 8, 0, Color::Black(0.9f), true);
        s.FillRect(b, Colors::White.WithAlpha(0.25f), 16);

        Rect c(330, y, 120, 80);  // translucent card, no knockout: shadow shows through
        s.DropShadow(c, 16, {0, 10}, 8, 0, Color::Black(0.9f), false);
        s.FillRect(c, Colors::White.WithAlpha(0.25f), 16);

        Rect d(480, y, 120, 80);
        s.FillRect(d, Color::Hex(0x64748B), 16);
        s.InnerShadow(d, 16, {6, 6}, 6, 0, Color::Black(0.8f));

        Rect e(630, y, 120, 80);
        s.DropShadow(e, 4, {0, 0}, 2, 10, Colors::Sky.WithAlpha(0.8f), false);  // spread
        s.FillRect(e, Color::Hex(0x0F172A), 4);

        Rect f(780, y, 120, 80);
        s.InnerShadow(f, 0, {0, 0}, 10, 6, Colors::Amber);  // inner glow with spread
        s.StrokeRect(f, Colors::Amber, px, StrokeAlign::Inside);

        // Calibration: gaussian shadow sigma 10 vs. layer blur radius 20 (sigma 10) of the same square.
        Rect g(950, y + 10, 60, 60);
        s.DropShadow(g, 0, {0, 0}, 10, 0, Colors::White, false);
        Rect h(1110, y + 10, 60, 60);
        LayerDesc blur;
        blur.blur = 20;
        s.PushLayer(blur, h.Expanded(40));
        s.FillRect(h, Colors::White);
        s.PopLayer();

        // Scaled-down icon with transparent (black) texels around it on a light panel: no dark fringe
        // (premultiplied filtering) and no moire in the fine rings (mipmaps).
        s.FillRect(Rect(1195, y, 80, 80), Color::Hex(0xF8FAFC), 8);
        s.Image(Rect(1199, y + 4, 48, 48), 0, s.iconTexture);
        s.Image(Rect(1251, y + 4, 20, 20), 0, s.iconTexture);
        s.Image(Rect(1251, y + 30, 12, 12), 0, s.iconTexture);
        s.Image(Rect(1199, y + 56, 20, 20), 0, s.iconTexture);
        s.Image(Rect(1227, y + 52, 24, 24), 0, s.dotTexture);  // 8 px texture magnified 3x
    }

    // --- Row 5 left: glyphs, image, noise ---------------------------------------------------------
    y += 118;
    s.Text("Glyph (R8 atlas), Image (premultiplied, mipmapped), Noise mono / color", 13, {20, y}, label);
    s.Text("Backdrop blur (animated radius) + layers: blend modes, opacity, layer blur", 13, {640, y}, label);
    y += 26;
    const float rowTop = y;
    s.Text("ideX: Привет, мир! 0123", 28, {20, y}, Colors::White);
    s.Text("Gradient text from the LUT", 22, {20, y + 44}, Colors::White, kRowText);
    s.Text("Small text 11px: The quick brown fox jumps over the lazy dog.", 11, {20, y + 80}, Color::Hex(0xCBD5E1));
    {
        // Light background for dark text check.
        s.FillRect(Rect(20, y + 102, 322, 30), Color::Hex(0xF8FAFC), 6);
        s.Text("Small text 11px: The quick brown fox jumps over the lazy dog.", 11, {28, y + 109}, Color::Hex(0x0F172A));
    }
    s.Image(Rect(350, y, 128, 128), 24, s.imageTexture);
    {
        Rect n(500, y, 120, 60);
        s.FillRect(n, Color::Hex(0x334155), 10);
        s.Noise(n, 10, 0.25f, 1.0f, false, 1);
        Rect n2(500, y + 68, 120, 60);
        s.FillRect(n2, Color::Hex(0x334155), 10);
        s.Noise(n2, 10, 0.35f, 2.0f, true, 7);
    }

    // --- Row 5 right: colorful content, backdrop blur, layers ------------------------------------------
    {
        Rect area(640, rowTop, 620, viewDip.y - rowTop - 16);
        s.SetClip(area, 18);
        s.FillRect(area, Color::Hex(0x111827));
        for (int i = 0; i < 9; ++i) {
            float fi = (float)i;
            Vec2 c(area.x + 40 + fi * 70, area.y + 60 + 40 * std::sin(fi * 1.7f + time * 0.6f));
            GpuPrim p = s.Prim(PrimType::Ellipse, c, Vec2(46), Colors::White);
            Scene::PaintRadial(p, c, 46, i % 2 ? kRowSunset : kRowVioletSkyEmerald);
            s.Quad(p, 2 * px);
        }
        for (int i = 0; i < 12; ++i) {  // stripes
            Color col = Color::FromHSV(fi_mod(i * 30.0f), 0.7f, 0.95f);
            s.FillRect(Rect(area.x + i * 52.0f, area.y + 120, 26, area.h - 120), col);
        }
        // Glass panel: backdrop copy + blur, then the blurred copy, a tint, a border and grain.
        const float radius = 12 + 12 * (0.5f + 0.5f * std::sin(time * 0.8f));
        Rect glass(area.x + 30, area.y + 14, 260, 94);
        s.Backdrop(glass, radius);
        s.BackdropPanel(glass, 20);
        s.FillRect(glass, Colors::White.WithAlpha(0.12f), 20);
        s.StrokeRect(glass, Colors::White.WithAlpha(0.35f), px, StrokeAlign::Inside, 20);
        s.Noise(glass, 20, 0.05f, 1.0f, false, 3);
        s.Text("Glass panel", 16, {glass.x + 16, glass.y + 12}, Colors::White);

        // Layer with blur + layer with opacity.
        LayerDesc lb;
        lb.blur = 6;
        Rect lr(area.x + 320, area.y + 14, 130, 94);
        s.PushLayer(lb, lr);
        s.FillRect(Rect(lr.x + 10, lr.y + 8, 60, 60), Colors::Amber, 12);
        LayerDesc nested;  // nested layer inside the blurred one
        nested.opacity = 0.8f;
        s.PushLayer(nested, Rect(lr.x + 50, lr.y + 18, 70, 68));
        s.Ellipse({lr.x + 85, lr.y + 52}, {30, 30}, Colors::Sky);
        s.PopLayer();
        s.PopLayer();
        s.Text("layer blur 6", 12, {lr.x + 10, lr.Bottom() - 18}, Colors::White);

        LayerDesc lo;
        lo.opacity = 0.5f;
        Rect lo_r(area.x + 465, area.y + 14, 130, 94);
        s.PushLayer(lo, lo_r);
        s.FillRect(Rect(lo_r.x + 10, lo_r.y + 8, 60, 60), Colors::Amber, 12);
        s.Ellipse({lo_r.x + 75, lo_r.y + 50}, {32, 32}, Colors::Sky);  // overlap must not double-blend
        s.PopLayer();
        s.Text("opacity 0.5", 12, {lo_r.x + 10, lo_r.Bottom() - 18}, Colors::White);

        // Blend modes: each cell is a layer with a gradient circle over the stripes.
        for (int m = 0; m < 17; ++m) {
            int col = m % 9, row = m / 9;
            Rect cell(area.x + 20 + col * 67.0f, area.y + 122 + row * 74.0f, 46, 46);
            LayerDesc d;
            d.blend = (BlendMode)m;
            s.PushLayer(d, cell.Expanded(2));
            GpuPrim p = s.Prim(PrimType::Ellipse, cell.Center(), cell.Size() * 0.5f, Colors::White);
            Scene::PaintLinear(p, cell.TopLeft(), cell.BottomLeft(), kRowAmberRedIndigo);
            s.Quad(p, 2 * px);
            s.PopLayer();
            s.FillRect(Rect(cell.x - 8, cell.Bottom() + 3, 62, 16), Color::Black(0.55f), 4);
            s.Text(kBlendNames[m], 11, {cell.x - 6, cell.Bottom() + 4}, Colors::White);
        }
        // Backdrops inside a layer capture the layer (its texture starts at the layer's region): over the
        // bars the left one is not blurred and must be invisible, the right one blurs what is behind it.
        {
            Rect cell(area.x + 20 + 8 * 67.0f, area.y + 196, 46, 46);
            s.PushLayer(LayerDesc{}, cell.Expanded(4));
            for (int i = 0; i < 8; ++i)
                s.FillRect(Rect(cell.x + i * 6.0f, cell.y, 3, 46), i % 2 ? Colors::White : Colors::Amber);
            Rect l(cell.x, cell.y + 4, 22, 38), r(cell.x + 24, cell.y + 4, 22, 38);
            s.Backdrop(l, 0);
            s.BackdropPanel(l, 6);
            s.Backdrop(r, 8);
            s.BackdropPanel(r, 6);
            s.PopLayer();
        }
        s.ClearClip();
    }

    // Mouse-follow ring (input check).
    if (mouse.x >= 0) {
        s.Ellipse(mouse, {14, 14}, Colors::White.WithAlpha(0.9f), 2);
        s.Ellipse(mouse, {3, 3}, Colors::White);
    }
}

// ===========================================================================
// Input logging through the template HandleMessage path (any Context-like type works)
// ===========================================================================
struct InputLogger {
    bool verbose = false;
    Vec2 mouse{-1, -1};
    bool dirty = true;
    void SetViewport(Vec2 size, float scale) {
        if (verbose) std::printf("viewport %.1f x %.1f DIP @ %.2f\n", size.x, size.y, scale);
        dirty = true;
    }
    void OnMouseMove(Vec2 p) {
        mouse = p;
        dirty = true;
    }
    void OnMouseLeave() {
        if (verbose) std::printf("mouse leave\n");
        mouse = {-1, -1};
        dirty = true;
    }
    void OnMouseButton(MouseButton b, bool down, Vec2 p, KeyMods m, int clicks) {
        if (verbose)
            std::printf("button %d %s at %.1f,%.1f clicks=%d ctrl=%d shift=%d\n", (int)b, down ? "down" : "up", p.x, p.y,
                        clicks, m.ctrl, m.shift);
    }
    void OnMouseWheel(Vec2 d, Vec2 p) {
        if (verbose) std::printf("wheel %.2f,%.2f at %.1f,%.1f\n", d.x, d.y, p.x, p.y);
    }
    void OnKey(Key k, bool down, bool repeat, KeyMods) {
        if (verbose) std::printf("key %d %s%s\n", (int)k, down ? "down" : "up", repeat ? " (repeat)" : "");
    }
    void OnTextInput(u32 cp) {
        if (verbose) std::printf("text U+%04X\n", cp);
    }
    void OnFocusLost() {
        if (verbose) std::printf("focus lost\n");
    }
};

// ===========================================================================
// Helpers: image texture, PNG writer, debug messages, state-preservation check
// ===========================================================================
std::vector<u8> BuildImage(int n) {
    std::vector<u8> px(size_t(n) * n * 4);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            float u = (x + 0.5f) / n, v = (y + 0.5f) / n;
            bool checker = ((x / 16) + (y / 16)) % 2 == 0;
            Color c(u, v, 1.0f - u, 1.0f);
            if (checker) c = c * Color(0.75f, 0.75f, 0.75f, 1.0f);
            float d = Vec2(u - 0.5f, v - 0.5f).Length();
            c.a = Saturate(1.6f - d * 2.6f);  // straight alpha falloff
            u32 p = Pack(c);
            std::memcpy(&px[(size_t(y) * n + x) * 4], &p, 4);
        }
    return px;
}

// Icon as a PNG decoder delivers it: straight alpha, fully transparent texels are black. An amber disc
// with fine white rings (2 px every 8 px) that alias without mipmaps when drawn small.
std::vector<u8> BuildIcon(int n) {
    std::vector<u8> px(size_t(n) * n * 4, 0);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const float d = Vec2(x + 0.5f - n * 0.5f, y + 0.5f - n * 0.5f).Length();
            const float a = Saturate(n * 0.45f - d + 0.5f);  // 1 px anti-aliased edge
            if (a <= 0) continue;
            const bool ring = std::fmod(d, 8.0f) < 2.0f;
            Color c = ring ? Colors::White : Colors::Amber;
            c.a = a;
            u32 p = Pack(c);
            std::memcpy(&px[(size_t(y) * n + x) * 4], &p, 4);
        }
    return px;
}

struct Crop {
    int x = 0, y = 0, w = 0, h = 0, zoom = 1;  // w == 0: whole image
};

// Saves `crop` of a BGRA image, magnified `crop.zoom` times with nearest-neighbour sampling.
bool SavePng(const wchar_t* path, int imgW, int imgH, const u8* bgra, UINT pitch, Crop crop, bool rgba = false) {
    if (crop.w <= 0) crop = Crop{0, 0, imgW, imgH, 1};
    crop.x = std::clamp(crop.x, 0, imgW - 1);
    crop.y = std::clamp(crop.y, 0, imgH - 1);
    crop.w = std::min(crop.w, imgW - crop.x);
    crop.h = std::min(crop.h, imgH - crop.y);
    const int w = crop.w * crop.zoom, h = crop.h * crop.zoom;
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))))
        return false;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(path, GENERIC_WRITE)) ||
        FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)))
        return false;
    // Opaque BGRA (the encoder may pick another format if asked for 32bpp BGR).
    std::vector<u8> pixels(size_t(w) * h * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const u8* s = bgra + size_t(crop.y + y / crop.zoom) * pitch + size_t(crop.x + x / crop.zoom) * 4;
            u8* d = &pixels[(size_t(y) * w + x) * 4];
            d[0] = s[rgba ? 2 : 0];
            d[1] = s[1];
            d[2] = s[rgba ? 0 : 2];
            d[3] = 255;
        }
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    frame->SetSize((UINT)w, (UINT)h);
    if (FAILED(frame->SetPixelFormat(&fmt)) || fmt != GUID_WICPixelFormat32bppBGRA) return false;
    if (FAILED(frame->WritePixels((UINT)h, (UINT)w * 4, (UINT)pixels.size(), pixels.data()))) return false;
    return SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

// Tightly packed copy of a (single-sampled) render target's texels.
struct Pixels {
    int w = 0, h = 0;
    std::vector<u8> data;  // 4 bytes per texel, in the target's channel order
};

bool ReadTarget(ID3D11Device* dev, ID3D11DeviceContext* ctx, ID3D11RenderTargetView* rtv, Pixels& out) {
    ComPtr<ID3D11Resource> res;
    rtv->GetResource(&res);
    ComPtr<ID3D11Texture2D> tex;
    if (FAILED(res.As(&tex))) return false;
    D3D11_TEXTURE2D_DESC td;
    tex->GetDesc(&td);
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    td.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(dev->CreateTexture2D(&td, nullptr, &staging))) return false;
    ctx->CopyResource(staging.Get(), tex.Get());
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m))) return false;
    out.w = (int)td.Width;
    out.h = (int)td.Height;
    out.data.resize(size_t(out.w) * out.h * 4);
    for (int y = 0; y < out.h; ++y)
        std::memcpy(&out.data[size_t(y) * out.w * 4], (const u8*)m.pData + size_t(y) * m.RowPitch, size_t(out.w) * 4);
    ctx->Unmap(staging.Get(), 0);
    return true;
}

bool CaptureBackBuffer(ID3D11Device* dev, ID3D11DeviceContext* ctx, ID3D11RenderTargetView* rtv, const wchar_t* path,
                       Crop crop = {}) {
    Pixels p;
    return ReadTarget(dev, ctx, rtv, p) && SavePng(path, p.w, p.h, p.data.data(), UINT(p.w * 4), crop);
}

// Largest per-channel difference and the number of texels differing by more than `threshold`.
struct ImageDiff {
    int maxDiff = 0;
    size_t differing = 0;
};
ImageDiff Compare(const Pixels& a, const Pixels& b, int threshold) {
    ImageDiff d;
    if (a.w != b.w || a.h != b.h) return {255, size_t(std::max(a.w * a.h, b.w * b.h))};
    for (size_t i = 0; i < a.data.size(); i += 4) {
        int m = 0;
        for (int c = 0; c < 3; ++c) m = std::max(m, std::abs((int)a.data[i + c] - (int)b.data[i + c]));
        d.maxDiff = std::max(d.maxDiff, m);
        if (m > threshold) ++d.differing;
    }
    return d;
}

// Loads a PNG (any WIC format) as BGRA texels.
bool LoadPng(const wchar_t* path, Pixels& out) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter;
    UINT w = 0, h = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateDecoderFromFilename(path, nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                     WICBitmapPaletteTypeCustom)) ||
        FAILED(converter->GetSize(&w, &h)))
        return false;
    out.w = (int)w;
    out.h = (int)h;
    out.data.resize(size_t(w) * h * 4);
    return SUCCEEDED(converter->CopyPixels(nullptr, w * 4, (UINT)out.data.size(), out.data.data()));
}

// |a - b| per texel, amplified 8x (white = large difference), for looking at a failed comparison.
Pixels DiffImage(const Pixels& a, const Pixels& b) {
    Pixels d{a.w, a.h, std::vector<u8>(a.data.size(), 255)};
    if (a.w != b.w || a.h != b.h) return d;
    for (size_t i = 0; i < a.data.size(); i += 4) {
        int m = 0;
        for (int c = 0; c < 3; ++c) m = std::max(m, std::abs((int)a.data[i + c] - (int)b.data[i + c]));
        d.data[i] = d.data[i + 1] = d.data[i + 2] = (u8)std::min(255, m * 8);
    }
    return d;
}

int DumpDebugMessages(ID3D11Device* dev) {
    ComPtr<ID3D11InfoQueue> q;
    if (FAILED(dev->QueryInterface(IID_PPV_ARGS(&q)))) return -1;
    UINT64 n = q->GetNumStoredMessages();
    int shown = 0;
    for (UINT64 i = 0; i < n; ++i) {
        SIZE_T len = 0;
        q->GetMessage(i, nullptr, &len);
        std::vector<char> buf(len);
        auto* msg = reinterpret_cast<D3D11_MESSAGE*>(buf.data());
        if (SUCCEEDED(q->GetMessage(i, msg, &len)) && msg->Severity <= D3D11_MESSAGE_SEVERITY_WARNING) {
            std::printf("D3D11: %.*s\n", (int)msg->DescriptionByteLength, msg->pDescription);
            ++shown;
        }
    }
    q->ClearStoredMessages();
    return shown;
}

// A host render target for the embedded-mode checks.
struct HostTarget {
    const char* name;
    DXGI_FORMAT resourceFormat;
    DXGI_FORMAT viewFormat;
    UINT samples;  // > 1: the backdrop / blend copies must resolve first
    const wchar_t* file;
};

// Binds sentinel host state, runs Execute into an offscreen host target (cleared to a color first, so the
// UI is composited over existing contents) and checks the state came back. `out` receives the target's
// bytes (resolved when multisampled); they are also saved as PNG into `outDir` when it is not empty.
bool CheckStatePreserved(ID3D11Device* dev, ID3D11DeviceContext* ctx, dx11::Backend& backend, const RenderFrame& frame,
                         int w, int h, const HostTarget& host, Pixels& out, const std::wstring& outDir) {
    D3D11_TEXTURE2D_DESC td{};
    td.Width = (UINT)w;
    td.Height = (UINT)h;
    td.MipLevels = td.ArraySize = 1;
    td.Format = host.resourceFormat;
    td.SampleDesc.Count = host.samples;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> tex;
    ComPtr<ID3D11RenderTargetView> rtv, hostRtv;
    D3D11_RENDER_TARGET_VIEW_DESC rd{};
    rd.Format = host.viewFormat;
    rd.ViewDimension = host.samples > 1 ? D3D11_RTV_DIMENSION_TEXTURE2DMS : D3D11_RTV_DIMENSION_TEXTURE2D;
    if (FAILED(dev->CreateTexture2D(&td, nullptr, &tex)) || FAILED(dev->CreateRenderTargetView(tex.Get(), &rd, &rtv)) ||
        FAILED(dev->CreateRenderTargetView(tex.Get(), &rd, &hostRtv)))
        return false;
    const float hostColor[4] = {0.2f, 0.3f, 0.4f, 1.0f};
    ctx->ClearRenderTargetView(hostRtv.Get(), hostColor);

    D3D11_BLEND_DESC bd{};
    bd.RenderTarget[0].RenderTargetWriteMask = 0x5;
    ComPtr<ID3D11BlendState> hostBlend;
    dev->CreateBlendState(&bd, &hostBlend);
    D3D11_RASTERIZER_DESC rsd{};
    rsd.FillMode = D3D11_FILL_WIREFRAME;
    rsd.CullMode = D3D11_CULL_BACK;
    ComPtr<ID3D11RasterizerState> hostRs;
    dev->CreateRasterizerState(&rsd, &hostRs);
    D3D11_VIEWPORT hostVp{3, 4, 123, 45, 0, 1};
    const float factor[4] = {0.1f, 0.2f, 0.3f, 0.4f};
    ctx->OMSetBlendState(hostBlend.Get(), factor, 0x1234);
    ctx->RSSetState(hostRs.Get());
    ctx->RSSetViewports(1, &hostVp);
    ctx->OMSetRenderTargets(1, hostRtv.GetAddressOf(), nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP);

    backend.SetRenderTarget(rtv.Get(), w, h);
    backend.Execute(frame);

    ComPtr<ID3D11BlendState> b;
    float f[4];
    UINT mask = 0;
    ctx->OMGetBlendState(&b, f, &mask);
    ComPtr<ID3D11RasterizerState> rs;
    ctx->RSGetState(&rs);
    UINT n = 1;
    D3D11_VIEWPORT vp{};
    ctx->RSGetViewports(&n, &vp);
    ComPtr<ID3D11RenderTargetView> boundRtv;
    ctx->OMGetRenderTargets(1, &boundRtv, nullptr);
    D3D11_PRIMITIVE_TOPOLOGY topo;
    ctx->IAGetPrimitiveTopology(&topo);
    bool ok = b.Get() == hostBlend.Get() && mask == 0x1234 && f[2] == 0.3f && rs.Get() == hostRs.Get() &&
              vp.Width == 123 && vp.TopLeftX == 3 && boundRtv.Get() == hostRtv.Get() &&
              topo == D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP;
    ctx->ClearState();

    // Read back the stored bytes (resolve first when multisampled; typeless resolves as UNORM).
    td.SampleDesc.Count = 1;
    td.BindFlags = 0;
    td.Usage = D3D11_USAGE_STAGING;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging, resolved;
    dev->CreateTexture2D(&td, nullptr, &staging);
    if (host.samples > 1) {
        D3D11_TEXTURE2D_DESC rdsc = td;
        rdsc.Usage = D3D11_USAGE_DEFAULT;
        rdsc.CPUAccessFlags = 0;
        dev->CreateTexture2D(&rdsc, nullptr, &resolved);
        const DXGI_FORMAT resolveFormat =
            host.resourceFormat == DXGI_FORMAT_R8G8B8A8_TYPELESS ? DXGI_FORMAT_R8G8B8A8_UNORM : host.resourceFormat;
        ctx->ResolveSubresource(resolved.Get(), 0, tex.Get(), 0, resolveFormat);
        ctx->CopyResource(staging.Get(), resolved.Get());
    } else {
        ctx->CopyResource(staging.Get(), tex.Get());
    }
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m))) return false;
    out.w = w;
    out.h = h;
    out.data.resize(size_t(w) * h * 4);
    for (int y = 0; y < h; ++y)
        std::memcpy(&out.data[size_t(y) * w * 4], (const u8*)m.pData + size_t(y) * m.RowPitch, size_t(w) * 4);
    ctx->Unmap(staging.Get(), 0);
    if (!outDir.empty()) SavePng((outDir + L"/" + host.file).c_str(), w, h, out.data.data(), UINT(w * 4), Crop{}, true);
    return ok;
}

#if defined(IDEX_BACKEND_DX12)
// ===========================================================================
// --dx12: the same scene through dx12::Backend, rendered offscreen (no window or swap chain) into a
// B8G8R8A8 target like the DX11 swap chain's, so it is checked against the same reference image.
// ===========================================================================
struct Dx12Options {
    bool warp = false, deviceLoss = false, debugShaders = false, strictDebugLayer = false;
    float scale = 0;
    const char* screenshot = nullptr;
    const char* golden = nullptr;
    const char* diffOut = nullptr;
    const char* embeddedOut = nullptr;
    int tolerance = 8;
    double maxDiffPercent = 0.5;
};

void Barrier12(ID3D12GraphicsCommandList* list, ID3D12Resource* res, D3D12_RESOURCE_STATES from,
               D3D12_RESOURCE_STATES to) {
    if (from == to) return;
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = res;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = from;
    b.Transition.StateAfter = to;
    list->ResourceBarrier(1, &b);
}

// Device, queue and one command list that is submitted and waited for after every recording.
struct Dx12Context {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;  // open between Submit() calls
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12DescriptorHeap> rtvHeap;    // for clearing the host targets
    u64 fenceValue = 0;
    HANDLE event = nullptr;

    bool Create(bool warp) {
        dx12::DeviceOptions o;
        o.debugLayer = true;
        o.forceWarp = warp;
        if (!dx12::CreateDevice(o, &device)) return false;
        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        hd.NumDescriptors = 1;
        if (!event) event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        return event && SUCCEEDED(device->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue))) &&
               SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))) &&
               SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
                                                   IID_PPV_ARGS(&list))) &&
               SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))) &&
               SUCCEEDED(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtvHeap)));
    }
    // Closes, submits and waits for the list; it is open again afterwards.
    bool Submit() {
        const HRESULT hr = list->Close();
        if (FAILED(hr)) {
            std::printf("command list: Close failed (0x%08X), device removed reason 0x%08X\n", (unsigned)hr,
                        (unsigned)device->GetDeviceRemovedReason());
            return false;
        }
        ID3D12CommandList* lists[] = {list.Get()};
        queue->ExecuteCommandLists(1, lists);
        if (FAILED(queue->Signal(fence.Get(), ++fenceValue))) return false;
        if (fence->GetCompletedValue() < fenceValue) {
            fence->SetEventOnCompletion(fenceValue, event);
            WaitForSingleObject(event, INFINITE);
        }
        const HRESULT removed = device->GetDeviceRemovedReason();
        if (FAILED(removed)) {
            std::printf("device removed (0x%08X)\n", (unsigned)removed);
            return false;
        }
        return SUCCEEDED(allocator->Reset()) && SUCCEEDED(list->Reset(allocator.Get(), nullptr));
    }
    void ReleaseAllButDevice() {
        list.Reset();
        allocator.Reset();
        fence.Reset();
        rtvHeap.Reset();
        queue.Reset();
    }
};

ComPtr<ID3D12Resource> CreateTarget12(ID3D12Device* device, int w, int h, DXGI_FORMAT format, UINT samples,
                                      D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE* clear) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = (UINT64)w;
    d.Height = (UINT)h;
    d.DepthOrArraySize = 1;
    d.MipLevels = 1;
    d.Format = format;
    d.SampleDesc.Count = samples;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    ComPtr<ID3D12Resource> res;
    device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, state, clear, IID_PPV_ARGS(&res));
    return res;
}

// Reads a texture that is in `state` (resolved with `resolveFormat` first when multisampled) as tightly
// packed 4-byte texels; it is back in `state` afterwards.
bool Read12(Dx12Context& c, ID3D12Resource* tex, D3D12_RESOURCE_STATES state, DXGI_FORMAT resolveFormat, Pixels& out) {
    D3D12_RESOURCE_DESC desc = tex->GetDesc();
    ID3D12Resource* src = tex;
    ComPtr<ID3D12Resource> resolved;
    if (desc.SampleDesc.Count > 1) {
        resolved = CreateTarget12(c.device.Get(), (int)desc.Width, (int)desc.Height, desc.Format, 1,
                                  D3D12_RESOURCE_STATE_RESOLVE_DEST, nullptr);
        if (!resolved) return false;
        Barrier12(c.list.Get(), tex, state, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
        c.list->ResolveSubresource(resolved.Get(), 0, tex, 0, resolveFormat);
        Barrier12(c.list.Get(), tex, D3D12_RESOURCE_STATE_RESOLVE_SOURCE, state);
        Barrier12(c.list.Get(), resolved.Get(), D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
        src = resolved.Get();
        desc = resolved->GetDesc();  // single-sampled (also the alignment)
    } else {
        Barrier12(c.list.Get(), tex, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    }
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
    UINT64 total = 0;
    c.device->GetCopyableFootprints(&desc, 0, 1, 0, &fp, nullptr, nullptr, &total);
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = total;
    bd.Height = 1;
    bd.DepthOrArraySize = 1;
    bd.MipLevels = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> buffer;
    if (FAILED(c.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST,
                                                 nullptr, IID_PPV_ARGS(&buffer))))
        return false;
    D3D12_TEXTURE_COPY_LOCATION to{}, from{};
    to.pResource = buffer.Get();
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint = fp;
    from.pResource = src;
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    c.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    if (src == tex) Barrier12(c.list.Get(), tex, D3D12_RESOURCE_STATE_COPY_SOURCE, state);
    if (!c.Submit()) return false;
    void* mapped = nullptr;
    if (FAILED(buffer->Map(0, nullptr, &mapped))) return false;
    out.w = (int)desc.Width;
    out.h = (int)desc.Height;
    out.data.resize(size_t(out.w) * out.h * 4);
    for (int y = 0; y < out.h; ++y)
        std::memcpy(&out.data[size_t(y) * out.w * 4], (const u8*)mapped + fp.Offset + size_t(y) * fp.Footprint.RowPitch,
                    size_t(out.w) * 4);
    buffer->Unmap(0, nullptr);
    return true;
}

int DumpDebugMessages12(ID3D12Device* device) {
    ComPtr<ID3D12InfoQueue> q;
    if (!device || FAILED(device->QueryInterface(IID_PPV_ARGS(&q)))) return -1;
    UINT64 n = q->GetNumStoredMessages();
    int shown = 0;
    for (UINT64 i = 0; i < n; ++i) {
        SIZE_T len = 0;
        q->GetMessage(i, nullptr, &len);
        std::vector<char> buf(len);
        auto* msg = reinterpret_cast<D3D12_MESSAGE*>(buf.data());
        if (SUCCEEDED(q->GetMessage(i, msg, &len)) && msg->Severity <= D3D12_MESSAGE_SEVERITY_WARNING) {
            std::printf("D3D12: %.*s\n", (int)msg->DescriptionByteLength, msg->pDescription);
            ++shown;
        }
    }
    q->ClearStoredMessages();
    return shown;
}

int RunDx12(const Dx12Options& o) {
    if (!o.screenshot) {
        std::printf("--dx12 renders offscreen: use it with --screenshot\n");
        return 1;
    }
    Dx12Context ctx;
    if (!ctx.Create(o.warp)) {
        std::printf("no D3D12 device\n");
        return 1;
    }
    dx12::BackendOptions bo;
    bo.debugShaders = o.debugShaders;
    dx12::Backend backend(ctx.device.Get(), ctx.queue.Get(), bo);
    if (!backend.IsValid()) {
        std::printf("backend failed\n");
        return 1;
    }
    std::printf("backend: %s\n", backend.Name());
    int warnings = 0;  // debug-layer messages of devices released during the run

    const float scale = o.scale > 0 ? o.scale : 1.0f;
    const int w = (int)std::lround(1280 * scale), h = (int)std::lround(900 * scale);
    const std::vector<u8> lutPixels = BuildLut();
    TexturePtr lut = backend.CreateTexture({256, 256, TextureFormat::RGBA8}, lutPixels.data(), 256 * 4);
    LabelAtlas labels;
    labels.Build(scale, AllLabels());
    TexturePtr atlas = backend.CreateTexture({LabelAtlas::kSize, LabelAtlas::kSize, TextureFormat::R8, true}, nullptr, 0);
    backend.UpdateTexture(atlas.get(), 0, 0, LabelAtlas::kSize, LabelAtlas::kSize, labels.Pixels().data(),
                          LabelAtlas::kSize);
    const std::vector<u8> imagePixels = BuildImage(256);
    // Exercise owner-managed recovery as used by Renderer for ideX::Texture.
    TexturePtr image = backend.CreateTexture({256, 256, TextureFormat::RGBA8, false, false}, imagePixels.data(), 256 * 4);
    const std::vector<u8> iconPixels = BuildIcon(256);
    TexturePtr icon = backend.CreateTexture({256, 256, TextureFormat::RGBA8}, iconPixels.data(), 256 * 4);
    const std::vector<u8> dotPixels = BuildIcon(8);
    TexturePtr dot = backend.CreateTexture({8, 8, TextureFormat::RGBA8}, dotPixels.data(), 8 * 4);
    Scene scene;
    scene.atlas = &labels;
    scene.imageTexture = image.get();
    scene.iconTexture = icon.get();
    scene.dotTexture = dot.get();

    const Color background = Color::Hex(0x0B1020);
    D3D12_CLEAR_VALUE clear{};  // matches the frame's clear (no "mismatching clear value" warnings)
    clear.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    clear.Color[0] = background.r, clear.Color[1] = background.g, clear.Color[2] = background.b, clear.Color[3] = 1;
    ComPtr<ID3D12Resource> target =
        CreateTarget12(ctx.device.Get(), w, h, DXGI_FORMAT_B8G8R8A8_UNORM, 1, D3D12_RESOURCE_STATE_RENDER_TARGET, &clear);
    if (!target) return 1;

    auto execute = [&](ID3D12Resource* rt, DXGI_FORMAT view, D3D12_RESOURCE_STATES state, const RenderFrame& f) {
        backend.BeginFrame();
        backend.SetCommandList(ctx.list.Get());
        backend.SetRenderTarget(rt, f.targetWidth, f.targetHeight, view, (u32)state);
        backend.Execute(f);
        return ctx.Submit();
    };
    auto render = [&](float time) {
        scene.Reset(scale);
        BuildScene(scene, time, {-1, -1}, Vec2((float)w, (float)h) / scale);
        return execute(target.Get(), DXGI_FORMAT_UNKNOWN, D3D12_RESOURCE_STATE_RENDER_TARGET,
                       scene.Frame(w, h, atlas.get(), lut.get(), background));
    };

    // Fixed time, a few frames so every path runs more than once (and the frames in flight rotate).
    bool ok = true;
    for (int i = 0; i < 3; ++i) ok &= render(1.0f);
    Pixels actual;
    ok = ok && Read12(ctx, target.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, DXGI_FORMAT_UNKNOWN, actual) &&
         SavePng(win32::Utf8ToWide(o.screenshot).c_str(), actual.w, actual.h, actual.data.data(), UINT(actual.w * 4), Crop{});
    const auto& st = backend.LastStats();
    std::printf("screenshot %s: %s (%dx%d), draws %u, blur passes %u, layers %u, backdrops %u, uploads %u, "
                "layer textures %.1f MB\n",
                o.screenshot, ok ? "saved" : "FAILED", w, h, st.drawCalls, st.blurPasses, st.layers, st.backdrops,
                st.uploads, double(st.layerTextureBytes) / (1024.0 * 1024.0));

    bool compareOk = true;
    if (o.golden) {
        Pixels expected;
        const bool loaded = ok && LoadPng(win32::Utf8ToWide(o.golden).c_str(), expected);
        const ImageDiff d = loaded ? Compare(expected, actual, o.tolerance) : ImageDiff{255, size_t(-1)};
        const double percent = loaded ? 100.0 * double(d.differing) / double(std::max(actual.w * actual.h, 1)) : 100.0;
        compareOk = loaded && expected.w == actual.w && expected.h == actual.h && percent <= o.maxDiffPercent;
        std::printf("compare with %s: %s (max diff %d, %.3f%% texels > %d, allowed %.3f%%)\n", o.golden,
                    !loaded ? "could not load" : compareOk ? "OK" : "FAILED", d.maxDiff, percent, o.tolerance,
                    o.maxDiffPercent);
        if (!compareOk && loaded && o.diffOut) {
            const Pixels diff = DiffImage(expected, actual);
            SavePng(win32::Utf8ToWide(o.diffOut).c_str(), diff.w, diff.h, diff.data.data(), UINT(diff.w * 4), Crop{});
        }
    }

    // Embedded mode: host targets in other formats and states, drawn over existing contents. sRGB views
    // of typeless resources go through a UNORM view; typed _SRGB resources through an intermediate target.
    // Both must store the same bytes (MSAA resolves average differently in sRGB, so edges get a tolerance).
    scene.Reset(scale);
    BuildScene(scene, 1.0f, {-1, -1}, Vec2(1280, 900));
    RenderFrame frame = scene.Frame(1280, 900, atlas.get(), lut.get(), Colors::Black);
    frame.clear = false;
    struct Host12 {
        const char* name;
        DXGI_FORMAT resourceFormat, viewFormat;
        UINT samples;
        D3D12_RESOURCE_STATES state;  // the state the host keeps it in
        const wchar_t* file;
    };
    const Host12 hosts[] = {
        {"typeless + sRGB view, COMMON state", DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 1,
         D3D12_RESOURCE_STATE_COMMON, L"dx12_embedded_typeless.png"},
        {"4x MSAA, typeless + sRGB view", DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 4,
         D3D12_RESOURCE_STATE_RENDER_TARGET, L"dx12_embedded_msaa.png"},
        {"typed sRGB, PIXEL_SHADER_RESOURCE state", DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 1,
         D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, L"dx12_embedded_srgb.png"},
        {"4x MSAA, typed sRGB", DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 4,
         D3D12_RESOURCE_STATE_RENDER_TARGET, L"dx12_embedded_srgb_msaa.png"},
    };
    Pixels hostPixels[4];
    bool embeddedOk = ok;
    for (int i = 0; i < 4 && embeddedOk; ++i) {
        const Host12& host = hosts[i];
        D3D12_CLEAR_VALUE hostClear{};
        hostClear.Format = host.viewFormat;
        hostClear.Color[0] = 0.2f, hostClear.Color[1] = 0.3f, hostClear.Color[2] = 0.4f, hostClear.Color[3] = 1.0f;
        ComPtr<ID3D12Resource> tex = CreateTarget12(ctx.device.Get(), 1280, 900, host.resourceFormat, host.samples,
                                                    D3D12_RESOURCE_STATE_RENDER_TARGET, &hostClear);
        bool done = tex != nullptr;
        if (done) {
            D3D12_RENDER_TARGET_VIEW_DESC rv{};
            rv.Format = host.viewFormat;
            rv.ViewDimension = host.samples > 1 ? D3D12_RTV_DIMENSION_TEXTURE2DMS : D3D12_RTV_DIMENSION_TEXTURE2D;
            const D3D12_CPU_DESCRIPTOR_HANDLE rtv = ctx.rtvHeap->GetCPUDescriptorHandleForHeapStart();
            ctx.device->CreateRenderTargetView(tex.Get(), &rv, rtv);
            ctx.list->ClearRenderTargetView(rtv, hostClear.Color, 0, nullptr);
            Barrier12(ctx.list.Get(), tex.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, host.state);
            const DXGI_FORMAT resolveFormat = host.resourceFormat == DXGI_FORMAT_R8G8B8A8_TYPELESS
                                                  ? DXGI_FORMAT_R8G8B8A8_UNORM
                                                  : host.resourceFormat;
            done = execute(tex.Get(), host.viewFormat, host.state, frame) &&
                   Read12(ctx, tex.Get(), host.state, resolveFormat, hostPixels[i]);
            if (done && o.embeddedOut)
                SavePng((win32::Utf8ToWide(o.embeddedOut) + L"/" + host.file).c_str(), 1280, 900,
                        hostPixels[i].data.data(), 1280 * 4, Crop{}, true);
        }
        std::printf("embedded, %s host target: %s", host.name, done ? "rendered" : "FAILED");
        embeddedOk &= done;
        if (done && i >= 2) {  // typed sRGB vs. the typeless reference with the same sample count
            const bool msaa = host.samples > 1;
            const ImageDiff d = Compare(hostPixels[i - 2], hostPixels[i], msaa ? 8 : 1);
            const bool same = d.differing <= (msaa ? hostPixels[i].data.size() / 4 / 100 : 0);
            std::printf(", matches the typeless reference %s (max diff %d, %zu texels > %d)", same ? "OK" : "FAILED",
                        d.maxDiff, d.differing, msaa ? 8 : 1);
            embeddedOk &= same;
        }
        std::printf("\n");
    }

    bool lossOk = true;
    if (o.deviceLoss) {
        // Simulated device loss: everything ideX made goes with the old device, a new device is created, and
        // the same frame must come out identical. The owner restores the atlas and image.
        // The backend restores the LUT, icon and dot from retained CPU copies.
        Pixels before, after;
        lossOk = render(1.0f) && Read12(ctx, target.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, DXGI_FORMAT_UNKNOWN, before);
        backend.InvalidateDeviceObjects();
        warnings += std::max(DumpDebugMessages12(ctx.device.Get()), 0);
        target.Reset();
        ctx.ReleaseAllButDevice();
        const ULONG refs = ctx.device.Detach()->Release();  // 0: nothing keeps the old device alive
        lossOk = lossOk && ctx.Create(o.warp);
        if (lossOk) {
            target = CreateTarget12(ctx.device.Get(), w, h, DXGI_FORMAT_B8G8R8A8_UNORM, 1,
                                    D3D12_RESOURCE_STATE_RENDER_TARGET, &clear);
            lossOk = target && backend.CreateDeviceObjects(ctx.device.Get(), ctx.queue.Get());
        }
        if (lossOk) {
            backend.UpdateTexture(image.get(), 0, 0, 256, 256, imagePixels.data(), 256 * 4);
            backend.UpdateTexture(atlas.get(), 0, 0, LabelAtlas::kSize, LabelAtlas::kSize, labels.Pixels().data(),
                                  LabelAtlas::kSize);
            lossOk = render(1.0f) &&
                     Read12(ctx, target.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, DXGI_FORMAT_UNKNOWN, after);
        }
        const ImageDiff d = Compare(before, after, 0);
        lossOk = lossOk && refs == 0 && d.differing == 0;
        std::printf("device loss: old device references left after invalidation: %lu, frame on the new device: %s "
                    "(max diff %d, %zu texels differ)\n",
                    refs, lossOk ? "identical" : "FAILED", d.maxDiff, d.differing);
    }
    const int last = DumpDebugMessages12(ctx.device.Get());
    if (last > 0) warnings += last;
    std::printf("D3D12 debug layer: %s\n", last < 0 ? "not available" : warnings == 0 ? "no warnings" : "see above");
    if (o.strictDebugLayer && (last < 0 || warnings != 0)) {
        std::printf("--strict-debug-layer: %s\n", last < 0 ? "the debug layer is not installed" : "FAILED");
        return 3;
    }
    return ok && lossOk && embeddedOk && compareOk ? 0 : 2;
}
#endif

} // namespace

int main(int argc, char** argv) {
    const char* screenshot = nullptr;
    bool logInput = false;
    bool warp = false;
    bool deviceLossTest = false;
    bool debugShaders = false;
    const char* embeddedOut = nullptr;
    const char* golden = nullptr;   // reference PNG for --compare
    const char* diffOut = nullptr;  // difference image when the comparison fails
    int tolerance = 8;              // per-channel difference that still counts as equal
    double maxDiffPercent = 0.5;    // share of texels allowed beyond the tolerance
    bool strictDebugLayer = false;  // debug-layer warnings fail the run
    bool useDx12 = false;           // render through dx12::Backend (offscreen)
    float scaleOverride = 0;
    std::vector<std::pair<Crop, std::string>> zooms;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--screenshot") && i + 1 < argc) screenshot = argv[++i];
        else if (!std::strcmp(argv[i], "--log-input")) logInput = true;
        else if (!std::strcmp(argv[i], "--warp")) warp = true;
        else if (!std::strcmp(argv[i], "--device-loss")) deviceLossTest = true;
        else if (!std::strcmp(argv[i], "--debug-shaders")) debugShaders = true;
        else if (!std::strcmp(argv[i], "--embedded-out") && i + 1 < argc) embeddedOut = argv[++i];
        else if (!std::strcmp(argv[i], "--scale") && i + 1 < argc) scaleOverride = (float)std::atof(argv[++i]);
        else if (!std::strcmp(argv[i], "--zoom") && i + 6 < argc) {
            Crop c{std::atoi(argv[i + 1]), std::atoi(argv[i + 2]), std::atoi(argv[i + 3]), std::atoi(argv[i + 4]),
                   std::max(1, std::atoi(argv[i + 5]))};
            zooms.push_back({c, argv[i + 6]});
            i += 6;
        }
        else if (!std::strcmp(argv[i], "--compare") && i + 1 < argc) golden = argv[++i];
        else if (!std::strcmp(argv[i], "--tolerance") && i + 1 < argc) tolerance = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--max-diff-percent") && i + 1 < argc) maxDiffPercent = std::atof(argv[++i]);
        else if (!std::strcmp(argv[i], "--diff") && i + 1 < argc) diffOut = argv[++i];
        else if (!std::strcmp(argv[i], "--strict-debug-layer")) strictDebugLayer = true;
        else if (!std::strcmp(argv[i], "--dx12")) useDx12 = true;
    }
    if (useDx12) {
#if defined(IDEX_BACKEND_DX12)
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);  // WIC (PNG files)
        Dx12Options o;
        o.warp = warp;
        o.deviceLoss = deviceLossTest;
        o.debugShaders = debugShaders;
        o.strictDebugLayer = strictDebugLayer;
        o.scale = scaleOverride;
        o.screenshot = screenshot;
        o.golden = golden;
        o.diffOut = diffOut;
        o.embeddedOut = embeddedOut;
        o.tolerance = tolerance;
        o.maxDiffPercent = maxDiffPercent;
        return RunDx12(o);
#else
        std::printf("built without IDEX_BACKEND_DX12\n");
        return 1;
#endif
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    win32::WindowDesc wd;
    wd.title = "ideX backend_test";
    wd.size = {1280, 900};
    wd.visible = screenshot == nullptr;
    win32::Window window(wd);
    if (!window.Handle()) return 1;

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    dx11::DeviceOptions devOpts;
    devOpts.debugLayer = true;
    devOpts.forceWarp = warp;
    if (!dx11::CreateDevice(devOpts, &device, &context)) {
        std::printf("no D3D11 device\n");
        return 1;
    }
    dx11::SwapChainDesc sd;
    sd.hwnd = window.Handle();
    sd.vsync = true;
    if (screenshot && scaleOverride > 0) {  // render the 1280x900 DIP scene at another pixel scale
        sd.width = (int)std::lround(1280 * scaleOverride);
        sd.height = (int)std::lround(900 * scaleOverride);
    }
    auto swapChain = std::make_unique<dx11::SwapChain>(device.Get(), sd);
    dx11::BackendOptions bo;
    bo.preserveState = true;
    bo.debugShaders = debugShaders;
    dx11::Backend backend(device.Get(), context.Get(), bo);
    if (!swapChain->IsValid() || !backend.IsValid()) {
        std::printf("swap chain or backend failed\n");
        return 1;
    }
    std::printf("backend: %s, tearing supported: %d, dpi scale %.2f\n", backend.Name(), swapChain->TearingSupported(),
                window.DpiScale());

    // Textures.
    const std::vector<u8> lutPixels = BuildLut();
    TexturePtr lut = backend.CreateTexture({256, 256, TextureFormat::RGBA8}, lutPixels.data(), 256 * 4);
    LabelAtlas labels;
    auto pixelScale = [&] { return scaleOverride > 0 ? scaleOverride : window.DpiScale(); };
    float atlasScale = pixelScale();
    labels.Build(atlasScale, AllLabels());
    TexturePtr atlas = backend.CreateTexture({LabelAtlas::kSize, LabelAtlas::kSize, TextureFormat::R8, true}, nullptr, 0);
    backend.UpdateTexture(atlas.get(), 0, 0, LabelAtlas::kSize, LabelAtlas::kSize, labels.Pixels().data(),
                          LabelAtlas::kSize);
    const std::vector<u8> imagePixels = BuildImage(256);
    TexturePtr image = backend.CreateTexture({256, 256, TextureFormat::RGBA8}, imagePixels.data(), 256 * 4);
    const std::vector<u8> iconPixels = BuildIcon(256);
    TexturePtr icon = backend.CreateTexture({256, 256, TextureFormat::RGBA8}, iconPixels.data(), 256 * 4);
    const std::vector<u8> dotPixels = BuildIcon(8);
    TexturePtr dot = backend.CreateTexture({8, 8, TextureFormat::RGBA8}, dotPixels.data(), 8 * 4);

    InputLogger input;
    input.verbose = logInput;
    window.SetInputTarget(input);  // template path: ContextInputSink<InputLogger>
    win32::PlatformServices services(window.Handle());
    services.SetCursor(Cursor::Arrow);

    Scene scene;
    scene.atlas = &labels;
    scene.imageTexture = image.get();
    scene.iconTexture = icon.get();
    scene.dotTexture = dot.get();
    const double start = win32::TimeSeconds();
    double lastTitle = start;
    int frames = 0;
    bool deviceLost = false;

    auto render = [&](float time) {
        const int w = swapChain->Width(), h = swapChain->Height();
        const float scale = pixelScale();
        if (scale != atlasScale) {  // DPI changed: re-rasterize the labels (exercises UpdateTexture)
            atlasScale = scale;
            labels.Build(scale, AllLabels());
            backend.UpdateTexture(atlas.get(), 0, 0, LabelAtlas::kSize, LabelAtlas::kSize, labels.Pixels().data(),
                                  LabelAtlas::kSize);
        }
        scene.Reset(scale);
        BuildScene(scene, time, input.mouse, Vec2((float)w, (float)h) / scale);
        RenderFrame frame = scene.Frame(w, h, atlas.get(), lut.get(), Color::Hex(0x0B1020));
        backend.SetRenderTarget(swapChain->RenderTargetView(), w, h);
        backend.Execute(frame);
    };

    window.onResize = [&](int w, int h, float) { swapChain->Resize(w, h); };
    window.onPaint = [&] {
        render((float)(win32::TimeSeconds() - start));
        swapChain->Present();
    };

    if (screenshot) {
        // Fixed time, a few frames so every path runs more than once, then save.
        for (int i = 0; i < 3; ++i) render(1.0f);
        std::wstring path = win32::Utf8ToWide(screenshot);
        bool ok = CaptureBackBuffer(device.Get(), context.Get(), swapChain->RenderTargetView(), path.c_str());
        const auto& st = backend.LastStats();
        std::printf("screenshot %s: %s (%dx%d), draws %u, blur passes %u, layers %u, backdrops %u, "
                    "layer textures %.1f MB\n",
                    screenshot,
                    ok ? "saved" : "FAILED", swapChain->Width(), swapChain->Height(), st.drawCalls, st.blurPasses,
                    st.layers, st.backdrops, double(st.layerTextureBytes) / (1024.0 * 1024.0));
        for (const auto& [crop, file] : zooms) {
            std::wstring zp = win32::Utf8ToWide(file);
            std::printf("zoom %s: %s\n", file.c_str(),
                        CaptureBackBuffer(device.Get(), context.Get(), swapChain->RenderTargetView(), zp.c_str(), crop)
                            ? "saved"
                            : "FAILED");
        }
        // Reference-image check (CI renders with --warp and compares with a committed golden PNG).
        bool compareOk = true;
        if (golden) {
            Pixels actual, expected;
            const bool loaded = ReadTarget(device.Get(), context.Get(), swapChain->RenderTargetView(), actual) &&
                                LoadPng(win32::Utf8ToWide(golden).c_str(), expected);
            const ImageDiff d = loaded ? Compare(expected, actual, tolerance) : ImageDiff{255, size_t(-1)};
            const double percent = loaded ? 100.0 * double(d.differing) / double(std::max(actual.w * actual.h, 1)) : 100.0;
            compareOk = loaded && expected.w == actual.w && expected.h == actual.h && percent <= maxDiffPercent;
            std::printf("compare with %s: %s (max diff %d, %.3f%% texels > %d, allowed %.3f%%)\n", golden,
                        !loaded ? "could not load" : compareOk ? "OK" : "FAILED", d.maxDiff, percent, tolerance,
                        maxDiffPercent);
            if (!compareOk && loaded && diffOut) {
                const Pixels diff = DiffImage(expected, actual);
                SavePng(win32::Utf8ToWide(diffOut).c_str(), diff.w, diff.h, diff.data.data(), UINT(diff.w * 4), Crop{});
            }
        }
        // Embedded mode: sRGB views on typeless resources are drawn through a UNORM alias; typed _SRGB
        // resources through an intermediate target. Both must store the same bytes (typed sRGB vs. the
        // typeless reference; MSAA resolves average differently in sRGB, so edges get a tolerance).
        scene.Reset(pixelScale());
        BuildScene(scene, 1.0f, {-1, -1}, Vec2(1280, 900));
        RenderFrame frame = scene.Frame(1280, 900, atlas.get(), lut.get(), Colors::Black);
        frame.clear = false;
        const HostTarget hosts[] = {
            {"typeless + sRGB view", DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 1,
             L"embedded_typeless.png"},
            {"4x MSAA, typeless + sRGB view", DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 4,
             L"embedded_msaa.png"},
            {"typed sRGB", DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 1, L"embedded_srgb.png"},
            {"4x MSAA, typed sRGB", DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 4,
             L"embedded_srgb_msaa.png"},
        };
        Pixels hostPixels[4];
        bool embeddedOk = true;
        for (int i = 0; i < 4; ++i) {
            const bool preserved =
                CheckStatePreserved(device.Get(), context.Get(), backend, frame, 1280, 900, hosts[i], hostPixels[i],
                                    embeddedOut ? win32::Utf8ToWide(embeddedOut) : std::wstring());
            std::printf("embedded, %s host target: state preserved %s", hosts[i].name, preserved ? "OK" : "FAILED");
            embeddedOk &= preserved;
            if (i >= 2) {  // typed sRGB vs. the typeless reference with the same sample count
                const bool msaa = hosts[i].samples > 1;
                const ImageDiff d = Compare(hostPixels[i - 2], hostPixels[i], msaa ? 8 : 1);
                const bool same = d.differing <= (msaa ? hostPixels[i].data.size() / 4 / 100 : 0);
                std::printf(", matches the typeless reference %s (max diff %d, %zu texels > %d)", same ? "OK" : "FAILED",
                            d.maxDiff, d.differing, msaa ? 8 : 1);
                embeddedOk &= same;
            }
            std::printf("\n");
        }
        bool lossOk = true;
        if (deviceLossTest) {
            // Simulated device loss: everything ideX made goes with the old device, a new device and swap
            // chain are created, and the same frame must come out identical. Static textures (LUT, image)
            // restore themselves from the backend's CPU copies; the dynamic atlas is re-uploaded by its
            // owner (this test), as Renderer::InvalidateDeviceObjects() arranges for the real font atlas.
            Pixels before, after;
            render(1.0f);
            ReadTarget(device.Get(), context.Get(), swapChain->RenderTargetView(), before);
            backend.InvalidateDeviceObjects();
            swapChain.reset();
            context->ClearState();
            context->Flush();
            context.Reset();
            const ULONG refs = device.Detach()->Release();  // 0: nothing keeps the old device alive
            lossOk = dx11::CreateDevice(devOpts, &device, &context);
            if (lossOk) {
                swapChain = std::make_unique<dx11::SwapChain>(device.Get(), sd);
                lossOk = swapChain->IsValid() && backend.CreateDeviceObjects(device.Get(), context.Get());
            }
            if (lossOk) {
                backend.UpdateTexture(atlas.get(), 0, 0, LabelAtlas::kSize, LabelAtlas::kSize, labels.Pixels().data(),
                                      LabelAtlas::kSize);
                render(1.0f);
                lossOk = ReadTarget(device.Get(), context.Get(), swapChain->RenderTargetView(), after);
            }
            const ImageDiff d = Compare(before, after, 0);
            lossOk = lossOk && refs == 0 && d.differing == 0;
            std::printf("device loss: old device references left after invalidation: %lu, frame on the new device: %s "
                        "(max diff %d, %zu texels differ)\n",
                        refs, lossOk ? "identical" : "FAILED", d.maxDiff, d.differing);
            if (lossOk) {
                std::wstring ap = win32::Utf8ToWide(std::string(screenshot) + ".after_device_loss.png");
                CaptureBackBuffer(device.Get(), context.Get(), swapChain->RenderTargetView(), ap.c_str());
            }
        }
        int warnings = DumpDebugMessages(device.Get());
        std::printf("D3D11 debug layer: %s\n", warnings < 0 ? "not available" : warnings == 0 ? "no warnings" : "see above");
        if (strictDebugLayer && warnings != 0) {
            std::printf("--strict-debug-layer: %s\n", warnings < 0 ? "the debug layer is not installed" : "FAILED");
            return 3;
        }
        return ok && lossOk && embeddedOk && compareOk ? 0 : 2;
    }

    MSG msg{};
    while (msg.message != WM_QUIT && !deviceLost) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) break;
        }
        if (msg.message == WM_QUIT || !window.IsOpen()) break;
        if (window.IsMinimized()) {
            WaitMessage();
            continue;
        }
        swapChain->WaitForNextFrame();
        render((float)(win32::TimeSeconds() - start));
        deviceLost = !swapChain->Present();
        ++frames;
        const double now = win32::TimeSeconds();
        if (now - lastTitle > 0.5) {
            const auto& st = backend.LastStats();
            char title[256];
            std::snprintf(title, sizeof(title), "ideX backend_test  |  %.2f ms/frame  |  draws %u, blur passes %u, layers %u",
                          (now - lastTitle) * 1000.0 / std::max(frames, 1), st.drawCalls, st.blurPasses, st.layers);
            window.SetTitle(title);
            lastTitle = now;
            frames = 0;
            if (DumpDebugMessages(device.Get()) > 0) std::printf("(debug layer messages above)\n");
        }
    }
    return 0;
}
