// ideX DX11 layer composite: draws a layer (premultiplied) onto its parent over a device-px region.
// Normal / Multiply / Screen / Add use hardware blend states (PSHardware outputs src * opacity).
// Every other BlendMode reads a copy of the parent region and evaluates the W3C compositing formula
// (PSBlend, blending disabled).
// Keep this file ASCII only: it is embedded into a C++ char array.

#define BLEND_NORMAL      0
#define BLEND_MULTIPLY    1
#define BLEND_SCREEN      2
#define BLEND_OVERLAY     3
#define BLEND_DARKEN      4
#define BLEND_LIGHTEN     5
#define BLEND_COLORDODGE  6
#define BLEND_COLORBURN   7
#define BLEND_HARDLIGHT   8
#define BLEND_SOFTLIGHT   9
#define BLEND_DIFFERENCE  10
#define BLEND_EXCLUSION   11
#define BLEND_HUE         12
#define BLEND_SATURATION  13
#define BLEND_COLOR       14
#define BLEND_LUMINOSITY  15
#define BLEND_ADD         16

cbuffer CompositeConstants : register(b0)
{
    float4 gRect;           // destination region, device px: min.xy, max.xy
    float2 gInvTarget;      // 1 / destination target size
    float2 gSrcOrigin;      // device px that maps to layer texel (0, 0)
    float2 gSrcInvSize;     // 1 / layer texture size
    float2 gDstOrigin;      // device px that maps to parent-copy texel (0, 0)
    float2 gDstInvSize;     // 1 / parent-copy texture size
    float  gOpacity;
    uint   gBlendMode;
    float2 gSrcUvMin;       // layer region clamp
    float2 gSrcUvMax;
};

Texture2D    gLayer  : register(t0);
Texture2D    gParent : register(t1);
SamplerState gLinear : register(s0);

float4 VSRect(uint id : SV_VertexID) : SV_Position
{
    float2 corner = float2(id & 1, id >> 1);
    float2 px = lerp(gRect.xy, gRect.zw, corner);
    return float4(px.x * gInvTarget.x * 2.0 - 1.0, 1.0 - px.y * gInvTarget.y * 2.0, 0.0, 1.0);
}

float4 SampleLayer(float2 px)
{
    float2 uv = clamp((px - gSrcOrigin) * gSrcInvSize, gSrcUvMin, gSrcUvMax);
    return gLayer.SampleLevel(gLinear, uv, 0.0) * gOpacity;
}

float4 PSHardware(float4 svpos : SV_Position) : SV_Target
{
    return SampleLayer(svpos.xy);
}

// --- W3C Compositing and Blending Level 1 ---
float Lum(float3 c) { return dot(c, float3(0.3, 0.59, 0.11)); }

float3 ClipColor(float3 c)
{
    float l = Lum(c);
    float n = min(c.r, min(c.g, c.b));
    float x = max(c.r, max(c.g, c.b));
    if (n < 0.0) c = l + (c - l) * l / max(l - n, 1e-6);
    if (x > 1.0) c = l + (c - l) * (1.0 - l) / max(x - l, 1e-6);
    return c;
}

float3 SetLum(float3 c, float l) { return ClipColor(c + (l - Lum(c))); }

float Sat(float3 c) { return max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b)); }

float3 SetSat(float3 c, float s)
{
    float mx = max(c.r, max(c.g, c.b));
    float mn = min(c.r, min(c.g, c.b));
    return (mx > mn) ? (c - mn) * (s / (mx - mn)) : 0.0;
}

float3 HardLight(float3 cb, float3 cs)
{
    float3 m = cb * (2.0 * cs);
    float3 s2 = 2.0 * cs - 1.0;
    float3 sc = cb + s2 - cb * s2;
    return (cs <= 0.5) ? m : sc;
}

float3 SoftLightD(float3 cb)
{
    return (cb <= 0.25) ? ((16.0 * cb - 12.0) * cb + 4.0) * cb : sqrt(cb);
}

float3 ColorDodge(float3 cb, float3 cs)
{
    float3 r = min(1.0, cb / max(1.0 - cs, 1e-6));
    r = (cs >= 1.0) ? 1.0 : r;
    return (cb <= 0.0) ? 0.0 : r;
}

float3 ColorBurn(float3 cb, float3 cs)
{
    float3 r = 1.0 - min(1.0, (1.0 - cb) / max(cs, 1e-6));
    r = (cs <= 0.0) ? 0.0 : r;
    return (cb >= 1.0) ? 1.0 : r;
}

// B(Cb, Cs) on straight colors.
float3 BlendColor(float3 cb, float3 cs, uint mode)
{
    switch (mode)
    {
    case BLEND_MULTIPLY:   return cb * cs;
    case BLEND_SCREEN:     return cb + cs - cb * cs;
    case BLEND_OVERLAY:    return HardLight(cs, cb);
    case BLEND_DARKEN:     return min(cb, cs);
    case BLEND_LIGHTEN:    return max(cb, cs);
    case BLEND_COLORDODGE: return ColorDodge(cb, cs);
    case BLEND_COLORBURN:  return ColorBurn(cb, cs);
    case BLEND_HARDLIGHT:  return HardLight(cb, cs);
    case BLEND_SOFTLIGHT:
        return (cs <= 0.5) ? cb - (1.0 - 2.0 * cs) * cb * (1.0 - cb)
                           : cb + (2.0 * cs - 1.0) * (SoftLightD(cb) - cb);
    case BLEND_DIFFERENCE: return abs(cb - cs);
    case BLEND_EXCLUSION:  return cb + cs - 2.0 * cb * cs;
    case BLEND_HUE:        return SetLum(SetSat(cs, Sat(cb)), Lum(cb));
    case BLEND_SATURATION: return SetLum(SetSat(cb, Sat(cs)), Lum(cb));
    case BLEND_COLOR:      return SetLum(cs, Lum(cb));
    case BLEND_LUMINOSITY: return SetLum(cb, Lum(cs));
    case BLEND_ADD:        return min(cb + cs, 1.0);
    default:               return cs;
    }
}

float4 PSBlend(float4 svpos : SV_Position) : SV_Target
{
    float4 s = SampleLayer(svpos.xy);  // premultiplied, opacity applied
    float4 b = gParent.SampleLevel(gLinear, (svpos.xy - gDstOrigin) * gDstInvSize, 0.0);
    float3 cs = (s.a > 0.0) ? saturate(s.rgb / s.a) : 0.0;
    float3 cb = (b.a > 0.0) ? saturate(b.rgb / b.a) : 0.0;
    float3 mixed = BlendColor(cb, cs, gBlendMode);
    float3 co = s.rgb * (1.0 - b.a) + b.rgb * (1.0 - s.a) + s.a * b.a * saturate(mixed);
    float ao = s.a + b.a * (1.0 - s.a);
    return float4(co, ao);
}

// Copies a UNORM image into a render target typed _SRGB (MSAA hosts, which cannot take a plain copy):
// writes the linear value, which the hardware encodes back to the same sRGB-space bytes.
float4 PSLinearize(float4 svpos : SV_Position) : SV_Target
{
    float4 c = gLayer.Load(int3(svpos.xy, 0));
    float3 lo = c.rgb / 12.92;
    float3 hi = pow(max((c.rgb + 0.055) / 1.055, 0.0), 2.4);
    return float4((c.rgb <= 0.04045) ? lo : hi, c.a);
}
