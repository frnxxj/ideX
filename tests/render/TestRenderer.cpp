#include "TestFramework.h"

#include "TestFonts.h"
#include "ideX/render/Renderer.h"
#include "ideX/render/Texture.h"
#include "render/FontSystem.h"

using namespace ideX;

namespace {

struct MockTexture : ITexture {
    TextureDesc desc;
    u32 firstTexel = 0;  // RGBA8: the first pixel it was created with
    explicit MockTexture(const TextureDesc& d) : desc(d) {}
    int Width() const override { return desc.width; }
    int Height() const override { return desc.height; }
    TextureFormat Format() const override { return desc.format; }
    void* NativeHandle() const override { return nullptr; }
};

// Records what the renderer hands to a backend.
struct MockBackend : IRenderBackend {
    struct Update {
        ITexture* texture;
        int x, y, w, h;
        u32 firstTexel;
    };
    std::vector<TexturePtr> created;
    std::vector<Update> updates;
    std::vector<DrawVertex> vertices;
    std::vector<u32> indices;
    std::vector<GpuPrim> prims;
    std::vector<DrawCmd> cmds;
    RenderFrame last;
    int executed = 0;

    const char* Name() const override { return "mock"; }
    TexturePtr CreateTexture(const TextureDesc& d, const void* pixels, u32) override {
        auto t = std::make_shared<MockTexture>(d);
        if (pixels && d.format == TextureFormat::RGBA8) t->firstTexel = *static_cast<const u32*>(pixels);
        created.push_back(t);
        return t;
    }
    void UpdateTexture(ITexture* t, int x, int y, int w, int h, const void* pixels, u32) override {
        u32 first = 0;
        if (t->Format() == TextureFormat::RGBA8) first = *static_cast<const u32*>(pixels);
        updates.push_back({t, x, y, w, h, first});
    }
    void Execute(const RenderFrame& f) override {
        ++executed;
        last = f;
        vertices.assign(f.vertices, f.vertices + f.vertexCount);
        indices.assign(f.indices, f.indices + f.indexCount);
        prims.assign(f.prims, f.prims + f.primCount);
        cmds.assign(f.cmds, f.cmds + f.cmdCount);
    }
};

u8 Channel(u32 texel, int c) { return u8(texel >> (c * 8)); }

} // namespace

TEST(GradientCapacityAndSparseUpdates) {
    MockBackend backend;
    Renderer renderer(backend);
    auto add = [](DrawList& dl, int key) {
        dl.FillRect({0, 0, 10, 10}, Paint::Horizontal(Color(float(key) / 512.0f, 0, 0), Colors::Blue));
    };
    DrawList dl;
    for (int i = 0; i < 255; ++i) add(dl, i);
    renderer.Render(dl, 10, 10, 1);
    CHECK(renderer.LastStats().gradients == 255 && renderer.LastStats().lutUploadCalls == 1);
    add(dl, 255);
    renderer.Render(dl, 10, 10, 1);
    CHECK(renderer.LastStats().gradients == 256 && renderer.LastStats().gradientFallbacks == 0);
    add(dl, 256);
    add(dl, 255);
    backend.updates.clear();
    renderer.Render(dl, 10, 10, 1);
    REQUIRE(backend.prims.size() == 258);
    CHECK(renderer.LastStats().gradientFallbacks == 1 && renderer.LastStats().lutUploadCalls == 0);
    for (const auto& u : backend.updates) CHECK(u.texture != renderer.GradientLut());
    for (u32 i = 0; i < 256; ++i) CHECK(backend.prims[i].info[2] == i);
    CHECK(backend.prims[256].info[1] == u32(PaintType::Solid));
    CHECK(backend.prims[256].info[2] == 0);
    CHECK_NEAR(backend.prims[256].color[0], 0.5f, 1e-6f);
    CHECK(backend.prims[257].info[2] == 255);

    // Touch the middle rows before inserting two new keys, evicting rows 0 and 255.
    DrawList sparse;
    for (int i = 1; i < 255; ++i) add(sparse, i);
    add(sparse, 257);
    add(sparse, 258);
    renderer.Render(sparse, 10, 10, 1);
    const auto& stats = renderer.LastStats();
    CHECK(stats.lutRowsChanged == 2 && stats.lutRowsUploaded == 2 && stats.lutUploadCalls == 2);
    CHECK(stats.gradientFallbacks == 0);
    renderer.Render(sparse, 10, 10, 1);
    CHECK(renderer.LastStats().lutRowsChanged == 0 && renderer.LastStats().lutUploadCalls == 0);
}

TEST(RendererMergesLists) {
    MockBackend backend;
    Renderer renderer(backend);
    DrawList a, b;
    a.FillRect({0, 0, 10, 10}, Colors::Red);
    b.FillRect({0, 0, 10, 10}, Paint::Vertical(Colors::Red, Colors::Blue));
    b.FillRect({20, 0, 10, 10}, Colors::Green);
    const DrawList* lists[] = {&a, nullptr, &b};
    renderer.Render(lists, 800, 600, 1.25f, Colors::Black);

    REQUIRE(backend.executed == 1);
    CHECK(backend.last.targetWidth == 800 && backend.last.targetHeight == 600);
    CHECK(backend.last.pixelScale == 1.25f);
    CHECK(backend.last.clear && backend.last.clearColor == Colors::Black);
    CHECK(backend.last.fontAtlas == renderer.FontAtlas() && backend.last.fontAtlas != nullptr);
    CHECK(backend.last.gradientLut == renderer.GradientLut() && backend.last.gradientLut != nullptr);
    CHECK(renderer.FontAtlas()->Format() == TextureFormat::R8 &&
          renderer.FontAtlas()->Width() == FontSystem::Get().AtlasSize());
    CHECK(renderer.GradientLut()->Format() == TextureFormat::RGBA8 && renderer.GradientLut()->Height() == 256);

    REQUIRE(backend.prims.size() == 3 && backend.vertices.size() == 12 && backend.indices.size() == 18);
    CHECK(backend.vertices[4].prim == 1 && backend.vertices[8].prim == 2);
    CHECK(backend.indices[6] == 4);  // second list's indices are offset by its vertex base
    for (u32 i : backend.indices) CHECK(i < backend.vertices.size());
    REQUIRE(backend.cmds.size() == 1);  // contiguous untextured draws merge across lists
    CHECK(backend.cmds[0].indexCount == 18);
    CHECK(renderer.LastStats().drawCalls == 1);

    const GpuPrim& g = backend.prims[1];
    u32 row = g.info[2];
    CHECK(row < 256);
    CHECK_NEAR(g.paintY[3], (float(row) + 0.5f) / 256.0f, 1e-6f);
    CHECK(renderer.LastStats().gradients == 1);
    // The LUT row was uploaded: first texel = red.
    bool uploaded = false;
    for (const auto& u : backend.updates)
        if (u.texture == renderer.GradientLut() && u.y <= int(row) && int(row) < u.y + u.h) uploaded = true;
    CHECK(uploaded);

    // Same gradient next frame: cache hit, no LUT upload.
    size_t updatesBefore = backend.updates.size();
    renderer.Render(lists, 800, 600, 1.25f);
    CHECK(backend.prims[1].info[2] == row);
    CHECK(!backend.last.clear);
    for (size_t i = updatesBefore; i < backend.updates.size(); ++i) CHECK(backend.updates[i].texture != renderer.GradientLut());
}

TEST(RendererSingleListAndLayers) {
    MockBackend backend;
    Renderer renderer(backend);
    DrawList dl;
    dl.FillRect({0, 0, 10, 10}, Colors::Red);
    renderer.Render(dl, 100, 100, 1.0f);
    CHECK(backend.last.vertices == dl.Vertices().data());  // direct path, no copy

    // Unbalanced layers are closed at the end of their list; stray pops are dropped.
    DrawList open, stray;
    open.PushLayer({0.5f});
    open.FillRect({0, 0, 10, 10}, Colors::Red);
    stray.PopLayer();  // ignored by the DrawList itself
    stray.FillRect({0, 0, 10, 10}, Colors::Red);
    const DrawList* lists[] = {&open, &stray};
    renderer.Render(lists, 100, 100, 1.0f);
    REQUIRE(backend.cmds.size() == 4);
    CHECK(backend.cmds[0].type == DrawCmdType::PushLayer);
    CHECK(backend.cmds[1].type == DrawCmdType::Draw);
    CHECK(backend.cmds[2].type == DrawCmdType::PopLayer && backend.cmds[2].layer.opacity == 0.5f);
    CHECK(backend.cmds[3].type == DrawCmdType::Draw && backend.cmds[3].indexOffset == 6);

    // Empty input still executes (clears the target).
    renderer.Render(std::span<const DrawList* const>(), 100, 100, 1.0f, Colors::White);
    CHECK(backend.last.cmdCount == 0 && backend.last.clear);
}

TEST(RendererGradientLut) {
    u32 row[256];
    GradientData g;
    g.stopCount = 2;
    g.stops[0] = {0.0f, Colors::Black};
    g.stops[1] = {1.0f, Colors::White};
    Renderer::RasterizeGradient(g, row);
    CHECK(Channel(row[0], 0) == 0 && Channel(row[255], 0) == 255 && Channel(row[255], 3) == 255);
    CHECK(std::abs(int(Channel(row[128], 0)) - 128) <= 1);

    // Premultiplied interpolation: fading to transparent keeps the hue instead of darkening.
    g.stops[0] = {0.0f, Color(1, 0, 0, 1)};
    g.stops[1] = {1.0f, Color(0, 0, 1, 0)};
    for (ColorSpace s : {ColorSpace::sRGB, ColorSpace::LinearRGB, ColorSpace::Oklab, ColorSpace::Oklch, ColorSpace::HSV,
                         ColorSpace::HSL}) {
        g.interpolation = s;
        Renderer::RasterizeGradient(g, row);
        CHECK(Channel(row[128], 0) >= 250);
        CHECK(Channel(row[128], 2) <= 5);
        CHECK(std::abs(int(Channel(row[128], 3)) - 127) <= 1);
    }

    // Stops inside 0..1 clamp outside, hard edges with equal offsets.
    g.interpolation = ColorSpace::sRGB;
    g.stopCount = 3;
    g.stops[0] = {0.25f, Colors::Red};
    g.stops[1] = {0.5f, Colors::Blue};
    g.stops[2] = {0.5f, Colors::Green};
    Renderer::RasterizeGradient(g, row);
    CHECK(row[0] == Colors::Red.PackRGBA());
    CHECK(row[63] == Colors::Red.PackRGBA());
    CHECK(row[200] == Colors::Green.PackRGBA());

    // Oklab midpoint differs from plain sRGB.
    g.stopCount = 2;
    g.stops[0] = {0.0f, Colors::Blue};
    g.stops[1] = {1.0f, Colors::Yellow};
    Renderer::RasterizeGradient(g, row);
    u32 srgbMid = row[128];
    g.interpolation = ColorSpace::Oklab;
    Renderer::RasterizeGradient(g, row);
    CHECK(row[128] != srgbMid);
}

TEST(RendererLutEviction) {
    MockBackend backend;
    Renderer renderer(backend);
    DrawList dl;
    auto gradient = [](int i) {
        return Paint::Linear({0, 0}, {1, 0}, Color(float(i % 256) / 255.0f, float(i / 256) / 255.0f, 0), Colors::White);
    };
    // 300 distinct gradients over several frames: rows are recycled, the most recent stay cached.
    for (int frame = 0; frame < 6; ++frame) {
        dl.Reset();
        for (int i = 0; i < 50; ++i) dl.FillRect({0, 0, 10, 10}, gradient(frame * 50 + i));
        renderer.Render(dl, 10, 10, 1.0f);
        CHECK(renderer.LastStats().gradients == 50);
        for (const GpuPrim& g : backend.prims) CHECK(g.info[2] < 256);
    }
    dl.Reset();
    dl.FillRect({0, 0, 10, 10}, gradient(299));
    renderer.Render(dl, 10, 10, 1.0f);
    u32 recentRow = backend.prims[0].info[2];
    size_t updates = backend.updates.size();
    renderer.Render(dl, 10, 10, 1.0f);
    CHECK(backend.prims[0].info[2] == recentRow);
    CHECK(backend.updates.size() == updates);

    // More gradients than rows in a single frame still yields valid rows.
    dl.Reset();
    for (int i = 0; i < 300; ++i) dl.FillRect({0, 0, 10, 10}, gradient(1000 + i));
    renderer.Render(dl, 10, 10, 1.0f);
    for (const GpuPrim& g : backend.prims) CHECK(g.info[2] < 256);
}

TEST(RendererUploadsAtlas) {
    const FontPtr& font = TestFont();
    if (!font) return;
    MockBackend backend;
    Renderer renderer(backend);
    DrawList dl;
    renderer.Render(dl, 10, 10, 1.0f);  // creates the atlas
    dl.Text(font, 31.0f, {0, 0}, "Upload me ЮЯ", Colors::White);
    size_t before = backend.updates.size();
    renderer.Render(dl, 10, 10, 1.0f);
    bool atlasUpdated = false;
    for (size_t i = before; i < backend.updates.size(); ++i)
        if (backend.updates[i].texture == renderer.FontAtlas() && backend.updates[i].w > 0) atlasUpdated = true;
    CHECK(atlasUpdated);
    CHECK(!renderer.WantsRedraw());
    CHECK(backend.cmds.size() == 1 && backend.cmds[0].texture == nullptr);
}

// Issue #11: the glyph atlas is shared; every renderer (window / device) uploads what it has not seen.
TEST(RendererAtlasUploadsPerRenderer) {
    const FontPtr& font = TestFont();
    if (!font) return;
    MockBackend backendA, backendB;
    Renderer a(backendA), b(backendB);
    DrawList dl;
    a.Render(dl, 10, 10, 1.0f);
    b.Render(dl, 10, 10, 1.0f);  // both atlases created from the current pixels
    REQUIRE(a.FontAtlas() && b.FontAtlas());

    auto uploadedRows = [](const MockBackend& be, const Renderer& r, size_t from, int y0, int y1) {
        for (size_t i = from; i < be.updates.size(); ++i) {
            const MockBackend::Update& u = be.updates[i];
            if (u.texture == r.FontAtlas() && u.y <= y0 && y1 <= u.y + u.h && u.x == 0 &&
                u.w == FontSystem::Get().AtlasSize())
                return true;
        }
        return false;
    };
    // New glyphs recorded once, rendered by A and then by B: both upload the rows.
    dl.Text(font, 43.0f, {0, 0}, "Twice ŽŠ", Colors::White);
    const AtlasGlyph* g = FontSystem::Get().GetGlyph(*font->GetImpl(), font->FindGlyph(0x17D).index, 43.0f, 0);
    REQUIRE(g != nullptr);
    const int size = FontSystem::Get().AtlasSize();
    const int gy0 = int(g->v0 * float(size) + 0.5f), gy1 = gy0 + g->height;
    size_t fromA = backendA.updates.size(), fromB = backendB.updates.size();
    a.Render(dl, 10, 10, 1.0f);
    CHECK(uploadedRows(backendA, a, fromA, gy0, gy1));
    b.Render(dl, 10, 10, 1.0f);
    CHECK(uploadedRows(backendB, b, fromB, gy0, gy1));
    // Nothing new: no uploads.
    fromA = backendA.updates.size();
    fromB = backendB.updates.size();
    a.Render(dl, 10, 10, 1.0f);
    b.Render(dl, 10, 10, 1.0f);
    for (size_t i = fromA; i < backendA.updates.size(); ++i) CHECK(backendA.updates[i].texture != a.FontAtlas());
    for (size_t i = fromB; i < backendB.updates.size(); ++i) CHECK(backendB.updates[i].texture != b.FontAtlas());
    // A renderer created later starts from the full atlas.
    MockBackend backendC;
    Renderer c(backendC);
    c.Render(dl, 10, 10, 1.0f);
    REQUIRE(c.FontAtlas() != nullptr);
    CHECK(c.FontAtlas()->Width() == FontSystem::Get().AtlasSize());
}

TEST(RendererUploadsCpuTextures) {
    const u32 red = 0xFF0000FFu, blue = 0xFFFF0000u;  // RGBA8 in memory order: r first
    const u32 pixels[4] = {red, red, red, red};
    auto tex = Texture::FromPixels(2, 2, pixels);
    REQUIRE(tex != nullptr);
    CHECK(tex->Width() == 2 && tex->Height() == 2 && tex->AsTexture() == tex.get());

    MockBackend backend;
    Renderer renderer(backend);
    DrawList dl;
    dl.FillRect({0, 0, 4, 4}, Colors::Red);
    dl.Image(tex.get(), {10, 10, 20, 20});
    renderer.Render(dl, 100, 100, 1.0f);

    // One GPU copy, made without a backend CPU copy (the Texture keeps the pixels), drawn in its place.
    MockTexture* copy = nullptr;
    for (const TexturePtr& t : backend.created) {
        auto* m = static_cast<MockTexture*>(t.get());
        if (m->desc.width == 2 && m->desc.height == 2) copy = m;
    }
    REQUIRE(copy != nullptr);
    CHECK(!copy->desc.keepCpuCopy && !copy->desc.dynamic && copy->desc.format == TextureFormat::RGBA8);
    CHECK(copy->firstTexel == red);
    bool drawn = false;
    for (const DrawCmd& c : backend.cmds) {
        CHECK(c.texture == nullptr || c.texture->AsTexture() == nullptr);  // no CPU texture reaches the backend
        drawn |= c.texture == copy;
    }
    CHECK(drawn);
    CHECK(renderer.LastStats().texturesUploaded == 1 && renderer.LastStats().textureCopies == 1);
    bool listUntouched = false;  // the DrawList itself still refers to the Texture
    for (const DrawCmd& c : dl.Cmds()) listUntouched |= c.texture == tex.get();
    CHECK(listUntouched);

    // Next frame: cached. SetImage: uploaded again with the new pixels.
    const size_t createdBefore = backend.created.size();
    renderer.Render(dl, 100, 100, 1.0f);
    CHECK(backend.created.size() == createdBefore && renderer.LastStats().texturesUploaded == 0);
    const u32 bluePixels[4] = {blue, blue, blue, blue};
    tex->SetImage(ImageData::FromPixels(2, 2, bluePixels));
    renderer.Render(dl, 100, 100, 1.0f);
    REQUIRE(backend.created.size() == createdBefore + 1);
    CHECK(static_cast<MockTexture*>(backend.created.back().get())->firstTexel == blue);

    // Device loss: the copies are dropped and made again from the Texture.
    renderer.InvalidateDeviceObjects();
    renderer.Render(dl, 100, 100, 1.0f);
    CHECK(renderer.LastStats().texturesUploaded == 1);

    // A second renderer makes its own copy; destroying the Texture frees the copies of both.
    MockBackend backend2;
    Renderer renderer2(backend2);
    renderer2.Render(dl, 100, 100, 1.0f);
    CHECK(renderer2.LastStats().textureCopies == 1);
    tex.reset();
    DrawList plain;
    plain.FillRect({0, 0, 4, 4}, Colors::Red);
    renderer.Render(plain, 100, 100, 1.0f);
    renderer2.Render(plain, 100, 100, 1.0f);
    CHECK(renderer.LastStats().textureCopies == 0 && renderer2.LastStats().textureCopies == 0);
}

TEST(TextureRejectsEmptyImages) {
    CHECK(Texture::FromPixels(0, 4, nullptr) == nullptr);
    CHECK(Texture::FromImage(ImageData{}) == nullptr);
    const u32 px = 0xFFFFFFFFu;
    auto a = Texture::FromPixels(1, 1, &px);
    auto b = Texture::FromPixels(1, 1, &px);
    REQUIRE(a && b);
    CHECK(a->Id() != b->Id());
    const u64 v = a->Version();
    a->SetImage(ImageData{});  // ignored
    CHECK(a->Version() == v && a->Width() == 1);
}
