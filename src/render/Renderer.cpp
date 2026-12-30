#include "ideX/render/Renderer.h"

#include "FontSystem.h"

#include "ideX/render/Texture.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <unordered_map>

namespace ideX {

namespace {

constexpr int kLutSize = 256;

float LerpHueDeg(float a, float b, float t) {
    float d = std::fmod(b - a + 540.0f, 360.0f) - 180.0f;
    float h = std::fmod(a + d * t, 360.0f);
    return h < 0.0f ? h + 360.0f : h;
}

// Interpolates two colors in `space` with premultiplied alpha (CSS Color 4 rules): a fully
// transparent end contributes no color, and hue-less ends take the other end's hue.
Color MixPremultiplied(const Color& x, const Color& y, float t, ColorSpace space) {
    const float a = Lerp(x.a, y.a, t);
    if (a <= 1e-6f) {
        Color c = Color::Mix(x, y, t, space);  // keep a sensible rgb for filtering next to visible texels
        return {c.r, c.g, c.b, 0.0f};
    }
    const float wa = (1.0f - t) * x.a, wb = t * y.a;  // premultiplied weights
    auto mix = [&](float va, float vb) { return (va * wa + vb * wb) / a; };
    switch (space) {
    case ColorSpace::sRGB:
        return {mix(x.r, y.r), mix(x.g, y.g), mix(x.b, y.b), a};
    case ColorSpace::LinearRGB: {
        Color lx = x.ToLinear(), ly = y.ToLinear();
        return Color::FromLinear(mix(lx.r, ly.r), mix(lx.g, ly.g), mix(lx.b, ly.b), a);
    }
    case ColorSpace::Oklab: {
        Oklab p = x.ToOklab(), q = y.ToOklab();
        return Color::FromOklab(mix(p.L, q.L), mix(p.a, q.a), mix(p.b, q.b), a);
    }
    case ColorSpace::Oklch: {
        Oklch p = x.ToOklch(), q = y.ToOklch();
        if (p.C < 1e-4f || x.a <= 0.0f) p.h = q.h;
        if (q.C < 1e-4f || y.a <= 0.0f) q.h = p.h;
        return Color::FromOklch(mix(p.L, q.L), mix(p.C, q.C), LerpHueDeg(p.h, q.h, t), a);
    }
    case ColorSpace::HSV: {
        HSV p = x.ToHSV(), q = y.ToHSV();
        if (p.s < 1e-4f || x.a <= 0.0f) p.h = q.h;
        if (q.s < 1e-4f || y.a <= 0.0f) q.h = p.h;
        return Color::FromHSV(LerpHueDeg(p.h, q.h, t), mix(p.s, q.s), mix(p.v, q.v), a);
    }
    case ColorSpace::HSL: {
        HSL p = x.ToHSL(), q = y.ToHSL();
        if (p.s < 1e-4f || x.a <= 0.0f) p.h = q.h;
        if (q.s < 1e-4f || y.a <= 0.0f) q.h = p.h;
        return Color::FromHSL(LerpHueDeg(p.h, q.h, t), mix(p.s, q.s), mix(p.l, q.l), a);
    }
    }
    return {mix(x.r, y.r), mix(x.g, y.g), mix(x.b, y.b), a};
}

u64 HashGradient(const GradientData& g) {
    u64 h = 1469598103934665603ull;
    auto add = [&](const void* data, size_t n) {
        const u8* b = static_cast<const u8*>(data);
        for (size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
    };
    add(&g.stopCount, sizeof(g.stopCount));
    add(&g.interpolation, sizeof(g.interpolation));
    for (int i = 0; i < g.stopCount; ++i) {
        add(&g.stops[i].offset, sizeof(float));
        add(&g.stops[i].color, sizeof(Color));
    }
    return h;
}

bool SameGradientStops(const GradientData& a, const GradientData& b) {
    if (a.stopCount != b.stopCount || a.interpolation != b.interpolation) return false;
    for (int i = 0; i < a.stopCount; ++i)
        if (a.stops[i].offset != b.stops[i].offset || !(a.stops[i].color == b.stops[i].color)) return false;
    return true;
}

// A Renderer's GPU copy of one ideX::Texture.
struct TextureCopy {
    TexturePtr gpu;
    u64 version = 0;  // Texture::Version() it was made from
};
using TextureCopies = std::unordered_map<u64, TextureCopy>;

// The copies of every live Renderer, so a destroyed Texture frees its GPU copies everywhere. Never
// destroyed: Textures may outlive static destruction order.
std::vector<TextureCopies*>& LiveTextureCopies() {
    static auto* list = new std::vector<TextureCopies*>();
    return *list;
}

} // namespace

void Renderer::RasterizeGradient(const GradientData& g, u32 out[256]) {
    int n = std::clamp(int(g.stopCount), 0, kMaxGradientStops);
    if (n == 0) {
        std::memset(out, 0, sizeof(u32) * kLutSize);
        return;
    }
    for (int i = 0; i < kLutSize; ++i) {
        float t = float(i) / float(kLutSize - 1);
        Color c;
        if (t <= g.stops[0].offset) {
            c = g.stops[0].color;
        } else if (t >= g.stops[n - 1].offset) {
            c = g.stops[n - 1].color;
        } else {
            int k = 0;
            while (k + 1 < n - 1 && g.stops[k + 1].offset <= t) ++k;
            const GradientStop& s0 = g.stops[k];
            const GradientStop& s1 = g.stops[k + 1];
            float span = s1.offset - s0.offset;
            float lt = span > 1e-6f ? Saturate((t - s0.offset) / span) : 1.0f;
            c = MixPremultiplied(s0.color, s1.color, lt, g.interpolation);
        }
        out[i] = c.Clamped().PackRGBA();
    }
}

// ===========================================================================
// Impl
// ===========================================================================
struct Renderer::Impl {
    IRenderBackend& backend;
    TexturePtr atlas;
    TexturePtr lut;

    // Gradient LUT cache.
    std::vector<u32> lutPixels = std::vector<u32>(size_t(kLutSize) * kLutSize, 0u);
    std::array<GradientData, kLutSize> rowData{};
    std::array<u64, kLutSize> rowHash{};
    std::array<u64, kLutSize> rowLastUsed{};  // frame number, 0 = free
    std::unordered_map<u64, int> hashToRow;
    std::array<bool, kLutSize> dirtyRows{};
    u64 frame = 0;
    u32 rowsThisFrame = 0;
    bool wantsRedraw = false;
    u64 atlasVersion = 0;  // FontSystem::Version() of the last atlas upload

    TextureCopies textureCopies;  // GPU copies of CPU textures (ideX::Texture), by Texture::Id()
    u32 texturesUploaded = 0;  // this frame

    // Merged frame data.
    std::vector<DrawVertex> vertices;
    std::vector<u32> indices;
    std::vector<GpuPrim> prims;
    std::vector<DrawCmd> cmds;
    std::vector<u32> layerStack;  // indices of open PushLayer commands
    Stats stats;

    explicit Impl(IRenderBackend& b) : backend(b) { LiveTextureCopies().push_back(&textureCopies); }
    ~Impl() { std::erase(LiveTextureCopies(), &textureCopies); }

    // This renderer's GPU copy of a CPU texture: uploaded on first use and again after Texture::SetImage().
    // nullptr when the backend could not create it.
    ITexture* ResolveTexture(const Texture& t) {
        TextureCopy& copy = textureCopies[t.Id()];
        if (!copy.gpu || copy.version != t.Version()) {
            const ImageData& img = t.Image();
            TextureDesc d;
            d.width = img.width;
            d.height = img.height;
            d.format = TextureFormat::RGBA8;
            d.keepCpuCopy = false;  // the Texture has the pixels; InvalidateDeviceObjects() drops this copy
            copy.gpu = backend.CreateTexture(d, img.pixels.data(), u32(img.width) * 4u);
            copy.version = t.Version();
            ++texturesUploaded;
        }
        return copy.gpu.get();
    }

    // Swaps CPU textures in the frame's draw commands for this renderer's GPU copies (the commands are
    // copied into `cmds` first when they still point into a DrawList). Commands whose texture could not be
    // created draw nothing.
    void ResolveTextures(RenderFrame& out) {
        bool any = false;
        for (u32 i = 0; i < out.cmdCount && !any; ++i)
            any = out.cmds[i].type == DrawCmdType::Draw && out.cmds[i].texture && out.cmds[i].texture->AsTexture();
        if (!any) return;
        if (out.cmds != cmds.data()) {
            cmds.assign(out.cmds, out.cmds + out.cmdCount);
            out.cmds = cmds.data();
        }
        for (DrawCmd& c : cmds) {
            if (c.type != DrawCmdType::Draw || !c.texture) continue;
            if (const Texture* t = c.texture->AsTexture()) {
                c.texture = ResolveTexture(*t);
                if (!c.texture) c.indexCount = 0;
            }
        }
    }

    int AcquireRow(const GradientData& g) {
        u64 h = HashGradient(g);
        auto it = hashToRow.find(h);
        if (it != hashToRow.end() && SameGradientStops(rowData[size_t(it->second)], g)) {
            int row = it->second;
            if (rowLastUsed[size_t(row)] != frame) ++rowsThisFrame;
            rowLastUsed[size_t(row)] = frame;
            return row;
        }
        // Least recently used row that this frame does not reference yet.
        int best = -1;
        u64 bestUse = ~0ull;
        for (int r = 0; r < kLutSize; ++r) {
            u64 use = rowLastUsed[size_t(r)];
            if (use == frame) continue;
            if (use < bestUse) {
                bestUse = use;
                best = r;
                if (use == 0) break;
            }
        }
        if (best < 0) return -1;  // never overwrite a row still referenced by this frame
        if (rowLastUsed[size_t(best)] != 0) {
            auto old = hashToRow.find(rowHash[size_t(best)]);
            if (old != hashToRow.end() && old->second == best) hashToRow.erase(old);
        }
        rowData[size_t(best)] = g;
        rowHash[size_t(best)] = h;
        if (rowLastUsed[size_t(best)] != frame) ++rowsThisFrame;
        rowLastUsed[size_t(best)] = frame;
        hashToRow[h] = best;
        RasterizeGradient(g, &lutPixels[size_t(best) * kLutSize]);
        dirtyRows[size_t(best)] = true;
        ++stats.lutRowsChanged;
        return best;
    }

    void EnsureTextures() {
        // The glyph atlas is shared by all renderers; each one uploads the bands changed since its last
        // upload (and recreates its texture when the atlas grew), so every device sees every glyph.
        FontSystem& fs = FontSystem::Get();
        const int size = fs.AtlasSize();
        if (!atlas || atlas->Width() != size) {
            TextureDesc d;
            d.width = d.height = size;
            d.format = TextureFormat::R8;
            d.dynamic = true;
            atlas = backend.CreateTexture(d, fs.Pixels(), u32(size));
            atlasVersion = fs.Version();
        } else if (atlasVersion != fs.Version()) {
            fs.ForEachDirtyBand(atlasVersion, [&](int y, int h) {
                backend.UpdateTexture(atlas.get(), 0, y, size, h, fs.Pixels() + size_t(y) * size_t(size), u32(size));
            });
            atlasVersion = fs.Version();
        }
        if (!lut) {
            TextureDesc d;
            d.width = d.height = kLutSize;
            d.format = TextureFormat::RGBA8;
            d.dynamic = true;
            lut = backend.CreateTexture(d, lutPixels.data(), u32(kLutSize * 4));
        }
    }

    void UploadLut() {
        if (!stats.lutRowsChanged) return;
        // A row costs 1 KiB plus any backend conversion. Merge nearby changes and
        // split across large gaps only, bounding the number of driver calls.
        constexpr int maxGap = 31;
        auto upload = [&](int first, int last) {
            if (!lut) return;
            backend.UpdateTexture(lut.get(), 0, first, kLutSize, last - first + 1,
                                  &lutPixels[size_t(first) * kLutSize], u32(kLutSize * 4));
            stats.lutRowsUploaded += u32(last - first + 1);
            ++stats.lutUploadCalls;
        };
        int first = -1, last = -1;
        for (int i = 0; i < kLutSize; ++i) {
            if (!dirtyRows[size_t(i)]) continue;
            dirtyRows[size_t(i)] = false;
            if (first < 0 || i - last - 1 > maxGap) {
                if (first >= 0) upload(first, last);
                first = i;
            }
            last = i;
        }
        if (first >= 0) upload(first, last);
    }

    void AppendCmd(const DrawCmd& c) {
        if (c.type == DrawCmdType::Draw) {
            if (c.indexCount == 0) return;
            if (!cmds.empty()) {
                DrawCmd& last = cmds.back();
                if (last.type == DrawCmdType::Draw && last.texture == c.texture &&
                    last.indexOffset + last.indexCount == c.indexOffset) {
                    last.indexCount += c.indexCount;
                    return;
                }
            }
        } else if (c.type == DrawCmdType::PushLayer) {
            layerStack.push_back(u32(cmds.size()));
        } else if (c.type == DrawCmdType::PopLayer) {
            if (layerStack.empty()) return;  // unmatched pop
            layerStack.pop_back();
        }
        cmds.push_back(c);
    }

    void CloseLayers() {
        while (!layerStack.empty()) {
            DrawCmd pop = cmds[layerStack.back()];
            pop.type = DrawCmdType::PopLayer;
            layerStack.pop_back();
            cmds.push_back(pop);
        }
    }

    void Merge(const DrawList& dl) {
        u32 vOff = u32(vertices.size()), iOff = u32(indices.size()), pOff = u32(prims.size());
        for (DrawVertex v : dl.Vertices()) {
            v.prim += pOff;
            vertices.push_back(v);
        }
        for (u32 i : dl.Indices()) indices.push_back(i + vOff);
        const auto& gradients = dl.Gradients();
        for (GpuPrim g : dl.Prims()) {
            if (g.info[1] != u32(PaintType::Solid)) {
                if (g.info[2] < gradients.size()) {
                    const auto& gradient = gradients[g.info[2]];
                    const int row = AcquireRow(gradient);
                    if (row >= 0) {
                        g.info[2] = u32(row);
                        g.paintY[3] = (float(row) + 0.5f) / float(kLutSize);
                    } else {
                        ++stats.gradientFallbacks;
                        g.info[1] = u32(PaintType::Solid);
                        g.info[2] = 0;
                        const Color& c = gradient.stops[0].color;
                        g.color[0] *= c.r;
                        g.color[1] *= c.g;
                        g.color[2] *= c.b;
                        g.color[3] *= c.a;
                    }
                } else {
                    g.info[1] = u32(PaintType::Solid);
                }
            }
            prims.push_back(g);
        }
        size_t depthBefore = layerStack.size();
        for (DrawCmd c : dl.Cmds()) {
            c.indexOffset += iOff;
            AppendCmd(c);
        }
        // Layers left open by a list are closed at its end.
        while (layerStack.size() > depthBefore) {
            DrawCmd pop = cmds[layerStack.back()];
            pop.type = DrawCmdType::PopLayer;
            layerStack.pop_back();
            cmds.push_back(pop);
        }
    }
};

// ===========================================================================
// Renderer
// ===========================================================================
Renderer::Renderer(IRenderBackend& backend) : impl_(std::make_unique<Impl>(backend)) {}

Renderer::~Renderer() = default;

IRenderBackend& Renderer::Backend() const { return impl_->backend; }
ITexture* Renderer::FontAtlas() const { return impl_->atlas.get(); }
ITexture* Renderer::GradientLut() const { return impl_->lut.get(); }
const Renderer::Stats& Renderer::LastStats() const { return impl_->stats; }
bool Renderer::WantsRedraw() const { return impl_->wantsRedraw; }

void Renderer::InvalidateDeviceObjects() {
    impl_->atlas.reset();
    impl_->lut.reset();
    impl_->textureCopies.clear();
}

void Renderer::Render(const DrawList& list, int targetWidth, int targetHeight, float pixelScale,
                      std::optional<Color> clear) {
    const DrawList* lists[1] = {&list};
    Render(std::span<const DrawList* const>(lists), targetWidth, targetHeight, pixelScale, clear);
}

void Renderer::Render(std::span<const DrawList* const> lists, int targetWidth, int targetHeight, float pixelScale,
                      std::optional<Color> clear) {
    Impl& im = *impl_;
    ++im.frame;
    im.stats = {};
    im.rowsThisFrame = 0;
    im.EnsureTextures();

    RenderFrame frame;
    const DrawList* single = nullptr;
    int nonEmpty = 0;
    for (const DrawList* dl : lists) {
        if (dl && !dl->Empty()) {
            ++nonEmpty;
            single = dl;
        }
    }
    bool direct = false;
    if (nonEmpty == 1 && single->Gradients().empty()) {
        // One list without gradients: hand its buffers to the backend as they are (if layers balance).
        int depth = 0;
        bool balanced = true;
        for (const DrawCmd& c : single->Cmds()) {
            if (c.type == DrawCmdType::PushLayer) ++depth;
            else if (c.type == DrawCmdType::PopLayer && --depth < 0) balanced = false;
        }
        direct = balanced && depth == 0;
    }

    if (direct) {
        frame.vertices = single->Vertices().data();
        frame.vertexCount = u32(single->Vertices().size());
        frame.indices = single->Indices().data();
        frame.indexCount = u32(single->Indices().size());
        frame.prims = single->Prims().data();
        frame.primCount = u32(single->Prims().size());
        frame.cmds = single->Cmds().data();
        frame.cmdCount = u32(single->Cmds().size());
    } else {
        im.vertices.clear();
        im.indices.clear();
        im.prims.clear();
        im.cmds.clear();
        im.layerStack.clear();
        for (const DrawList* dl : lists)
            if (dl && !dl->Empty()) im.Merge(*dl);
        im.CloseLayers();
        frame.vertices = im.vertices.data();
        frame.vertexCount = u32(im.vertices.size());
        frame.indices = im.indices.data();
        frame.indexCount = u32(im.indices.size());
        frame.prims = im.prims.data();
        frame.primCount = u32(im.prims.size());
        frame.cmds = im.cmds.data();
        frame.cmdCount = u32(im.cmds.size());
    }
    im.UploadLut();
    im.texturesUploaded = 0;
    im.ResolveTextures(frame);

    frame.fontAtlas = im.atlas.get();
    frame.gradientLut = im.lut.get();
    frame.targetWidth = targetWidth;
    frame.targetHeight = targetHeight;
    frame.pixelScale = pixelScale > 0.0f ? pixelScale : 1.0f;
    frame.clear = clear.has_value();
    frame.clearColor = clear.value_or(Colors::Transparent);

    Stats& st = im.stats;
    st.vertices = frame.vertexCount;
    st.indices = frame.indexCount;
    st.prims = frame.primCount;
    st.cmds = frame.cmdCount;
    for (u32 i = 0; i < frame.cmdCount; ++i)
        if (frame.cmds[i].type == DrawCmdType::Draw) ++st.drawCalls;
    st.gradients = im.rowsThisFrame;
    st.texturesUploaded = im.texturesUploaded;
    st.textureCopies = u32(im.textureCopies.size());

    im.backend.Execute(frame);

    // Glyphs that did not fit into the atlas while recording this frame were dropped: ask for another
    // frame (the atlas grows in NewFrame()) and start a new LRU frame for glyph eviction.
    im.wantsRedraw = FontSystem::Get().Full();
    FontSystem::Get().NewFrame();
}

void ReleaseTextureCopies(u64 textureId) {
    for (TextureCopies* copies : LiveTextureCopies()) copies->erase(textureId);
}

} // namespace ideX
