#include "ideX/backends/dx11/DX11Backend.h"

#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <vector>

namespace ideX::dx11 {

namespace {
// Generated from shaders/*.hlsl by cmake/DX11Shaders.cmake and committed (the drop-in build needs no tools):
#include "shaders/dx11_shaders_bytecode.inl"  // kShaderCode_<file>_<entry point>: fxc output
#include "shaders/dx11_shaders.inl"           // kShader_<file>: HLSL text (BackendOptions::debugShaders)

using Microsoft::WRL::ComPtr;

constexpr int kMaxBlurLevels = 8;
constexpr int kPoolGranularity = 64;  // pooled textures grow in steps to avoid churn during resizes
constexpr u32 kTextureStraightAlpha = 1;

void Log(const char* fmt, ...) {
    char buf[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    OutputDebugStringA(buf);
}

int RoundUp(int v, int step) { return (v + step - 1) / step * step; }

// --- Constant buffer layouts (must match the HLSL cbuffers) ------------------
struct FrameConstants {
    float invTarget[2];
    float pixelScale;
    u32 textureFlags;  // kTextureStraightAlpha: the bound image texture is a straight-alpha host view
    float backdropOrigin[2];
    float backdropInvSize[2];
    float backdropUvMin[2];
    float backdropUvMax[2];
    float targetOrigin[2];  // device px of the current target's texel (0, 0) (layers are region-sized)
    float pad0[2];
};
static_assert(sizeof(FrameConstants) == 64);

struct BlurConstants {
    float uvScale[2];
    float uvOffset[2];
    float texel[2];
    float offset;
    float pad0;
    float uvMin[2];
    float uvMax[2];
};
static_assert(sizeof(BlurConstants) == 48);

struct CompositeConstants {
    float rect[4];
    float invTarget[2];
    float srcOrigin[2];
    float srcInvSize[2];
    float dstOrigin[2];
    float dstInvSize[2];
    float opacity;
    u32 blendMode;
    float srcUvMin[2];
    float srcUvMax[2];
};
static_assert(sizeof(CompositeConstants) == 80);

// --- Integer device-pixel rectangles ----------------------------------------------
struct RectI {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    int W() const { return x1 - x0; }
    int H() const { return y1 - y0; }
    bool Empty() const { return x1 <= x0 || y1 <= y0; }
};

// Device-px float rect -> pixel-aligned rect grown by `margin`, clamped to [0, w] x [0, h].
// An empty input rect means "everything".
RectI ToRectI(const Rect& r, float margin, int w, int h) {
    if (r.IsEmpty()) return {0, 0, w, h};
    RectI o;
    o.x0 = (int)std::clamp(std::floor(r.x - margin), 0.0f, (float)w);
    o.y0 = (int)std::clamp(std::floor(r.y - margin), 0.0f, (float)h);
    o.x1 = (int)std::clamp(std::ceil(r.x + r.w + margin), 0.0f, (float)w);
    o.y1 = (int)std::clamp(std::ceil(r.y + r.h + margin), 0.0f, (float)h);
    return o;
}

bool SameLayer(const LayerDesc& a, const LayerDesc& b) {
    return a.opacity == b.opacity && a.blend == b.blend && a.blur == b.blur && a.bounds == b.bounds;
}

// --- Formats ----------------------------------------------------------------------
DXGI_FORMAT TypelessOf(DXGI_FORMAT f) {
    switch (f) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_R8G8B8A8_UINT: case DXGI_FORMAT_R8G8B8A8_SNORM: case DXGI_FORMAT_R8G8B8A8_SINT:
        return DXGI_FORMAT_R8G8B8A8_TYPELESS;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        return DXGI_FORMAT_B8G8R8A8_TYPELESS;
    case DXGI_FORMAT_B8G8R8X8_TYPELESS: case DXGI_FORMAT_B8G8R8X8_UNORM: case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        return DXGI_FORMAT_B8G8R8X8_TYPELESS;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: case DXGI_FORMAT_R10G10B10A2_UNORM: case DXGI_FORMAT_R10G10B10A2_UINT:
        return DXGI_FORMAT_R10G10B10A2_TYPELESS;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: case DXGI_FORMAT_R16G16B16A16_FLOAT: case DXGI_FORMAT_R16G16B16A16_UNORM:
    case DXGI_FORMAT_R16G16B16A16_UINT: case DXGI_FORMAT_R16G16B16A16_SNORM: case DXGI_FORMAT_R16G16B16A16_SINT:
        return DXGI_FORMAT_R16G16B16A16_TYPELESS;
    default:
        return f;
    }
}

bool IsSrgb(DXGI_FORMAT f) {
    return f == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || f == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB || f == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB;
}

// Format to read a copy of a render target with: typeless and sRGB views map to plain UNORM, because
// ideX does its math in sRGB space and expects to read back exactly the stored values.
DXGI_FORMAT ReadableFormatOf(DXGI_FORMAT f) {
    switch (f) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_B8G8R8X8_TYPELESS: case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB: return DXGI_FORMAT_B8G8R8X8_UNORM;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    default: return f;
    }
}

bool IsDeviceLostHr(HRESULT hr) { return hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET; }

// --- Textures -----------------------------------------------------------------------
class Texture;

// Shared by a Backend and the textures it made, so textures can outlive the backend and are restored
// on its new device after a device loss.
struct DeviceLink {
    ID3D11Device* device = nullptr;  // the backend's (it holds the reference); null while invalidated or destroyed
    ID3D11DeviceContext* ctx = nullptr;
    u64 generation = 1;              // bumped by InvalidateDeviceObjects: older GPU copies are stale
    bool lost = false;
    std::vector<Texture*> textures;  // every live texture (for the eager release on invalidation)
};

class Texture final : public ITexture {
public:
    // Texture owned by the backend. Non-dynamic textures keep a CPU copy of their pixels so they can be
    // recreated after a device loss (unless TextureDesc::keepCpuCopy is false); dynamic ones (font atlas,
    // gradient LUT) and those without a copy come back cleared.
    Texture(std::shared_ptr<DeviceLink> link, const TextureDesc& desc)
        : link_(std::move(link)), w_(desc.width), h_(desc.height), format_(desc.format), dynamic_(desc.dynamic),
          keepCpu_(!desc.dynamic && desc.keepCpuCopy) {
        link_->textures.push_back(this);
    }
    // Wrapped host view (never recreated).
    Texture(std::shared_ptr<DeviceLink> link, int w, int h, TextureFormat f, ComPtr<ID3D11ShaderResourceView> srv,
            bool premultiplied)
        : link_(std::move(link)), w_(w), h_(h), format_(f), wrapped_(true), straight_(!premultiplied),
          srv_(std::move(srv)) {
        gen_ = link_->generation;
        link_->textures.push_back(this);
    }
    ~Texture() override { std::erase(link_->textures, this); }

    int Width() const override { return w_; }
    int Height() const override { return h_; }
    TextureFormat Format() const override { return format_; }
    void* NativeHandle() const override {
        Restore();
        return srv_.Get();
    }
    // A wrapped host view with straight alpha (the shader premultiplies after filtering). Everything the
    // backend uploads itself is stored premultiplied.
    bool StraightAlpha() const { return straight_; }

    // First upload (`pixels` may be null: zeros).
    bool Init(const void* pixels, u32 rowPitch) {
        const size_t row = RowBytes();
        if (keepCpu_) {
            cpu_.assign(row * (size_t)h_, 0);
            if (pixels) CopyRows(cpu_.data(), row, pixels, rowPitch ? rowPitch : (u32)row, row, h_);
        }
        gen_ = link_->generation;
        return Create(keepCpu_ ? cpu_.data() : pixels, keepCpu_ ? (u32)row : rowPitch);
    }

    void Update(int x, int y, int w, int h, const void* pixels, u32 rowPitch) {
        const size_t bpp = Bpp();
        u32 pitch = rowPitch ? rowPitch : (u32)(size_t(w) * bpp);
        if (!cpu_.empty())
            CopyRows(cpu_.data() + (size_t(y) * w_ + x) * bpp, RowBytes(), pixels, pitch, size_t(w) * bpp, h);
        Restore();
        if (!tex_ || !link_->ctx) return;
        std::vector<u8> premultiplied;
        if (format_ == TextureFormat::RGBA8) {
            premultiplied = Premultiply(pixels, pitch, w, h);
            pixels = premultiplied.data();
            pitch = (u32)(size_t(w) * 4);
        }
        D3D11_BOX box{(UINT)x, (UINT)y, 0, (UINT)(x + w), (UINT)(y + h), 1};
        link_->ctx->UpdateSubresource(tex_.Get(), 0, &box, pixels, pitch, 0);
        if (mipped_) link_->ctx->GenerateMips(srv_.Get());
    }

    // Drops the GPU copy (device objects invalidated). Wrapped views are gone for good.
    void ReleaseGpu() {
        tex_.Reset();
        srv_.Reset();
    }

private:
    size_t Bpp() const { return format_ == TextureFormat::R8 ? 1u : 4u; }
    size_t RowBytes() const { return size_t(w_) * Bpp(); }

    static void CopyRows(u8* dst, size_t dstPitch, const void* src, size_t srcPitch, size_t rowBytes, int rows) {
        for (int r = 0; r < rows; ++r)
            std::memcpy(dst + size_t(r) * dstPitch, static_cast<const u8*>(src) + size_t(r) * srcPitch, rowBytes);
    }

    // Straight -> premultiplied RGBA8 (tightly packed result). Filtering and mip generation then weight
    // each texel by its alpha, so transparent (usually black) texels do not darken visible edges.
    static std::vector<u8> Premultiply(const void* src, size_t srcPitch, int w, int h) {
        std::vector<u8> out(size_t(w) * h * 4);
        for (int y = 0; y < h; ++y) {
            const u8* s = static_cast<const u8*>(src) + size_t(y) * srcPitch;
            u8* d = &out[size_t(y) * w * 4];
            for (int x = 0; x < w; ++x, s += 4, d += 4) {
                const u32 a = s[3];
                d[0] = (u8)((s[0] * a + 127) / 255);
                d[1] = (u8)((s[1] * a + 127) / 255);
                d[2] = (u8)((s[2] * a + 127) / 255);
                d[3] = (u8)a;
            }
        }
        return out;
    }

    // Recreates the GPU copy after the backend moved to a new device generation.
    void Restore() const {
        if (wrapped_ || gen_ == link_->generation || !link_->device || link_->lost) return;
        gen_ = link_->generation;  // one attempt per generation
        Create(cpu_.empty() ? nullptr : cpu_.data(), (u32)RowBytes());
    }

    // Static RGBA8 textures (images) get a full mip chain so they stay smooth when drawn smaller.
    bool CreateMips() const { return format_ == TextureFormat::RGBA8 && !dynamic_ && (w_ > 1 || h_ > 1); }

    bool Create(const void* pixels, u32 rowPitch) const {
        tex_.Reset();
        srv_.Reset();
        mipped_ = false;
        if (!link_->device || !link_->ctx) return false;
        const bool mips = CreateMips();
        D3D11_TEXTURE2D_DESC td{};
        td.Width = (UINT)w_;
        td.Height = (UINT)h_;
        td.MipLevels = mips ? 0u : 1u;  // 0: the whole chain
        td.ArraySize = 1;
        td.Format = format_ == TextureFormat::R8 ? DXGI_FORMAT_R8_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;  // partial updates go through UpdateSubresource
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | (mips ? D3D11_BIND_RENDER_TARGET : 0u);
        td.MiscFlags = mips ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0u;

        // Without pixels start from zeros (D3D does not promise cleared memory). RGBA8 is stored premultiplied.
        std::vector<u8> data;
        UINT pitch = (UINT)RowBytes();
        if (!pixels) {
            data.assign(RowBytes() * (size_t)h_, 0);
        } else if (format_ == TextureFormat::RGBA8) {
            data = Premultiply(pixels, rowPitch ? rowPitch : RowBytes(), w_, h_);
        } else {
            pitch = rowPitch ? rowPitch : (UINT)RowBytes();
        }
        const void* first = data.empty() ? pixels : data.data();
        D3D11_SUBRESOURCE_DATA init{first, pitch, 0};
        HRESULT hr = link_->device->CreateTexture2D(&td, mips ? nullptr : &init, &tex_);
        if (SUCCEEDED(hr)) hr = link_->device->CreateShaderResourceView(tex_.Get(), nullptr, &srv_);
        if (SUCCEEDED(hr) && mips) {
            link_->ctx->UpdateSubresource(tex_.Get(), 0, nullptr, first, pitch, 0);
            link_->ctx->GenerateMips(srv_.Get());
            mipped_ = true;
        }
        if (FAILED(hr)) {
            Log("[ideX dx11] CreateTexture %dx%d failed (0x%08X)\n", w_, h_, (unsigned)hr);
            if (IsDeviceLostHr(hr) || FAILED(link_->device->GetDeviceRemovedReason())) link_->lost = true;
            tex_.Reset();
            srv_.Reset();
            return false;
        }
        return true;
    }

    std::shared_ptr<DeviceLink> link_;
    int w_, h_;
    TextureFormat format_;
    bool dynamic_ = false;
    bool keepCpu_ = false;                 // cpu_ holds the pixels (restored after a device loss)
    bool wrapped_ = false;
    bool straight_ = false;                // wrapped view with straight alpha
    mutable bool mipped_ = false;          // tex_ has a generated mip chain
    mutable ComPtr<ID3D11Texture2D> tex_;  // null for wrapped views
    mutable ComPtr<ID3D11ShaderResourceView> srv_;
    mutable u64 gen_ = 0;                  // DeviceLink generation of tex_ / srv_
    std::vector<u8> cpu_;                  // tightly packed copy of the pixels (keepCpu_)
};

// Pooled texture used as render target and/or copy destination. Grows, never shrinks.
struct PoolTexture {
    ComPtr<ID3D11Texture2D> tex;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11ShaderResourceView> srv;
    int w = 0, h = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;      // resource format
    DXGI_FORMAT viewFormat = DXGI_FORMAT_UNKNOWN;  // SRV / RTV format
};

// `exact`: the texture must have exactly w x h (ResolveSubresource needs matching sizes).
bool EnsurePoolTexture(ID3D11Device* device, PoolTexture& t, int w, int h, DXGI_FORMAT format,
                       DXGI_FORMAT viewFormat, bool renderTarget, bool exact = false) {
    w = std::max(w, 1);
    h = std::max(h, 1);
    bool sameFormat = t.tex && t.format == format && t.viewFormat == viewFormat && (t.rtv != nullptr) == renderTarget;
    if (sameFormat && (exact ? (t.w == w && t.h == h) : (t.w >= w && t.h >= h))) return true;
    int nw = exact ? w : RoundUp(sameFormat ? std::max(w, t.w) : w, kPoolGranularity);
    int nh = exact ? h : RoundUp(sameFormat ? std::max(h, t.h) : h, kPoolGranularity);
    t = PoolTexture{};

    D3D11_TEXTURE2D_DESC td{};
    td.Width = (UINT)nw;
    td.Height = (UINT)nh;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = format;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | (renderTarget ? D3D11_BIND_RENDER_TARGET : 0u);
    if (FAILED(device->CreateTexture2D(&td, nullptr, &t.tex))) {
        Log("[ideX dx11] CreateTexture2D %dx%d format %d failed\n", nw, nh, (int)format);
        t = PoolTexture{};
        return false;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.Format = viewFormat;
    sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    sd.Texture2D.MipLevels = 1;
    if (FAILED(device->CreateShaderResourceView(t.tex.Get(), &sd, &t.srv))) {
        t = PoolTexture{};
        return false;
    }
    if (renderTarget) {
        D3D11_RENDER_TARGET_VIEW_DESC rd{};
        rd.Format = viewFormat;
        rd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        if (FAILED(device->CreateRenderTargetView(t.tex.Get(), &rd, &t.rtv))) {
            t = PoolTexture{};
            return false;
        }
    }
    t.w = nw;
    t.h = nh;
    t.format = format;
    t.viewFormat = viewFormat;
    return true;
}

// A render target the backend draws into: the host target or one of the layer textures.
struct Target {
    ID3D11RenderTargetView* rtv = nullptr;
    ComPtr<ID3D11Texture2D> tex;
    UINT subresource = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;      // resource format
    DXGI_FORMAT viewFormat = DXGI_FORMAT_UNKNOWN;  // RTV format
    UINT samples = 1;
    int w = 0, h = 0;  // size of the viewed mip
    int ox = 0, oy = 0;      // device px of texel (0, 0): layer textures cover only their region
    int vpW = 0, vpH = 0;    // viewport for drawing the UI (the frame size for the main target)
};

bool DescribeTarget(ID3D11RenderTargetView* rtv, Target& t) {
    t = Target{};
    t.rtv = rtv;
    ComPtr<ID3D11Resource> res;
    rtv->GetResource(&res);
    if (!res || FAILED(res.As(&t.tex))) return false;
    D3D11_TEXTURE2D_DESC td;
    t.tex->GetDesc(&td);
    D3D11_RENDER_TARGET_VIEW_DESC rd;
    rtv->GetDesc(&rd);
    UINT mip = 0, slice = 0;
    switch (rd.ViewDimension) {
    case D3D11_RTV_DIMENSION_TEXTURE2D: mip = rd.Texture2D.MipSlice; break;
    case D3D11_RTV_DIMENSION_TEXTURE2DARRAY: mip = rd.Texture2DArray.MipSlice; slice = rd.Texture2DArray.FirstArraySlice; break;
    case D3D11_RTV_DIMENSION_TEXTURE2DMSARRAY: slice = rd.Texture2DMSArray.FirstArraySlice; break;
    default: break;
    }
    t.subresource = D3D11CalcSubresource(mip, slice, td.MipLevels);
    t.format = td.Format;
    t.viewFormat = rd.Format != DXGI_FORMAT_UNKNOWN ? rd.Format : td.Format;
    t.samples = td.SampleDesc.Count;
    t.w = (int)std::max(1u, td.Width >> mip);
    t.h = (int)std::max(1u, td.Height >> mip);
    return true;
}

// --- Full pipeline state backup (same coverage as imgui_impl_dx11 + OM targets, HS/DS) --------------
struct StateBackup {
    static constexpr UINT kSrvSlots = 4;
    UINT scissorCount = 0, viewportCount = 0;
    D3D11_RECT scissors[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    D3D11_VIEWPORT viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    ID3D11RasterizerState* rs = nullptr;
    ID3D11BlendState* blend = nullptr;
    FLOAT blendFactor[4] = {};
    UINT sampleMask = 0;
    UINT stencilRef = 0;
    ID3D11DepthStencilState* dss = nullptr;
    ID3D11ShaderResourceView* psSrvs[kSrvSlots] = {};
    ID3D11SamplerState* psSampler = nullptr;
    ID3D11Buffer* psCB = nullptr;
    ID3D11Buffer* vsCB = nullptr;
    ID3D11PixelShader* ps = nullptr;
    ID3D11VertexShader* vs = nullptr;
    ID3D11GeometryShader* gs = nullptr;
    ID3D11HullShader* hs = nullptr;
    ID3D11DomainShader* ds = nullptr;
    UINT psInstCount = 0, vsInstCount = 0, gsInstCount = 0;
    ID3D11ClassInstance* psInst[256] = {};
    ID3D11ClassInstance* vsInst[256] = {};
    ID3D11ClassInstance* gsInst[256] = {};
    D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    ID3D11Buffer* ib = nullptr;
    DXGI_FORMAT ibFormat = DXGI_FORMAT_UNKNOWN;
    UINT ibOffset = 0;
    ID3D11Buffer* vb = nullptr;
    UINT vbStride = 0, vbOffset = 0;
    ID3D11InputLayout* layout = nullptr;
    ID3D11RenderTargetView* rtvs[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
    ID3D11DepthStencilView* dsv = nullptr;

    void Save(ID3D11DeviceContext* c) {
        scissorCount = viewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
        c->RSGetScissorRects(&scissorCount, scissors);
        c->RSGetViewports(&viewportCount, viewports);
        c->RSGetState(&rs);
        c->OMGetBlendState(&blend, blendFactor, &sampleMask);
        c->OMGetDepthStencilState(&dss, &stencilRef);
        c->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, &dsv);
        c->PSGetShaderResources(0, kSrvSlots, psSrvs);
        c->PSGetSamplers(0, 1, &psSampler);
        psInstCount = vsInstCount = gsInstCount = 256;
        c->PSGetShader(&ps, psInst, &psInstCount);
        c->VSGetShader(&vs, vsInst, &vsInstCount);
        c->GSGetShader(&gs, gsInst, &gsInstCount);
        c->HSGetShader(&hs, nullptr, nullptr);
        c->DSGetShader(&ds, nullptr, nullptr);
        c->VSGetConstantBuffers(0, 1, &vsCB);
        c->PSGetConstantBuffers(0, 1, &psCB);
        c->IAGetPrimitiveTopology(&topology);
        c->IAGetIndexBuffer(&ib, &ibFormat, &ibOffset);
        c->IAGetVertexBuffers(0, 1, &vb, &vbStride, &vbOffset);
        c->IAGetInputLayout(&layout);
    }

    template <class T> static void Release(T*& p) {
        if (p) p->Release();
        p = nullptr;
    }

    void Restore(ID3D11DeviceContext* c) {
        c->RSSetScissorRects(scissorCount, scissors);
        c->RSSetViewports(viewportCount, viewports);
        c->RSSetState(rs); Release(rs);
        c->OMSetBlendState(blend, blendFactor, sampleMask); Release(blend);
        c->OMSetDepthStencilState(dss, stencilRef); Release(dss);
        c->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, dsv);
        for (auto*& v : rtvs) Release(v);
        Release(dsv);
        c->PSSetShaderResources(0, kSrvSlots, psSrvs);
        for (auto*& v : psSrvs) Release(v);
        c->PSSetSamplers(0, 1, &psSampler); Release(psSampler);
        c->PSSetShader(ps, psInst, psInstCount); Release(ps);
        for (UINT i = 0; i < psInstCount; ++i) Release(psInst[i]);
        c->VSSetShader(vs, vsInst, vsInstCount); Release(vs);
        for (UINT i = 0; i < vsInstCount; ++i) Release(vsInst[i]);
        c->GSSetShader(gs, gsInst, gsInstCount); Release(gs);
        for (UINT i = 0; i < gsInstCount; ++i) Release(gsInst[i]);
        c->HSSetShader(hs, nullptr, 0); Release(hs);
        c->DSSetShader(ds, nullptr, 0); Release(ds);
        c->VSSetConstantBuffers(0, 1, &vsCB); Release(vsCB);
        c->PSSetConstantBuffers(0, 1, &psCB); Release(psCB);
        c->IASetPrimitiveTopology(topology);
        c->IASetIndexBuffer(ib, ibFormat, ibOffset); Release(ib);
        c->IASetVertexBuffers(0, 1, &vb, &vbStride, &vbOffset); Release(vb);
        c->IASetInputLayout(layout); Release(layout);
    }
};

// Dual Kawase chain: level 0 holds the final result at region size, levels 1..n the downsampled copies.
struct BlurChain {
    PoolTexture levels[kMaxBlurLevels + 1];
};

// Variance of the Dual Kawase chain used here (down: 4 center + 4 diagonal taps at +-o texels,
// up: 4 axis taps at +-o, 4 diagonal at +-o/2 weighted 2, bilinear footprint included):
//     sigma ~= 2^L * sqrt(0.417 + 0.611 * o^2)   (device px)
// For a requested sigma pick L so that o stays in [0.5, ~1.76]; the two neighbouring levels give the
// same sigma at the switch point, so animating the radius changes the blur continuously.
void ComputeBlurParams(float sigma, int maxLevels, int& levels, float& offset) {
    constexpr float kA = 0.417f, kB = 0.611f;
    const float base = std::sqrt(kA + kB * 0.25f);  // sigma / 2^L at o = 0.5
    int l = (int)std::floor(std::log2(std::max(sigma, 1e-3f) / base));
    levels = std::clamp(l, 1, std::max(maxLevels, 1));
    float s = sigma / std::exp2((float)levels);
    offset = std::clamp(std::sqrt(std::max((s * s - kA) / kB, 0.0f)), 0.0f, 6.0f);
}

// D3DCompile from d3dcompiler_47.dll, loaded on first use: only BackendOptions::debugShaders needs it.
pD3DCompile D3DCompileFunction() {
    static const pD3DCompile fn = [] {
        HMODULE dll = LoadLibraryW(L"d3dcompiler_47.dll");  // stays loaded: the blobs it returns live in it
        if (!dll) Log("[ideX dx11] debugShaders: d3dcompiler_47.dll not found, using the precompiled shaders\n");
        return dll ? reinterpret_cast<pD3DCompile>(GetProcAddress(dll, "D3DCompile")) : nullptr;
    }();
    return fn;
}

// Shader bytecode: fxc's output embedded at build time, or (debugShaders) the embedded HLSL compiled
// at runtime with debug info for PIX / RenderDoc source stepping.
struct ShaderCode {
    const void* data = nullptr;
    size_t size = 0;
    ComPtr<ID3DBlob> blob;  // keeps runtime-compiled code alive
};

ShaderCode LoadShader(const unsigned char* code, size_t size, const char* source, const char* name, const char* entry,
                      const char* target, bool debug) {
    ShaderCode s{code, size, nullptr};
    pD3DCompile compile = debug ? D3DCompileFunction() : nullptr;
    if (!compile) return s;
    const UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
    ComPtr<ID3DBlob> blob, errors;
    HRESULT hr = compile(source, std::strlen(source), name, nullptr, nullptr, entry, target, flags, 0, &blob, &errors);
    if (FAILED(hr)) {
        Log("[ideX dx11] shader %s:%s failed to compile, using the precompiled one:\n%s\n", name, entry,
            errors ? (const char*)errors->GetBufferPointer() : "(no message)");
        return s;
    }
    s.data = blob->GetBufferPointer();
    s.size = blob->GetBufferSize();
    s.blob = std::move(blob);
    return s;
}

} // namespace

// ===========================================================================
// Device helper
// ===========================================================================
bool CreateDevice(const DeviceOptions& options, ID3D11Device** device, ID3D11DeviceContext** context) {
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    auto tryCreate = [&](D3D_DRIVER_TYPE driver, UINT flags) {
        HRESULT hr = D3D11CreateDevice(nullptr, driver, nullptr, flags, levels, 2, D3D11_SDK_VERSION, device, nullptr, context);
        if (hr == E_INVALIDARG)  // pre-11.1 runtime does not know FL 11_1
            hr = D3D11CreateDevice(nullptr, driver, nullptr, flags, levels + 1, 1, D3D11_SDK_VERSION, device, nullptr, context);
        return SUCCEEDED(hr);
    };
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    if (options.forceWarp) {
        if (options.debugLayer && tryCreate(D3D_DRIVER_TYPE_WARP, flags | D3D11_CREATE_DEVICE_DEBUG)) return true;
        return tryCreate(D3D_DRIVER_TYPE_WARP, flags);
    }
    if (options.debugLayer) {
        if (tryCreate(D3D_DRIVER_TYPE_HARDWARE, flags | D3D11_CREATE_DEVICE_DEBUG)) return true;
        Log("[ideX dx11] debug layer unavailable, creating a device without it\n");
    }
    if (tryCreate(D3D_DRIVER_TYPE_HARDWARE, flags)) return true;
    if (options.allowWarp && tryCreate(D3D_DRIVER_TYPE_WARP, flags)) return true;
    return false;
}

// ===========================================================================
// Backend implementation
// ===========================================================================
struct Backend::Impl {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11DeviceContext1> ctx1;  // ClearView (optional)
    BackendOptions options;
    bool valid = false;
    std::shared_ptr<DeviceLink> link = std::make_shared<DeviceLink>();

    // Shaders and fixed state.
    ComPtr<ID3D11VertexShader> uiVS, blurVS, compositeVS;
    ComPtr<ID3D11PixelShader> uiPS, blurDownPS, blurUpPS, blurCopyPS, compositeHwPS, compositeBlendPS, linearizePS;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11BlendState> blendPremul, blendAdd, blendScreen, blendMultiply, blendOpaque;
    ComPtr<ID3D11RasterizerState> rasterizer;
    ComPtr<ID3D11DepthStencilState> depthOff;
    ComPtr<ID3D11SamplerState> linearClamp;
    ComPtr<ID3D11Buffer> frameCB, blurCB, compositeCB;

    // Per-frame geometry.
    ComPtr<ID3D11Buffer> vb, ib, primBuffer;
    ComPtr<ID3D11ShaderResourceView> primSrv;
    UINT vbCapacity = 0, ibCapacity = 0, primCapacity = 0;

    // Output target (not owned).
    ID3D11RenderTargetView* targetRtv = nullptr;
    int targetW = 0, targetH = 0;

    // Pools.
    // Layer render targets, sized to the layers' regions (in size buckets) and shared by all depths.
    struct LayerSlot {
        PoolTexture tex;
        bool inUse = false;
        u64 lastUsed = 0;  // Execute count
    };
    std::vector<LayerSlot> layerPool;
    u64 executeCount = 0;
    BlurChain backdropChain, layerChain;
    PoolTexture backdropCopy, parentCopy, resolveTex;
    PoolTexture srgbProxy;  // UNORM stand-in for a host target typed _SRGB (see Execute)

    // Frame state.
    FrameConstants frameConsts{};
    ID3D11ShaderResourceView* atlasSrv = nullptr;
    ID3D11ShaderResourceView* lutSrv = nullptr;
    ID3D11ShaderResourceView* backdropSrv = nullptr;
    Stats stats;
    StateBackup backup;

    ~Impl() {
        link->device = nullptr;  // textures that outlive the backend stop restoring themselves
        link->ctx = nullptr;
    }
    bool Init();
    void ReleaseDeviceObjects();
    // Records a device-removed / reset result. Returns true when `hr` failed.
    bool Failed(HRESULT hr) {
        if (SUCCEEDED(hr)) return false;
        if (IsDeviceLostHr(hr) || (device && FAILED(device->GetDeviceRemovedReason()))) link->lost = true;
        return true;
    }
    bool EnsureBuffer(ComPtr<ID3D11Buffer>& buf, UINT& capacity, UINT count, UINT stride, UINT bind, bool structured);
    bool Upload(const RenderFrame& f);
    template <class T> void WriteCB(ID3D11Buffer* cb, const T& data);
    void BindMainPipeline(const Target& t);
    bool CopyRegion(const Target& src, const RectI& r, PoolTexture& dst, bool renderTarget = false);
    void WriteLinear(const Target& host, const PoolTexture& src);
    const PoolTexture* Blur(BlurChain& chain, ID3D11ShaderResourceView* src, int srcTexW, int srcTexH, const RectI& region,
                            float sigma);
    void BlurPass(ID3D11PixelShader* ps, ID3D11ShaderResourceView* src, int srcTexW, int srcTexH, int sx, int sy, int sw,
                  int sh, const PoolTexture& dst, int dw, int dh, float offset);
    void CaptureBackdrop(const Target& t, const DrawCmd& cmd);
    void Composite(const Target& parent, const Target& layer, const PoolTexture& tex, const LayerDesc& desc,
                   float blurRadius);
    int AcquireLayerTexture(int w, int h);
    void TrimLayerPool();
};

bool Backend::Impl::Init() {
    if (!ctx) device->GetImmediateContext(&ctx);
    link->device = device.Get();
    link->ctx = ctx.Get();
    ctx.As(&ctx1);
    const bool dbg = options.debugShaders;

#define IDEX_DX11_SHADER(file, entry, target)                                                                  \
    LoadShader(kShaderCode_##file##_##entry, sizeof(kShaderCode_##file##_##entry), kShader_##file, #file ".hlsl", \
               #entry, target, dbg)
    const ShaderCode uiVsCode = IDEX_DX11_SHADER(ui, VSMain, "vs_5_0");
    const ShaderCode uiPsCode = IDEX_DX11_SHADER(ui, PSMain, "ps_5_0");
    const ShaderCode blurVsCode = IDEX_DX11_SHADER(blur, VSFullscreen, "vs_5_0");
    const ShaderCode downCode = IDEX_DX11_SHADER(blur, PSDown, "ps_5_0");
    const ShaderCode upCode = IDEX_DX11_SHADER(blur, PSUp, "ps_5_0");
    const ShaderCode copyCode = IDEX_DX11_SHADER(blur, PSCopy, "ps_5_0");
    const ShaderCode compVsCode = IDEX_DX11_SHADER(composite, VSRect, "vs_5_0");
    const ShaderCode compHwCode = IDEX_DX11_SHADER(composite, PSHardware, "ps_5_0");
    const ShaderCode compBlendCode = IDEX_DX11_SHADER(composite, PSBlend, "ps_5_0");
    const ShaderCode linearizeCode = IDEX_DX11_SHADER(composite, PSLinearize, "ps_5_0");
#undef IDEX_DX11_SHADER

    auto vs = [&](const ShaderCode& c, ComPtr<ID3D11VertexShader>& out) {
        return !Failed(device->CreateVertexShader(c.data, c.size, nullptr, &out));
    };
    auto ps = [&](const ShaderCode& c, ComPtr<ID3D11PixelShader>& out) {
        return !Failed(device->CreatePixelShader(c.data, c.size, nullptr, &out));
    };
    if (!vs(uiVsCode, uiVS) || !vs(blurVsCode, blurVS) || !vs(compVsCode, compositeVS) || !ps(uiPsCode, uiPS) ||
        !ps(downCode, blurDownPS) || !ps(upCode, blurUpPS) || !ps(copyCode, blurCopyPS) ||
        !ps(compHwCode, compositeHwPS) || !ps(compBlendCode, compositeBlendPS) || !ps(linearizeCode, linearizePS))
        return false;

    const D3D11_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(DrawVertex, pos), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(DrawVertex, uv), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(DrawVertex, local), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, offsetof(DrawVertex, color), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"PRIM", 0, DXGI_FORMAT_R32_UINT, 0, offsetof(DrawVertex, prim), D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    if (Failed(device->CreateInputLayout(elements, 5, uiVsCode.data, uiVsCode.size, &layout)))
        return false;

    auto blendState = [&](bool enable, D3D11_BLEND src, D3D11_BLEND dst, ComPtr<ID3D11BlendState>& out) {
        D3D11_BLEND_DESC d{};
        auto& rt = d.RenderTarget[0];
        rt.BlendEnable = enable;
        rt.SrcBlend = src;
        rt.DestBlend = dst;
        rt.BlendOp = D3D11_BLEND_OP_ADD;
        rt.SrcBlendAlpha = D3D11_BLEND_ONE;
        rt.DestBlendAlpha = (src == D3D11_BLEND_ONE && dst == D3D11_BLEND_ONE) ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA;
        rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
        rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        return SUCCEEDED(device->CreateBlendState(&d, &out));
    };
    if (!blendState(true, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, blendPremul) ||
        !blendState(true, D3D11_BLEND_ONE, D3D11_BLEND_ONE, blendAdd) ||
        !blendState(true, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_COLOR, blendScreen) ||
        !blendState(true, D3D11_BLEND_DEST_COLOR, D3D11_BLEND_INV_SRC_ALPHA, blendMultiply) ||
        !blendState(false, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, blendOpaque))
        return false;

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    if (FAILED(device->CreateRasterizerState(&rd, &rasterizer))) return false;

    D3D11_DEPTH_STENCIL_DESC dd{};
    dd.DepthEnable = FALSE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
    dd.StencilEnable = FALSE;
    dd.FrontFace.StencilFailOp = dd.FrontFace.StencilDepthFailOp = dd.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
    dd.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
    dd.BackFace = dd.FrontFace;
    if (FAILED(device->CreateDepthStencilState(&dd, &depthOff))) return false;

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(device->CreateSamplerState(&sd, &linearClamp))) return false;

    auto cbuffer = [&](UINT size, ComPtr<ID3D11Buffer>& out) {
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = size;
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        return SUCCEEDED(device->CreateBuffer(&bd, nullptr, &out));
    };
    if (!cbuffer(sizeof(FrameConstants), frameCB) || !cbuffer(sizeof(BlurConstants), blurCB) ||
        !cbuffer(sizeof(CompositeConstants), compositeCB))
        return false;

    // Start with small buffers so a structured-buffer SRV always exists.
    return EnsureBuffer(vb, vbCapacity, 1024, sizeof(DrawVertex), D3D11_BIND_VERTEX_BUFFER, false) &&
           EnsureBuffer(ib, ibCapacity, 4096, sizeof(u32), D3D11_BIND_INDEX_BUFFER, false) &&
           EnsureBuffer(primBuffer, primCapacity, 256, sizeof(GpuPrim), D3D11_BIND_SHADER_RESOURCE, true);
}

void Backend::Impl::ReleaseDeviceObjects() {
    // With preserveState off our objects stay bound after Execute; unbind them so the device can die.
    if (ctx && !options.preserveState) ctx->ClearState();
    valid = false;
    uiVS.Reset(), blurVS.Reset(), compositeVS.Reset();
    uiPS.Reset(), blurDownPS.Reset(), blurUpPS.Reset(), blurCopyPS.Reset(), compositeHwPS.Reset(), compositeBlendPS.Reset(),
        linearizePS.Reset();
    layout.Reset();
    blendPremul.Reset(), blendAdd.Reset(), blendScreen.Reset(), blendMultiply.Reset(), blendOpaque.Reset();
    rasterizer.Reset(), depthOff.Reset(), linearClamp.Reset();
    frameCB.Reset(), blurCB.Reset(), compositeCB.Reset();
    vb.Reset(), ib.Reset(), primBuffer.Reset(), primSrv.Reset();
    vbCapacity = ibCapacity = primCapacity = 0;
    layerPool.clear();
    backdropChain = {};
    layerChain = {};
    backdropCopy = {}, parentCopy = {}, resolveTex = {}, srgbProxy = {};
    targetRtv = nullptr;  // the host's view belongs to the old device
    atlasSrv = lutSrv = backdropSrv = nullptr;
    // Textures drop their GPU copies now (so nothing keeps the old device alive) and restore lazily.
    ++link->generation;
    for (Texture* t : link->textures) t->ReleaseGpu();
    link->device = nullptr;
    link->ctx = nullptr;
    ctx1.Reset();
    ctx.Reset();
    device.Reset();
}

bool Backend::Impl::EnsureBuffer(ComPtr<ID3D11Buffer>& buf, UINT& capacity, UINT count, UINT stride, UINT bind,
                                 bool structured) {
    if (buf && count <= capacity) return true;
    UINT newCapacity = std::max(count, capacity + capacity / 2);
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = newCapacity * stride;
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = bind;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (structured) {
        bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        bd.StructureByteStride = stride;
    }
    ComPtr<ID3D11Buffer> fresh;
    if (Failed(device->CreateBuffer(&bd, nullptr, &fresh))) {
        Log("[ideX dx11] CreateBuffer (%u bytes) failed\n", bd.ByteWidth);
        return false;
    }
    if (structured) {
        D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
        sd.Format = DXGI_FORMAT_UNKNOWN;
        sd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
        sd.Buffer.FirstElement = 0;
        sd.Buffer.NumElements = newCapacity;
        ComPtr<ID3D11ShaderResourceView> srv;
        if (FAILED(device->CreateShaderResourceView(fresh.Get(), &sd, &srv))) return false;
        primSrv = srv;
    }
    buf = fresh;
    capacity = newCapacity;
    return true;
}

bool Backend::Impl::Upload(const RenderFrame& f) {
    if (!EnsureBuffer(vb, vbCapacity, f.vertexCount, sizeof(DrawVertex), D3D11_BIND_VERTEX_BUFFER, false) ||
        !EnsureBuffer(ib, ibCapacity, f.indexCount, sizeof(u32), D3D11_BIND_INDEX_BUFFER, false) ||
        !EnsureBuffer(primBuffer, primCapacity, f.primCount, sizeof(GpuPrim), D3D11_BIND_SHADER_RESOURCE, true))
        return false;
    auto upload = [&](ID3D11Buffer* buf, const void* data, size_t bytes) {
        if (!bytes) return true;
        D3D11_MAPPED_SUBRESOURCE m;
        if (Failed(ctx->Map(buf, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
        std::memcpy(m.pData, data, bytes);
        ctx->Unmap(buf, 0);
        return true;
    };
    return upload(vb.Get(), f.vertices, size_t(f.vertexCount) * sizeof(DrawVertex)) &&
           upload(ib.Get(), f.indices, size_t(f.indexCount) * sizeof(u32)) &&
           upload(primBuffer.Get(), f.prims, size_t(f.primCount) * sizeof(GpuPrim));
}

template <class T> void Backend::Impl::WriteCB(ID3D11Buffer* cb, const T& data) {
    D3D11_MAPPED_SUBRESOURCE m;
    if (!Failed(ctx->Map(cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        std::memcpy(m.pData, &data, sizeof(T));
        ctx->Unmap(cb, 0);
    }
}

void Backend::Impl::BindMainPipeline(const Target& t) {
    ID3D11ShaderResourceView* nullSrv[4] = {};
    ctx->PSSetShaderResources(0, 4, nullSrv);
    ctx->OMSetRenderTargets(1, &t.rtv, nullptr);

    D3D11_VIEWPORT vp{0, 0, (float)t.vpW, (float)t.vpH, 0, 1};
    ctx->RSSetViewports(1, &vp);
    frameConsts.invTarget[0] = 1.0f / (float)t.vpW;
    frameConsts.invTarget[1] = 1.0f / (float)t.vpH;
    frameConsts.targetOrigin[0] = (float)t.ox;
    frameConsts.targetOrigin[1] = (float)t.oy;
    WriteCB(frameCB.Get(), frameConsts);
    ctx->RSSetState(rasterizer.Get());
    ctx->OMSetBlendState(blendPremul.Get(), nullptr, 0xFFFFFFFFu);
    ctx->OMSetDepthStencilState(depthOff.Get(), 0);

    UINT stride = sizeof(DrawVertex), offset = 0;
    ctx->IASetInputLayout(layout.Get());
    ctx->IASetVertexBuffers(0, 1, vb.GetAddressOf(), &stride, &offset);
    ctx->IASetIndexBuffer(ib.Get(), DXGI_FORMAT_R32_UINT, 0);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    ctx->VSSetShader(uiVS.Get(), nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, frameCB.GetAddressOf());
    ctx->GSSetShader(nullptr, nullptr, 0);
    ctx->HSSetShader(nullptr, nullptr, 0);
    ctx->DSSetShader(nullptr, nullptr, 0);
    ctx->PSSetShader(uiPS.Get(), nullptr, 0);
    ctx->PSSetConstantBuffers(0, 1, frameCB.GetAddressOf());
    ctx->PSSetSamplers(0, 1, linearClamp.GetAddressOf());
    ID3D11ShaderResourceView* srvs[4] = {primSrv.Get(), atlasSrv, lutSrv, backdropSrv};
    ctx->PSSetShaderResources(0, 4, srvs);
}

bool Backend::Impl::CopyRegion(const Target& src, const RectI& r, PoolTexture& dst, bool renderTarget) {
    DXGI_FORMAT typeless = TypelessOf(src.format);
    DXGI_FORMAT readable = ReadableFormatOf(src.viewFormat);
    if (!EnsurePoolTexture(device.Get(), dst, r.W(), r.H(), typeless, readable, renderTarget)) return false;

    ID3D11Resource* from = src.tex.Get();
    UINT sub = src.subresource;
    if (src.samples > 1) {
        // MSAA host target: resolve the whole surface first (copies cannot read multisampled data).
        if (!EnsurePoolTexture(device.Get(), resolveTex, src.w, src.h, typeless, readable, false, true)) return false;
        DXGI_FORMAT resolveFormat = src.viewFormat != DXGI_FORMAT_UNKNOWN ? src.viewFormat : readable;
        ctx->ResolveSubresource(resolveTex.tex.Get(), 0, src.tex.Get(), src.subresource, resolveFormat);
        from = resolveTex.tex.Get();
        sub = 0;
    }
    D3D11_BOX box{(UINT)r.x0, (UINT)r.y0, 0, (UINT)r.x1, (UINT)r.y1, 1};
    ctx->CopySubresourceRegion(dst.tex.Get(), 0, 0, 0, 0, from, sub, &box);
    return true;
}

void Backend::Impl::BlurPass(ID3D11PixelShader* ps, ID3D11ShaderResourceView* src, int srcTexW, int srcTexH, int sx,
                             int sy, int sw, int sh, const PoolTexture& dst, int dw, int dh, float offset) {
    BlurConstants c{};
    float tx = 1.0f / (float)srcTexW, ty = 1.0f / (float)srcTexH;
    c.uvScale[0] = (float)sw / (float)dw * tx;
    c.uvScale[1] = (float)sh / (float)dh * ty;
    c.uvOffset[0] = (float)sx * tx;
    c.uvOffset[1] = (float)sy * ty;
    c.texel[0] = tx;
    c.texel[1] = ty;
    c.offset = offset;
    c.uvMin[0] = ((float)sx + 0.5f) * tx;
    c.uvMin[1] = ((float)sy + 0.5f) * ty;
    c.uvMax[0] = ((float)(sx + sw) - 0.5f) * tx;
    c.uvMax[1] = ((float)(sy + sh) - 0.5f) * ty;
    WriteCB(blurCB.Get(), c);

    ID3D11ShaderResourceView* nullSrv = nullptr;
    ctx->PSSetShaderResources(0, 1, &nullSrv);
    ctx->OMSetRenderTargets(1, dst.rtv.GetAddressOf(), nullptr);
    D3D11_VIEWPORT vp{0, 0, (float)dw, (float)dh, 0, 1};
    ctx->RSSetViewports(1, &vp);
    ctx->PSSetShader(ps, nullptr, 0);
    ctx->PSSetShaderResources(0, 1, &src);
    ctx->Draw(3, 0);
    stats.drawCalls++;
    stats.blurPasses++;
}

const PoolTexture* Backend::Impl::Blur(BlurChain& chain, ID3D11ShaderResourceView* src, int srcTexW, int srcTexH,
                                       const RectI& region, float sigma) {
    const int w = region.W(), h = region.H();
    int sizesW[kMaxBlurLevels + 1], sizesH[kMaxBlurLevels + 1];
    int maxLevels = 0;
    sizesW[0] = w;
    sizesH[0] = h;
    while (maxLevels < kMaxBlurLevels) {
        int nw = (sizesW[maxLevels] + 1) / 2, nh = (sizesH[maxLevels] + 1) / 2;
        if (std::min(nw, nh) < 2) break;
        ++maxLevels;
        sizesW[maxLevels] = nw;
        sizesH[maxLevels] = nh;
    }
    if (maxLevels == 0) return nullptr;
    int levels;
    float offset;
    ComputeBlurParams(sigma, maxLevels, levels, offset);

    for (int i = 0; i <= levels; ++i)
        if (!EnsurePoolTexture(device.Get(), chain.levels[i], sizesW[i], sizesH[i], DXGI_FORMAT_R8G8B8A8_UNORM,
                               DXGI_FORMAT_R8G8B8A8_UNORM, true))
            return nullptr;

    // Fixed state for all passes.
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(blurVS.Get(), nullptr, 0);
    ctx->PSSetConstantBuffers(0, 1, blurCB.GetAddressOf());
    ctx->PSSetSamplers(0, 1, linearClamp.GetAddressOf());
    ctx->OMSetBlendState(blendOpaque.Get(), nullptr, 0xFFFFFFFFu);

    // Down: source region -> 1 -> ... -> levels.
    BlurPass(blurDownPS.Get(), src, srcTexW, srcTexH, region.x0, region.y0, w, h, chain.levels[1], sizesW[1], sizesH[1],
             offset);
    for (int i = 2; i <= levels; ++i) {
        const PoolTexture& s = chain.levels[i - 1];
        BlurPass(blurDownPS.Get(), s.srv.Get(), s.w, s.h, 0, 0, sizesW[i - 1], sizesH[i - 1], chain.levels[i], sizesW[i],
                 sizesH[i], offset);
    }
    // Up: levels -> ... -> 0 (full region size).
    for (int i = levels - 1; i >= 0; --i) {
        const PoolTexture& s = chain.levels[i + 1];
        BlurPass(blurUpPS.Get(), s.srv.Get(), s.w, s.h, 0, 0, sizesW[i + 1], sizesH[i + 1], chain.levels[i], sizesW[i],
                 sizesH[i], offset);
    }
    ID3D11ShaderResourceView* nullSrv = nullptr;
    ctx->PSSetShaderResources(0, 1, &nullSrv);
    return &chain.levels[0];
}

// A free layer texture of at least w x h (the smallest that fits), or a new one in the size bucket of
// w x h. Buckets let layers of similar size share textures across frames. Returns the slot, -1 on failure.
int Backend::Impl::AcquireLayerTexture(int w, int h) {
    int best = -1;
    for (size_t i = 0; i < layerPool.size(); ++i) {
        const LayerSlot& s = layerPool[i];
        if (s.inUse || s.tex.w < w || s.tex.h < h) continue;
        if (best < 0 || s.tex.w * s.tex.h < layerPool[size_t(best)].tex.w * layerPool[size_t(best)].tex.h) best = (int)i;
    }
    if (best < 0) {
        auto bucket = [](int v) { return RoundUp(v, v <= 256 ? 32 : v <= 1024 ? 128 : 256); };
        LayerSlot slot;
        if (!EnsurePoolTexture(device.Get(), slot.tex, bucket(w), bucket(h), DXGI_FORMAT_R8G8B8A8_UNORM,
                               DXGI_FORMAT_R8G8B8A8_UNORM, true, true))
            return -1;
        layerPool.push_back(std::move(slot));
        best = (int)layerPool.size() - 1;
    }
    layerPool[size_t(best)].inUse = true;
    layerPool[size_t(best)].lastUsed = executeCount;
    return best;
}

// Frees layer textures no frame has used for a while (e.g. after a large layer went away).
void Backend::Impl::TrimLayerPool() {
    constexpr u64 kKeepFrames = 120;
    std::erase_if(layerPool, [&](const LayerSlot& s) { return !s.inUse && executeCount - s.lastUsed > kKeepFrames; });
}

void Backend::Impl::CaptureBackdrop(const Target& t, const DrawCmd& cmd) {
    stats.backdrops++;
    const float sigma = cmd.blurRadius * 0.5f;
    // Grow the copied region so the kernel sees real content around the visible area. cmd.rect is in device
    // px; the target may be a layer texture that covers only its region (origin t.ox, t.oy).
    const Rect local =
        cmd.rect.IsEmpty() ? cmd.rect : Rect(cmd.rect.x - (float)t.ox, cmd.rect.y - (float)t.oy, cmd.rect.w, cmd.rect.h);
    RectI region = ToRectI(local, std::ceil(3.0f * sigma), t.w, t.h);
    backdropSrv = nullptr;
    if (region.Empty()) return;

    // Can't sample the target while drawing into it: copy the region out first.
    ctx->OMSetRenderTargets(0, nullptr, nullptr);
    if (!CopyRegion(t, region, backdropCopy)) return;

    const PoolTexture* result = &backdropCopy;
    if (sigma >= 0.25f) {
        if (const PoolTexture* blurred = Blur(backdropChain, backdropCopy.srv.Get(), backdropCopy.w, backdropCopy.h,
                                              RectI{0, 0, region.W(), region.H()}, sigma))
            result = blurred;
    }
    backdropSrv = result->srv.Get();
    frameConsts.backdropOrigin[0] = (float)(region.x0 + t.ox);
    frameConsts.backdropOrigin[1] = (float)(region.y0 + t.oy);
    frameConsts.backdropInvSize[0] = 1.0f / (float)result->w;
    frameConsts.backdropInvSize[1] = 1.0f / (float)result->h;
    frameConsts.backdropUvMin[0] = 0.5f / (float)result->w;
    frameConsts.backdropUvMin[1] = 0.5f / (float)result->h;
    frameConsts.backdropUvMax[0] = ((float)region.W() - 0.5f) / (float)result->w;
    frameConsts.backdropUvMax[1] = ((float)region.H() - 0.5f) / (float)result->h;
    WriteCB(frameCB.Get(), frameConsts);
}

// Composites `layer` (its texture covers its region only: origin layer.ox / oy, size layer.w x h) onto
// `parent`. Composite constants are in the parent's pixel coordinates.
void Backend::Impl::Composite(const Target& parent, const Target& layer, const PoolTexture& tex, const LayerDesc& desc,
                              float blurRadius) {
    // The layer's region in parent pixels, limited to the parent (anything outside it is never shown).
    const int lx = layer.ox - parent.ox, ly = layer.oy - parent.oy;
    RectI region{std::max(lx, 0), std::max(ly, 0), std::min(lx + layer.w, parent.w), std::min(ly + layer.h, parent.h)};
    if (layer.w <= 0 || layer.h <= 0 || region.Empty() || desc.opacity <= 0.0f) return;

    // Source: the layer itself, or its blurred copy (both start at the layer's texel 0, 0).
    ID3D11ShaderResourceView* srcSrv = tex.srv.Get();
    int srcW = tex.w, srcH = tex.h;
    const RectI srcRegion{0, 0, layer.w, layer.h};
    const float sigma = blurRadius * 0.5f;
    if (sigma >= 0.25f) {
        ctx->OMSetRenderTargets(0, nullptr, nullptr);
        if (const PoolTexture* blurred = Blur(layerChain, tex.srv.Get(), tex.w, tex.h, srcRegion, sigma)) {
            srcSrv = blurred->srv.Get();
            srcW = blurred->w;
            srcH = blurred->h;
        }
    }

    const BlendMode mode = desc.blend;
    const bool hardware = mode == BlendMode::Normal || mode == BlendMode::Multiply || mode == BlendMode::Screen ||
                          mode == BlendMode::Add;
    ID3D11ShaderResourceView* parentSrv = nullptr;
    if (!hardware) {
        ctx->OMSetRenderTargets(0, nullptr, nullptr);
        if (!CopyRegion(parent, region, parentCopy)) return;
        parentSrv = parentCopy.srv.Get();
    }

    CompositeConstants c{};
    c.rect[0] = (float)region.x0;
    c.rect[1] = (float)region.y0;
    c.rect[2] = (float)region.x1;
    c.rect[3] = (float)region.y1;
    c.invTarget[0] = 1.0f / (float)parent.w;
    c.invTarget[1] = 1.0f / (float)parent.h;
    c.srcOrigin[0] = (float)lx;
    c.srcOrigin[1] = (float)ly;
    c.srcInvSize[0] = 1.0f / (float)srcW;
    c.srcInvSize[1] = 1.0f / (float)srcH;
    c.dstOrigin[0] = (float)region.x0;
    c.dstOrigin[1] = (float)region.y0;
    c.dstInvSize[0] = 1.0f / (float)std::max(parentCopy.w, 1);
    c.dstInvSize[1] = 1.0f / (float)std::max(parentCopy.h, 1);
    c.opacity = std::min(desc.opacity, 1.0f);
    c.blendMode = (u32)mode;
    c.srcUvMin[0] = ((float)srcRegion.x0 + 0.5f) / (float)srcW;
    c.srcUvMin[1] = ((float)srcRegion.y0 + 0.5f) / (float)srcH;
    c.srcUvMax[0] = ((float)srcRegion.x1 - 0.5f) / (float)srcW;
    c.srcUvMax[1] = ((float)srcRegion.y1 - 0.5f) / (float)srcH;
    WriteCB(compositeCB.Get(), c);

    ID3D11BlendState* blend = blendOpaque.Get();
    switch (mode) {
    case BlendMode::Normal: blend = blendPremul.Get(); break;
    case BlendMode::Multiply: blend = blendMultiply.Get(); break;
    case BlendMode::Screen: blend = blendScreen.Get(); break;
    case BlendMode::Add: blend = blendAdd.Get(); break;
    default: break;
    }

    ID3D11ShaderResourceView* nullSrv[2] = {};
    ctx->PSSetShaderResources(0, 2, nullSrv);
    ctx->OMSetRenderTargets(1, &parent.rtv, nullptr);
    D3D11_VIEWPORT vp{0, 0, (float)parent.w, (float)parent.h, 0, 1};
    ctx->RSSetViewports(1, &vp);
    ctx->OMSetBlendState(blend, nullptr, 0xFFFFFFFFu);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx->VSSetShader(compositeVS.Get(), nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, compositeCB.GetAddressOf());
    ctx->PSSetShader(hardware ? compositeHwPS.Get() : compositeBlendPS.Get(), nullptr, 0);
    ctx->PSSetConstantBuffers(0, 1, compositeCB.GetAddressOf());
    ctx->PSSetSamplers(0, 1, linearClamp.GetAddressOf());
    ID3D11ShaderResourceView* srvs[2] = {srcSrv, parentSrv};
    ctx->PSSetShaderResources(0, 2, srvs);
    ctx->Draw(4, 0);
    stats.drawCalls++;
}

// Draws `src` (UNORM, host-sized) over the whole host target typed _SRGB, writing linear values that the
// hardware encodes back to the same bytes. Used for multisampled hosts, which cannot take a plain copy.
void Backend::Impl::WriteLinear(const Target& host, const PoolTexture& src) {
    CompositeConstants c{};
    c.rect[2] = (float)host.w;
    c.rect[3] = (float)host.h;
    c.invTarget[0] = 1.0f / (float)host.w;
    c.invTarget[1] = 1.0f / (float)host.h;
    WriteCB(compositeCB.Get(), c);
    ID3D11ShaderResourceView* nullSrv[2] = {};
    ctx->PSSetShaderResources(0, 2, nullSrv);
    ctx->OMSetRenderTargets(1, &host.rtv, nullptr);
    D3D11_VIEWPORT vp{0, 0, (float)host.w, (float)host.h, 0, 1};
    ctx->RSSetViewports(1, &vp);
    ctx->OMSetBlendState(blendOpaque.Get(), nullptr, 0xFFFFFFFFu);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx->VSSetShader(compositeVS.Get(), nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, compositeCB.GetAddressOf());
    ctx->PSSetShader(linearizePS.Get(), nullptr, 0);
    ctx->PSSetShaderResources(0, 1, src.srv.GetAddressOf());
    ctx->Draw(4, 0);
    stats.drawCalls++;
}

// ===========================================================================
// Backend
// ===========================================================================
Backend::Backend(ID3D11Device* device, ID3D11DeviceContext* context, const BackendOptions& options)
    : impl_(std::make_unique<Impl>()) {
    impl_->device = device;
    impl_->ctx = context;  // null: use the device's immediate context
    impl_->options = options;
    if (!device) return;
    impl_->valid = impl_->Init();
    if (!impl_->valid) Log("[ideX dx11] backend initialization failed\n");
}

Backend::~Backend() = default;

bool Backend::IsValid() const { return impl_->valid; }

bool Backend::IsDeviceLost() const {
    Impl& m = *impl_;
    if (!m.link->lost && m.device && FAILED(m.device->GetDeviceRemovedReason())) m.link->lost = true;
    return m.link->lost;
}

long Backend::DeviceRemovedReason() const { return impl_->device ? impl_->device->GetDeviceRemovedReason() : S_OK; }

void Backend::InvalidateDeviceObjects() {
    if (impl_->link->device) impl_->ReleaseDeviceObjects();
}

bool Backend::CreateDeviceObjects(ID3D11Device* device, ID3D11DeviceContext* context) {
    Impl& m = *impl_;
    ComPtr<ID3D11Device> dev = device ? device : m.device.Get();
    ComPtr<ID3D11DeviceContext> ctx = device ? context : m.ctx.Get();
    if (m.link->device) m.ReleaseDeviceObjects();
    m.device = dev;
    m.ctx = ctx;  // null: the device's immediate context
    if (!m.device) return false;
    m.link->lost = false;
    m.valid = m.Init();
    if (!m.valid) Log("[ideX dx11] backend initialization failed\n");
    return m.valid;
}

void Backend::SetRenderTarget(ID3D11RenderTargetView* rtv, int width, int height) {
    impl_->targetRtv = rtv;
    impl_->targetW = width;
    impl_->targetH = height;
}

ID3D11Device* Backend::Device() const { return impl_->device.Get(); }
ID3D11DeviceContext* Backend::Context() const { return impl_->ctx.Get(); }
const Backend::Stats& Backend::LastStats() const { return impl_->stats; }

TexturePtr Backend::WrapTexture(ID3D11ShaderResourceView* srv, int width, int height, TextureFormat format,
                                bool premultiplied) {
    if (!srv) return nullptr;
    return std::make_shared<Texture>(impl_->link, width, height, format, ComPtr<ID3D11ShaderResourceView>(srv),
                                     premultiplied);
}

TexturePtr Backend::CreateTexture(const TextureDesc& desc, const void* pixels, u32 rowPitch) {
    if (!impl_->valid || desc.width <= 0 || desc.height <= 0) return nullptr;
    auto t = std::make_shared<Texture>(impl_->link, desc);
    return t->Init(pixels, rowPitch) ? t : nullptr;
}

void Backend::UpdateTexture(ITexture* texture, int x, int y, int w, int h, const void* pixels, u32 rowPitch) {
    auto* t = static_cast<Texture*>(texture);
    if (!t || !pixels || w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > t->Width() || y + h > t->Height()) return;
    t->Update(x, y, w, h, pixels, rowPitch);
}

void Backend::Execute(const RenderFrame& frame) {
    Impl& m = *impl_;
    m.stats = Stats{};
    ++m.executeCount;
    if (!m.valid || !m.targetRtv || IsDeviceLost()) return;

    Target host;
    if (!DescribeTarget(m.targetRtv, host)) return;
    Target main = host;
    // ideX blends in sRGB space, so an sRGB view would encode its output a second time. A typeless or UNORM
    // resource (e.g. a flip-model back buffer with an _SRGB view) is drawn through a UNORM alias (made per
    // frame: no reference to the host's buffer outlives Execute). A resource typed _SRGB cannot be aliased:
    // the frame goes into a UNORM stand-in holding a copy of the host's contents, which is copied back.
    ComPtr<ID3D11RenderTargetView> unormAlias;
    bool srgbProxy = false;
    if (IsSrgb(host.viewFormat)) {
        D3D11_RENDER_TARGET_VIEW_DESC rd;
        m.targetRtv->GetDesc(&rd);
        rd.Format = ReadableFormatOf(rd.Format);
        if (!IsSrgb(host.format) && SUCCEEDED(m.device->CreateRenderTargetView(host.tex.Get(), &rd, &unormAlias))) {
            main.rtv = unormAlias.Get();
            main.viewFormat = rd.Format;
        } else {
            srgbProxy = true;
        }
    }
    // The frame's size drives the DIP -> clip transform; it normally equals the target size.
    const int fw = frame.targetWidth > 0 ? frame.targetWidth : (m.targetW > 0 ? m.targetW : main.w);
    const int fh = frame.targetHeight > 0 ? frame.targetHeight : (m.targetH > 0 ? m.targetH : main.h);
    main.vpW = fw;
    main.vpH = fh;

    if (m.options.preserveState) m.backup.Save(m.ctx.Get());

    if (srgbProxy) {
        const RectI all{0, 0, host.w, host.h};
        if (frame.clear ? !EnsurePoolTexture(m.device.Get(), m.srgbProxy, host.w, host.h, TypelessOf(host.format),
                                             ReadableFormatOf(host.viewFormat), true)
                        : !m.CopyRegion(host, all, m.srgbProxy, true)) {
            if (m.options.preserveState) m.backup.Restore(m.ctx.Get());
            return;
        }
        main.rtv = m.srgbProxy.rtv.Get();
        main.tex = m.srgbProxy.tex;
        main.subresource = 0;
        main.format = m.srgbProxy.format;
        main.viewFormat = m.srgbProxy.viewFormat;
        main.samples = 1;
    }

    if (frame.clear) {
        const Color& c = frame.clearColor;
        const float premul[4] = {c.r * c.a, c.g * c.a, c.b * c.a, c.a};
        m.ctx->ClearRenderTargetView(main.rtv, premul);
    }

    if (m.Upload(frame)) {
        m.atlasSrv = frame.fontAtlas ? (ID3D11ShaderResourceView*)frame.fontAtlas->NativeHandle() : nullptr;
        m.lutSrv = frame.gradientLut ? (ID3D11ShaderResourceView*)frame.gradientLut->NativeHandle() : nullptr;
        m.backdropSrv = nullptr;
        m.frameConsts = FrameConstants{};
        m.frameConsts.pixelScale = frame.pixelScale > 0 ? frame.pixelScale : 1.0f;
        m.WriteCB(m.frameCB.Get(), m.frameConsts);

        struct LayerFrame {
            Target target;  // the layer texture: origin = region.x0 / y0, size = region size
            RectI region;   // cleared / composited area, device px
            int slot = -1;  // layerPool index; -1: no texture (drawn into the parent)
            const DrawCmd* push = nullptr;
        };
        std::vector<LayerFrame> stack;  // small; reserved once per frame
        stack.reserve(4);
        Target current = main;
        m.BindMainPipeline(current);
        ID3D11ShaderResourceView* boundTexture = m.atlasSrv;

        auto blurOf = [&](const DrawCmd& c) {
            return c.blurRadius > 0 ? c.blurRadius : c.layer.blur * m.frameConsts.pixelScale;
        };
        auto popLayer = [&](const DrawCmd* pop) {
            LayerFrame lf = stack.back();
            stack.pop_back();
            const DrawCmd& push = *lf.push;
            // PopLayer's values win when set; otherwise the PushLayer's (see the B notes for track A).
            const bool popHasLayer = pop && !SameLayer(pop->layer, LayerDesc{});
            const LayerDesc& desc = popHasLayer ? pop->layer : push.layer;
            float blur = pop ? blurOf(*pop) : 0.0f;
            if (blur <= 0) blur = blurOf(push);
            Target parent = stack.empty() ? main : stack.back().target;
            if (lf.slot >= 0) {
                if (!lf.region.Empty()) m.Composite(parent, lf.target, m.layerPool[size_t(lf.slot)].tex, desc, blur);
                m.layerPool[size_t(lf.slot)].inUse = false;
            }
            current = parent;
            m.BindMainPipeline(current);
            boundTexture = m.atlasSrv;
        };

        for (u32 i = 0; i < frame.cmdCount; ++i) {
            const DrawCmd& cmd = frame.cmds[i];
            switch (cmd.type) {
            case DrawCmdType::Draw: {
                if (!cmd.indexCount || cmd.indexOffset + cmd.indexCount > frame.indexCount) break;
                ID3D11ShaderResourceView* tex =
                    cmd.texture ? (ID3D11ShaderResourceView*)cmd.texture->NativeHandle() : m.atlasSrv;
                if (tex != boundTexture) {
                    m.ctx->PSSetShaderResources(1, 1, &tex);
                    boundTexture = tex;
                }
                const u32 texFlags =
                    cmd.texture && static_cast<const Texture*>(cmd.texture)->StraightAlpha() ? kTextureStraightAlpha : 0u;
                if (texFlags != m.frameConsts.textureFlags) {
                    m.frameConsts.textureFlags = texFlags;
                    m.WriteCB(m.frameCB.Get(), m.frameConsts);
                }
                m.ctx->DrawIndexed(cmd.indexCount, cmd.indexOffset, 0);
                m.stats.drawCalls++;
                break;
            }
            case DrawCmdType::Backdrop:
                m.CaptureBackdrop(current, cmd);
                m.BindMainPipeline(current);
                boundTexture = m.atlasSrv;
                break;
            case DrawCmdType::PushLayer: {
                // The layer texture covers only the layer's region (+ 3 sigma for the blur); the projection is
                // offset so the region's top-left device pixel lands on texel 0, 0.
                LayerFrame lf;
                lf.push = &cmd;
                lf.region = ToRectI(cmd.rect, std::ceil(1.5f * blurOf(cmd)), fw, fh);
                lf.target = current;  // no texture: keep drawing into the parent
                const int w = std::max(lf.region.W(), 1), h = std::max(lf.region.H(), 1);
                lf.slot = m.AcquireLayerTexture(w, h);
                if (lf.slot >= 0) {
                    const PoolTexture& rt = m.layerPool[size_t(lf.slot)].tex;
                    m.stats.layers++;
                    lf.target = Target{};
                    lf.target.rtv = rt.rtv.Get();
                    lf.target.tex = rt.tex;
                    lf.target.format = rt.format;
                    lf.target.viewFormat = rt.viewFormat;
                    lf.target.w = lf.target.vpW = w;
                    lf.target.h = lf.target.vpH = h;
                    lf.target.ox = lf.region.x0;
                    lf.target.oy = lf.region.y0;
                    const float transparent[4] = {0, 0, 0, 0};
                    const D3D11_RECT r{0, 0, w, h};
                    if (m.ctx1 && (rt.w > w || rt.h > h)) m.ctx1->ClearView(rt.rtv.Get(), transparent, &r, 1);
                    else m.ctx->ClearRenderTargetView(rt.rtv.Get(), transparent);
                }
                stack.push_back(lf);
                current = lf.target;
                m.BindMainPipeline(current);
                boundTexture = m.atlasSrv;
                break;
            }
            case DrawCmdType::PopLayer:
                if (!stack.empty()) popLayer(&cmd);
                break;
            }
        }
        while (!stack.empty()) popLayer(nullptr);  // unbalanced pushes: composite what we have
        m.TrimLayerPool();
        for (const auto& slot : m.layerPool) m.stats.layerTextureBytes += u64(slot.tex.w) * u64(slot.tex.h) * 4u;


        ID3D11ShaderResourceView* nullSrv[4] = {};
        m.ctx->PSSetShaderResources(0, 4, nullSrv);
        m.backdropSrv = nullptr;
    }

    if (srgbProxy) {  // the stand-in's bytes are what the host target should hold
        m.ctx->OMSetRenderTargets(0, nullptr, nullptr);
        if (host.samples > 1) {
            m.WriteLinear(host, m.srgbProxy);
            ID3D11ShaderResourceView* nullSrv = nullptr;
            m.ctx->PSSetShaderResources(0, 1, &nullSrv);
        } else {
            D3D11_BOX box{0, 0, 0, (UINT)host.w, (UINT)host.h, 1};
            m.ctx->CopySubresourceRegion(host.tex.Get(), host.subresource, 0, 0, 0, m.srgbProxy.tex.Get(), 0, &box);
        }
    }

    if (m.options.preserveState) m.backup.Restore(m.ctx.Get());
}

} // namespace ideX::dx11
