// ideX DX11 UI shader: vertex shader + uber pixel shader for every PrimType.
// Contract: include/ideX/render/RenderBackend.h (DrawVertex / GpuPrim / DrawCmd semantics).
//   - VS input positions are DIPs (after the DrawList transform), y down.
//   - `local` is the untransformed position relative to prim.shape.xy; SDFs and paints use it.
//   - Output is premultiplied (blend ONE, INV_SRC_ALPHA); all math in sRGB space.
// Keep this file ASCII only: it is embedded into a C++ char array.

#define PRIM_MESH      0
#define PRIM_ROUNDRECT 1
#define PRIM_ELLIPSE   2
#define PRIM_ARC       3
#define PRIM_LINE      4
#define PRIM_SHADOW    5
#define PRIM_GLYPH     6
#define PRIM_IMAGE     7
#define PRIM_BACKDROP  8
#define PRIM_NOISE     9

#define FLAG_INSET        (1u << 0)
#define FLAG_KNOCKOUT     (1u << 1)
#define FLAG_CAP_ROUND    (1u << 2)
#define FLAG_CAP_SQUARE   (1u << 3)
#define FLAG_COLOR_NOISE  (1u << 4)
#define FLAG_CLIP_ROUNDED (1u << 5)

#define PAINT_SOLID   0
#define PAINT_LINEAR  1
#define PAINT_RADIAL  2
#define PAINT_ANGULAR 3
#define PAINT_DIAMOND 4

cbuffer FrameConstants : register(b0)
{
    float2 gInvTarget;        // 1 / viewport size (device px)
    float  gPixelScale;       // DIP -> device px
    uint   gTextureFlags;     // bit 0: the bound image texture has straight alpha (wrapped host view)
    float2 gBackdropOrigin;   // device px that maps to backdrop texel (0, 0)
    float2 gBackdropInvSize;  // 1 / backdrop texture size
    float2 gBackdropUvMin;    // valid backdrop region (texel centers)
    float2 gBackdropUvMax;
    float2 gTargetOrigin;     // device px of the target's texel (0, 0): layer textures cover only their region
    float2 gPad1;
};

struct Prim
{
    float4 shape;       // center.xy (user space), halfSize.xy
    float4 radii;       // tl,tr,br,bl | arc: radius, thickness, start, sweep | line: a.xy, b.xy
    float4 params;      // x: stroke width, y: stroke offset, z: blur sigma, w: noise amount
    float4 clip;        // device px: min.xy, max.xy
    float4 clipParams;  // x: clip radius (px), y: shadow spread, z: noise scale, w: noise seed
    float4 color;       // straight alpha
    float4 paintX;      // gradient row 0 (a, c, tx), w: dither strength
    float4 paintY;      // gradient row 1 (b, d, ty), w: LUT v
    float4 extra;       // shadow: second rect center.xy, halfSize.xy
    float4 extraRadii;  // shadow: second rect radii
    uint4  info;        // x: type | flags << 8, y: paint type, z: gradient index, w: packed clip radii
};

StructuredBuffer<Prim> gPrims    : register(t0);
Texture2D              gTexture  : register(t1);  // font atlas (R8) or image (RGBA8, premultiplied)
Texture2D              gLut      : register(t2);  // gradient LUT 256x256 (premultiplied)
Texture2D              gBackdrop : register(t3);  // blurred backdrop copy
SamplerState           gLinear   : register(s0);  // linear, clamp

struct VSInput
{
    float2 pos   : POSITION;
    float2 uv    : TEXCOORD0;
    float2 local : TEXCOORD1;
    float4 color : COLOR0;
    uint   prim  : PRIM;
};

struct PSInput
{
    float4 svpos : SV_Position;
    float2 uv    : TEXCOORD0;
    float2 local : TEXCOORD1;
    float4 color : COLOR0;
    nointerpolation uint prim : PRIM;
};

PSInput VSMain(VSInput v)
{
    PSInput o;
    float2 px = v.pos * gPixelScale - gTargetOrigin;
    o.svpos = float4(px.x * gInvTarget.x * 2.0 - 1.0, 1.0 - px.y * gInvTarget.y * 2.0, 0.0, 1.0);
    o.uv = v.uv;
    o.local = v.local;
    o.color = v.color;
    o.prim = v.prim;
    return o;
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
// Coverage of a signed distance `d` (negative inside), `aa` = local units per device pixel.
float Cover(float d, float aa)
{
    return saturate(0.5 - d / aa);
}

// Radius of the corner whose quadrant contains p (y down): r = tl, tr, br, bl.
float CornerRadius(float2 p, float4 r)
{
    return (p.x < 0.0) ? ((p.y < 0.0) ? r.x : r.w) : ((p.y < 0.0) ? r.y : r.z);
}

// Rounded rect grown (e > 0) or shrunk (e < 0): rounded corners follow, sharp corners stay sharp.
float4 OffsetRadii(float4 r, float e)
{
    return (r > 0.0) ? max(r + e, 0.0) : 0.0;
}

float SdRoundRect(float2 p, float2 b, float4 radii)
{
    float r = clamp(CornerRadius(p, radii), 0.0, max(min(b.x, b.y), 0.0));
    float2 q = abs(p) - b + r;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

// Approximate ellipse SDF (exact for circles, accurate near the boundary).
float SdEllipse(float2 p, float2 ab)
{
    ab = max(ab, 1e-4);
    float k1 = length(p / ab);
    float k2 = length(p / (ab * ab));
    return (k2 > 1e-6) ? k1 * (k1 - 1.0) / k2 : -min(ab.x, ab.y);
}

float SdBox(float2 q)
{
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
}

// Fill (strokeWidth == 0) or stroke band of a rounded rect.
// The stroke centerline sits at signed distance -strokeOffset (Inside = +w/2, Outside = -w/2).
float RoundRectCoverage(float2 p, float2 b, float4 r, float strokeWidth, float strokeOffset, float aa)
{
    // Stroke = band between the shape grown by eOut and the shape grown by eIn.
    bool stroke = strokeWidth > 0.0;
    float eOut = stroke ? -strokeOffset + 0.5 * strokeWidth : 0.0;
    float eIn = -strokeOffset - 0.5 * strokeWidth;
    float2 bIn = b + eIn;
    float dOut = SdRoundRect(p, b + eOut, OffsetRadii(r, eOut));
    float dIn = 1e6;
    if (stroke && bIn.x > 0.0 && bIn.y > 0.0)
        dIn = SdRoundRect(p, bIn, OffsetRadii(r, eIn));
    return saturate(Cover(dOut, aa) - Cover(dIn, aa));
}

float EllipseCoverage(float2 p, float2 b, float strokeWidth, float strokeOffset, float aa)
{
    bool stroke = strokeWidth > 0.0;
    float eOut = stroke ? -strokeOffset + 0.5 * strokeWidth : 0.0;
    float eIn = -strokeOffset - 0.5 * strokeWidth;
    float2 bIn = b + eIn;
    float dOut = SdEllipse(p, b + eOut);
    float dIn = 1e6;
    if (stroke && bIn.x > 0.0 && bIn.y > 0.0)
        dIn = SdEllipse(p, bIn);
    return saturate(Cover(dOut, aa) - Cover(dIn, aa));
}

// Ring segment. arc = (radius, thickness, start, sweep), angles clockwise from +X (y down).
float ArcCoverage(float2 p, float4 arc, uint flags, float aa)
{
    float R = arc.x;
    float t = arc.y;
    float start = arc.z;
    float sweep = arc.w;
    float fade = 1.0;
    if (t < aa) { fade = max(t, 0.0) / aa; t = aa; }  // hairline: 1 px wide, alpha scaled
    float ht = 0.5 * t;
    float lenP = length(p);
    float d;
    if (abs(sweep) >= 6.2831853 - 1e-4)
    {
        d = abs(lenP - R) - ht;
    }
    else
    {
        if (sweep < 0.0) { start += sweep; sweep = -sweep; }
        float ha = 0.5 * sweep;
        float mid = start + ha;
        float cs = cos(mid), sn = sin(mid);
        // Rotate so the arc is symmetric around +X, then fold onto y >= 0 (one cap to test).
        float2 q = float2(cs * p.x + sn * p.y, -sn * p.x + cs * p.y);
        q.y = abs(q.y);
        float rel = atan2(q.y, q.x) - ha;  // > 0: past the end of the arc
        float2 n = float2(cos(ha), sin(ha));
        if (flags & FLAG_CAP_ROUND)
        {
            d = (rel <= 0.0) ? abs(lenP - R) - ht : length(q - n * R) - ht;
        }
        else
        {
            float ext = (flags & FLAG_CAP_SQUARE) ? ht : 0.0;
            float u, v;
            if (rel <= 0.0)
            {
                u = (rel > -1.5707963) ? lenP * sin(rel) : -lenP;
                v = lenP - R;
            }
            else
            {
                u = (rel < 1.5707963) ? lenP * sin(rel) : lenP;
                v = dot(q, n) - R;
            }
            d = SdBox(float2(u - ext, abs(v) - ht));
        }
    }
    return Cover(d, aa) * fade;
}

float LineCoverage(float2 p, float4 ab, float width, uint flags, float aa)
{
    float fade = 1.0;
    if (width < aa) { fade = max(width, 0.0) / aa; width = aa; }
    float hw = 0.5 * width;
    float2 a = ab.xy;
    float2 ba = ab.zw - ab.xy;
    float len = length(ba);
    float d;
    if (flags & FLAG_CAP_ROUND)
    {
        float2 pa = p - a;
        float h = (len > 1e-6) ? saturate(dot(pa, ba) / (len * len)) : 0.0;
        d = length(pa - ba * h) - hw;
    }
    else
    {
        float2 dir = (len > 1e-6) ? ba / len : float2(1.0, 0.0);
        float2 c = p - (a + 0.5 * ba);
        float2 q = float2(abs(dot(c, dir)), abs(dot(c, float2(-dir.y, dir.x))));
        float ext = (flags & FLAG_CAP_SQUARE) ? hw : 0.0;
        d = SdBox(q - float2(0.5 * len + ext, hw));
    }
    return Cover(d, aa) * fade;
}

// --- Gaussian rounded-rect shadow (Evan Wallace, "Fast Rounded Rectangle Shadows") ---
float Gaussian(float x, float sigma)
{
    return exp(-(x * x) / (2.0 * sigma * sigma)) / (2.50662827 * sigma);
}

float2 Erf2(float2 x)
{
    float2 s = sign(x);
    float2 a = abs(x);
    x = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;
    x *= x;
    return s - s / (x * x);
}

float BoxShadowX(float x, float y, float sigma, float corner, float2 halfSize)
{
    float delta = min(halfSize.y - corner - abs(y), 0.0);
    float curved = halfSize.x - corner + sqrt(max(0.0, corner * corner - delta * delta));
    float2 integral = 0.5 + 0.5 * Erf2((x + float2(-curved, curved)) * (0.70710678 / sigma));
    return integral.y - integral.x;
}

// Blurred coverage of a rounded rect centered at the origin. The corner radius is taken from the
// quadrant of p, which is exact for uniform radii and a close approximation otherwise.
float RoundRectShadow(float2 p, float2 halfSize, float4 radii, float sigma)
{
    if (halfSize.x <= 0.0 || halfSize.y <= 0.0)
        return 0.0;
    float corner = clamp(CornerRadius(p, radii), 0.0, min(halfSize.x, halfSize.y));
    float low = p.y - halfSize.y;
    float high = p.y + halfSize.y;
    float start = clamp(-3.0 * sigma, low, high);
    float end = clamp(3.0 * sigma, low, high);
    float step = (end - start) / 6.0;
    float y = start + step * 0.5;
    float value = 0.0;
    [unroll] for (int i = 0; i < 6; ++i)
    {
        value += BoxShadowX(p.x, p.y - y, sigma, corner, halfSize) * Gaussian(y, sigma) * step;
        y += step;
    }
    return saturate(value);
}

// --- Noise / dithering ---
uint Pcg(uint v)
{
    uint s = v * 747796405u + 2891336453u;
    uint w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
    return (w >> 22u) ^ w;
}

// Value in 0..1 per grain cell. `pos` in user space, `scale` = grain size.
float3 GrainNoise(float2 pos, float scale, float seed, bool colored)
{
    int2 cell = (int2)floor(pos / max(scale, 1e-3));
    uint h = Pcg(asuint(cell.x) + Pcg(asuint(cell.y) + Pcg((uint)(int)(seed * 1013.0))));
    if (!colored)
        return (float)(h & 0xFFFFu) / 65535.0;
    uint h2 = Pcg(h);
    uint h3 = Pcg(h2);
    return float3(h & 0xFFFFu, h2 & 0xFFFFu, h3 & 0xFFFFu) / 65535.0;
}

// Interleaved gradient noise (Jimenez), 0..1, per device pixel.
float Ign(float2 px)
{
    return frac(52.9829189 * frac(dot(px, float2(0.06711056, 0.00583715))));
}

// --- Paint ---
float4 EvalPaint(Prim p, float2 pos, float2 px)
{
    uint type = p.info.y;
    if (type == PAINT_SOLID)
        return p.color;
    float3 hp = float3(pos, 1.0);
    float2 g = float2(dot(p.paintX.xyz, hp), dot(p.paintY.xyz, hp));
    float t;
    if (type == PAINT_LINEAR)
        t = g.x;
    else if (type == PAINT_RADIAL)
        t = length(g);
    else if (type == PAINT_ANGULAR)
        t = frac(atan2(g.y, g.x) * 0.15915494);
    else
        t = abs(g.x) + abs(g.y);
    t = saturate(t);
    float4 c = gLut.SampleLevel(gLinear, float2(t * (255.0 / 256.0) + 0.5 / 256.0, p.paintY.w), 0.0);
    c.rgb = (c.a > 0.0) ? c.rgb / c.a : 0.0;  // filtered premultiplied, paint math is straight
    c.rgb += (Ign(px) - 0.5) * (p.paintX.w / 255.0);
    return c * p.color;
}

float ClipCoverage(float2 px, Prim p, uint flags)
{
    float2 c = 0.5 * (p.clip.xy + p.clip.zw);
    float2 h = 0.5 * (p.clip.zw - p.clip.xy);
    float r = (flags & FLAG_CLIP_ROUNDED) ? p.clipParams.x : 0.0;
    float4 corners = r.xxxx;
    if (p.info.w != 0)
        corners = float4((p.info.wwww >> uint4(0, 8, 16, 24)) & 255u) * (r / 255.0);
    return saturate(0.5 - SdRoundRect(px - c, h, corners));
}

// ---------------------------------------------------------------------------
// Uber pixel shader
// ---------------------------------------------------------------------------
float4 PSMain(PSInput i) : SV_Target
{
    Prim p = gPrims[i.prim];
    uint type = p.info.x & 0xFFu;
    uint flags = p.info.x >> 8;
    float2 l = i.local;
    float2 pos = p.shape.xy + l;  // paint position (user space)
    float2 px = i.svpos.xy + gTargetOrigin;  // device px
    // Local units per device pixel (fwidth of `local`), drives every SDF's anti-aliasing.
    float aa = max(0.5 * (length(ddx(l)) + length(ddy(l))), 1e-6);
    // Image uv derivatives, taken before any branch or discard (mip selection).
    float2 uvDx = ddx(i.uv);
    float2 uvDy = ddy(i.uv);

    float clipCov = ClipCoverage(px, p, flags);
    float cov = 1.0;

    if (type == PRIM_ROUNDRECT)
    {
        cov = RoundRectCoverage(l, p.shape.zw, p.radii, p.params.x, p.params.y, aa);
    }
    else if (type == PRIM_ELLIPSE)
    {
        cov = EllipseCoverage(l, p.shape.zw, p.params.x, p.params.y, aa);
    }
    else if (type == PRIM_ARC)
    {
        cov = ArcCoverage(l, p.radii, flags, aa);
    }
    else if (type == PRIM_LINE)
    {
        cov = LineCoverage(l, p.radii, p.params.x, flags, aa);
    }
    else if (type == PRIM_SHADOW)
    {
        float spread = p.clipParams.y;
        float sigma = max(p.params.z, 0.4 * aa);
        if (flags & FLAG_INSET)
        {
            // Inside the shape, minus the blurred (offset, shrunk) hole.
            float shapeCov = Cover(SdRoundRect(l, p.shape.zw, p.radii), aa);
            float hole = RoundRectShadow(pos - p.extra.xy, p.extra.zw - spread, OffsetRadii(p.extraRadii, -spread), sigma);
            cov = shapeCov * (1.0 - hole);
        }
        else
        {
            cov = RoundRectShadow(l, p.shape.zw + spread, OffsetRadii(p.radii, spread), sigma);
            if (flags & FLAG_KNOCKOUT)
                cov *= 1.0 - Cover(SdRoundRect(pos - p.extra.xy, p.extra.zw, p.extraRadii), aa);
        }
    }
    else if (type == PRIM_GLYPH)
    {
        cov = gTexture.SampleLevel(gLinear, i.uv, 0.0).r;
    }
    else if (type >= PRIM_IMAGE)  // Image, Backdrop, Noise: rounded rect
    {
        cov = RoundRectCoverage(l, p.shape.zw, p.radii, p.params.x, p.params.y, aa);
    }

    float k = cov * clipCov;
    if (k <= 0.0)
        discard;

    if (type == PRIM_BACKDROP)
    {
        // The backdrop copy is already premultiplied; tint rgb, scale by alpha.
        float2 uv = clamp((px - gBackdropOrigin) * gBackdropInvSize, gBackdropUvMin, gBackdropUvMax);
        float4 bd = gBackdrop.SampleLevel(gLinear, uv, 0.0);
        float4 tint = p.color * i.color;
        return float4(bd.rgb * tint.rgb, bd.a) * (tint.a * k);
    }

    float4 c = EvalPaint(p, pos, px) * i.color;

    if (type == PRIM_GLYPH)
    {
        // Slight gamma: thicken light text, keep dark text crisp (blending happens in sRGB).
        float lum = dot(c.rgb, float3(0.2126, 0.7152, 0.0722));
        k = pow(saturate(cov), lerp(1.1, 0.8, lum)) * clipCov;
    }

    bool colored = (flags & FLAG_COLOR_NOISE) != 0;
    if (type == PRIM_IMAGE)
    {
        // Premultiplied texels, filtered with mip selection; `c` (paint * vertex color) is a straight tint.
        float4 s = gTexture.SampleGrad(gLinear, i.uv, uvDx, uvDy);
        if (gTextureFlags & 1u)
            s.rgb *= s.a;
        float a = saturate(s.a * c.a) * k;
        float3 rgb = s.rgb * c.rgb * (c.a * k);
        if (p.params.w > 0.0)
            rgb += (GrainNoise(pos, p.clipParams.z, p.clipParams.w, colored) - 0.5) * p.params.w * a;
        return float4(clamp(rgb, 0.0, a), a);
    }
    if (type == PRIM_NOISE)
    {
        c = float4(GrainNoise(pos, p.clipParams.z, p.clipParams.w, colored) * c.rgb, c.a * p.params.w);
    }
    else if (p.params.w > 0.0)
    {
        c.rgb += (GrainNoise(pos, p.clipParams.z, p.clipParams.w, colored) - 0.5) * p.params.w;
    }

    float a = saturate(c.a) * k;
    return float4(saturate(c.rgb) * a, a);
}
