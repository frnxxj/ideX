// ideX DX11 Dual Kawase blur (Marius Bjorge, "Bandwidth-Efficient Rendering", SIGGRAPH 2015).
// One draw per pass: PSDown halves the resolution, PSUp doubles it. The source region inside a
// (possibly larger, pooled) texture is described by uv scale/offset and clamped to its texel centers,
// so nothing outside the region bleeds in.
// Keep this file ASCII only: it is embedded into a C++ char array.

cbuffer BlurConstants : register(b0)
{
    float2 gUvScale;   // source uv per destination pixel
    float2 gUvOffset;  // source uv of destination pixel (0, 0) corner
    float2 gTexel;     // source texel size in uv
    float  gOffset;    // kernel offset in source texels (continuous, animates smoothly)
    float  gPad0;
    float2 gUvMin;     // source region clamp (texel centers)
    float2 gUvMax;
};

Texture2D    gSource : register(t0);
SamplerState gLinear : register(s0);

// Fullscreen triangle covering the viewport (= destination region).
float4 VSFullscreen(uint id : SV_VertexID) : SV_Position
{
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}

float4 Tap(float2 uv)
{
    return gSource.SampleLevel(gLinear, clamp(uv, gUvMin, gUvMax), 0.0);
}

float4 PSDown(float4 svpos : SV_Position) : SV_Target
{
    float2 uv = svpos.xy * gUvScale + gUvOffset;
    float2 h = gTexel * gOffset;
    float4 sum = Tap(uv) * 4.0;
    sum += Tap(uv - h);
    sum += Tap(uv + h);
    sum += Tap(uv + float2(h.x, -h.y));
    sum += Tap(uv - float2(h.x, -h.y));
    return sum * (1.0 / 8.0);
}

float4 PSUp(float4 svpos : SV_Position) : SV_Target
{
    float2 uv = svpos.xy * gUvScale + gUvOffset;
    float2 h = gTexel * (0.5 * gOffset);
    float4 sum = Tap(uv + float2(-h.x * 2.0, 0.0));
    sum += Tap(uv + float2(-h.x, h.y)) * 2.0;
    sum += Tap(uv + float2(0.0, h.y * 2.0));
    sum += Tap(uv + float2(h.x, h.y)) * 2.0;
    sum += Tap(uv + float2(h.x * 2.0, 0.0));
    sum += Tap(uv + float2(h.x, -h.y)) * 2.0;
    sum += Tap(uv + float2(0.0, -h.y * 2.0));
    sum += Tap(uv + float2(-h.x, -h.y)) * 2.0;
    return sum * (1.0 / 12.0);
}

// Plain 1:1 copy with the same addressing (used when no blur is needed).
float4 PSCopy(float4 svpos : SV_Position) : SV_Target
{
    return Tap(svpos.xy * gUvScale + gUvOffset);
}
