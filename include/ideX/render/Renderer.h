#pragma once

#include "DrawList.h"
#include "RenderBackend.h"

#include <memory>
#include <optional>
#include <span>

namespace ideX {

// ===========================================================================
// Renderer: turns recorded DrawLists into one RenderFrame and hands it to a
// backend. Owns the GPU copies of the shared font atlas and the gradient LUT
// (256 rows, one per distinct gradient, LRU-evicted) and of the ideX::Textures it draws
// (uploaded on first use, freed with the Texture).
//
//     Renderer renderer(backend);
//     const DrawList* lists[] = {&background, &ui, &overlay};
//     renderer.Render(lists, width, height, dpiScale, Colors::Black);
//
// All buffers are reused between frames. Any number of Renderers (windows, devices) can
// coexist: each uploads the parts of the shared glyph atlas it has not seen yet.
//
// Threading: Renderers, DrawLists and fonts are used from one thread (not thread-safe).
// ===========================================================================
class Renderer {
public:
    struct Stats {
        u32 vertices = 0;
        u32 indices = 0;
        u32 prims = 0;
        u32 cmds = 0;
        u32 drawCalls = 0;
        u32 gradients = 0;  // LUT rows referenced this frame
        u32 gradientFallbacks = 0;  // overflow primitives rendered with their first stop
        u32 lutRowsChanged = 0;
        u32 lutRowsUploaded = 0;
        u32 lutUploadCalls = 0;
        u32 texturesUploaded = 0;  // ideX::Texture copies created / refreshed this frame
        u32 textureCopies = 0;     // ideX::Texture copies this renderer holds
    };

    explicit Renderer(IRenderBackend& backend);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // Draws the lists in order (later lists on top) into the backend's current target.
    // `targetWidth/Height` are device pixels, `pixelScale` the DIP -> device pixel scale.
    void Render(std::span<const DrawList* const> lists, int targetWidth, int targetHeight, float pixelScale,
                std::optional<Color> clear = {});
    void Render(const DrawList& list, int targetWidth, int targetHeight, float pixelScale,
                std::optional<Color> clear = {});

    IRenderBackend& Backend() const;
    ITexture* FontAtlas() const;
    ITexture* GradientLut() const;
    const Stats& LastStats() const;
    // True when the last frame dropped glyphs because they did not fit into the font atlas (it grows
    // after the frame): render once more so the text appears. Integration (ideX::Render) folds this
    // into FrameIO::needsRedraw already; standalone hosts that render on demand should check it.
    bool WantsRedraw() const;

    // Device loss: drops the GPU textures (font atlas, gradient LUT, copies of ideX::Textures). The next
    // Render() creates them again and uploads their full contents. Call it together with the backend's own
    // invalidation.
    void InvalidateDeviceObjects();

    // Gradient row as stored in the LUT (256 RGBA8 texels, straight alpha). Exposed for tests / tools.
    static void RasterizeGradient(const GradientData& gradient, u32 out[256]);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ideX
