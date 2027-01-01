#pragma once

#include "Paint.h"

#include <memory>

namespace ideX {

// ===========================================================================
// GPU-facing data produced by DrawList / Renderer and consumed by backends.
// Every backend (DX11 and DX12 now; Vulkan, OpenGL, Metal later) implements
// IRenderBackend and executes a RenderFrame with its own shaders. Where a frame goes (render target,
// and for explicit APIs the command list and frame pacing) is set through the backend's own API.
// ===========================================================================

enum class TextureFormat : u8 { R8, RGBA8 };

struct TextureDesc {
    int width = 0;
    int height = 0;
    TextureFormat format = TextureFormat::RGBA8;
    bool dynamic = false;  // updated frequently (font atlas)
    // Static textures: the backend keeps a CPU copy and restores the texture by itself after a device
    // loss. false when the owner uploads it again anyway (the Renderer does that for ideX::Texture).
    bool keepCpuCopy = true;
};

class Texture;

class ITexture {
public:
    virtual ~ITexture() = default;
    virtual int Width() const = 0;
    virtual int Height() const = 0;
    virtual TextureFormat Format() const = 0;
    // Backend-native handle (ID3D11ShaderResourceView* for DX11, ID3D12Resource* for DX12).
    virtual void* NativeHandle() const = 0;
    // Backend-independent CPU texture (ideX::Texture, see Texture.h), or nullptr for a backend's own
    // texture. The Renderer swaps CPU textures for its GPU copies before a frame reaches the backend.
    virtual const Texture* AsTexture() const { return nullptr; }
};
using TexturePtr = std::shared_ptr<ITexture>;

// Shape kinds evaluated by the pixel shader.
enum class PrimType : u32 {
    Mesh = 0,       // tessellated geometry, AA via vertex alpha
    RoundRect = 1,  // SDF rounded rectangle (fill / stroke)
    Ellipse = 2,    // SDF ellipse (fill / stroke)
    Arc = 3,        // SDF ring segment with caps
    Line = 4,       // SDF segment with caps
    Shadow = 5,     // gaussian-blurred rounded rect (drop / inner)
    Glyph = 6,      // font atlas coverage
    Image = 7,      // textured rounded rect
    Backdrop = 8,   // blurred backdrop clipped to a rounded rect
    Noise = 9,      // grain noise clipped to a rounded rect
};

enum PrimFlags : u32 {
    kPrimFlagInset = 1u << 0,     // shadow: inner shadow
    kPrimFlagKnockout = 1u << 1,  // shadow: hide where the casting shape is
    kPrimFlagCapRound = 1u << 2,  // arc / line caps
    kPrimFlagCapSquare = 1u << 3,
    kPrimFlagColorNoise = 1u << 4,  // noise: RGB instead of monochrome grain
    kPrimFlagClipRounded = 1u << 5, // clip rect has rounded corners
};

#pragma pack(push, 4)
// Per-vertex data (32 bytes).
struct DrawVertex {
    Vec2 pos;    // transformed position, DIPs
    Vec2 uv;     // texture coordinates (glyph / image)
    Vec2 local;  // untransformed position relative to the primitive center (SDF + paint evaluation)
    u32 color;   // RGBA8 tint (straight alpha); carries AA fringe alpha for meshes
    u32 prim;    // index into the primitive buffer
};

// Per-primitive data (176 bytes), read by the pixel shader from a structured buffer.
struct GpuPrim {
    float shape[4];      // center.xy (user space), halfSize.xy
    float radii[4];      // corner radii tl,tr,br,bl | arc: radius, thickness, start, sweep | line: a.xy, b.xy
    float params[4];     // x: stroke width (0 = fill), y: stroke offset, z: blur sigma, w: noise amount
    float clip[4];       // clip rect in device pixels: min.xy, max.xy
    float clipParams[4]; // x: clip corner radius (px), y: shadow spread, z: noise scale, w: noise seed
    float color[4];      // paint color / tint, straight alpha
    float paintX[4];     // gradient transform row 0 (a, c, tx), w: dither strength
    float paintY[4];     // gradient transform row 1 (b, d, ty), w: gradient LUT v coordinate
    float extra[4];      // shadow: second rect center.xy, halfSize.xy
    float extraRadii[4]; // shadow: second rect corner radii
    u32 info[4];         // x: PrimType | flags << 8, y: PaintType, z: gradient index
                         // w: clip radii TL/TR/BR/BL as UNORM8 x clipParams.x, LSB first (0 = uniform)
};
#pragma pack(pop)
static_assert(sizeof(DrawVertex) == 32);
static_assert(sizeof(GpuPrim) == 176);

struct LayerDesc {
    float opacity = 1.0f;
    BlendMode blend = BlendMode::Normal;
    float blur = 0.0f;               // layer blur radius (DIPs)
    Rect bounds = Rect::Infinite();  // optional hint, user space; limits the composited area
};

enum class DrawCmdType : u8 {
    Draw,      // indexed triangles
    Backdrop,  // capture + blur the current target region (used by following Backdrop prims)
    PushLayer, // start rendering into an offscreen layer
    PopLayer,  // composite the layer onto its parent
};

struct DrawCmd {
    DrawCmdType type = DrawCmdType::Draw;
    ITexture* texture = nullptr;  // Draw: bound texture; nullptr = font atlas
    u32 indexOffset = 0;
    u32 indexCount = 0;
    Rect rect;                    // Backdrop / layer: region in device pixels
    float blurRadius = 0.0f;      // Backdrop / layer blur, device pixels
    LayerDesc layer;
};

// Everything a backend needs for one frame.
struct RenderFrame {
    const DrawVertex* vertices = nullptr;
    u32 vertexCount = 0;
    const u32* indices = nullptr;
    u32 indexCount = 0;
    const GpuPrim* prims = nullptr;
    u32 primCount = 0;
    const DrawCmd* cmds = nullptr;
    u32 cmdCount = 0;

    ITexture* fontAtlas = nullptr;
    ITexture* gradientLut = nullptr;

    int targetWidth = 0;    // device pixels
    int targetHeight = 0;
    float pixelScale = 1.0f;  // DIP -> device pixels
    bool clear = false;
    Color clearColor = Colors::Transparent;
};

class IRenderBackend {
public:
    virtual ~IRenderBackend() = default;
    virtual const char* Name() const = 0;
    // CreateTexture / UpdateTexture copy the pixels before returning. The GPU copy may happen later, but
    // before the next Execute() draws anything (DX12 records it at the start of that frame's commands).
    virtual TexturePtr CreateTexture(const TextureDesc& desc, const void* pixels, u32 rowPitch) = 0;
    virtual void UpdateTexture(ITexture* texture, int x, int y, int w, int h, const void* pixels, u32 rowPitch) = 0;
    // Executes the frame into the backend's current render target (may be called several times per frame).
    virtual void Execute(const RenderFrame& frame) = 0;
};

} // namespace ideX
