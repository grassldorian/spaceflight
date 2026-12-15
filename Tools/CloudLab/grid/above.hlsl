// The clouds from high up, offline: the game's maps of their tops (CloudMaps.ush, and the passes that make them in
// CloudGrid.usf) and the rays that look for them, with clouds.hlsl's simple sky and sea. Run by above.py; gridlab.cpp
// makes the near map once (maps=1) and leaves the whole planet's out: what is further off than 100 km has no clouds here.
//   K0.x: 0 the picture, 1 how much the first cloud hides, 2 how many steps a ray took / 80 (where the shader counts them)
Texture3D PcShape : register(t0);
Texture3D DetailNoise : register(t1);
Texture2D PcWeatherA : register(t2);
Texture2D PcWeatherB : register(t3);
Texture3D Patterns : register(t4);
Texture3D PcBillows : register(t5);
Texture2D PcFeathers : register(t15);
Texture3D<float2> PcClouds : register(t6);
Texture3D<float2> PcLit : register(t7);
Texture3D<float> PcGaps : register(t8);
Texture2D<float4> PcMapA : register(t9);
Texture2D<float4> PcHighA : register(t10);
Texture2D<float> PcCeilingA : register(t11);
Texture2D<float4> PcMapB : register(t12);      // (nothing there)
Texture2D<float4> PcHighB : register(t13);
Texture2D<float> PcCeilingB : register(t14);
Texture2D<float4> PcMapBefore : register(t6);  // while they are made
Texture2D<float4> PcHighBefore : register(t7);
Texture2D<float> PcCeilingBefore : register(t8);
SamplerState PcWrap : register(s0);
SamplerState PcLatLon : register(s1);
SamplerState PcClamp : register(s2);
SamplerState PcMapSmooth : register(s2);
RWTexture2D<float4> Target : register(u0);
RWTexture2D<float4> OutMap : register(u0);
RWTexture2D<float4> OutMapHalf : register(u0);
RWTexture2D<float4> OutMapQuarter : register(u1);
RWTexture2D<float> OutCeiling : register(u0);

cbuffer Constants : register(b0)
{
    float4 Camera, Forward, Right, Up, Sun, MarchOld, LightOld, CloudOld, Noise, Wind, TargetSize, User, Cyclone;
    float4 PcCamera, PcSun, PcGrid, PcGrid2, PcEast[6], PcNorth[6], PcZenith[6], PcBox[6], PcToBody[3];
    float4 Making;
    float4 K0, K1, K2;
    int4 Piece, PcCeilingSize;
};
#define PcLevel 0
#define PcPieceStart (Piece.xyz)
#define PC_MAPS 1
static const float4 PcCyclone = 0.0;
float3 SunThroughAir(float3 p);
float3 PcSunlight(float3 p)
{
    return 12.0 * SunThroughAir(p);
}
float3 PcDusk(float3 p)
{
    return float3(0.3, 0.42, 0.64) * 0.75;
}
float4 PcAir(float3 d, float t)
{
    return float4(0.0, 0.0, 0.0, 1.0);
}
float3 PcFlashLight(float3 p)
{
    return 0.0;
}
@CLOUDS@
@MAPS@
@MAKING@

float3 SunThroughAir(float3 p)
{
    float r = length(p), h = max(r - PC_RADIUS, 0.0);
    float s = dot(p / r, Sun.xyz);
    float elevation = degrees(asin(s)) + degrees(acos(saturate(PC_RADIUS / r)));
    float airMass = 1.0 / (max(s, 0.0) + 0.15 * pow(max(elevation, 0.0) + 3.885, -1.253));
    float3 t = exp(-min(airMass, 40.0) * exp(-h / 8.0) * float3(0.06, 0.125, 0.29));
    return t * smoothstep(-1.0, 0.5, elevation);
}
float Haze(float3 p, float3 d)
{
    return 1.0 - exp(-0.12 / max(-dot(d, normalize(p)), 0.06));
}

[numthreads(8, 8, 1)]
void Main(uint3 id : SV_DispatchThreadID)
{
    uint2 pixel = id.xy + uint2(0, (uint)TargetSize.w);
    if (pixel.x >= (uint)TargetSize.x || pixel.y >= (uint)TargetSize.y)
    {
        return;
    }
    // User.xy: the part of the view drawn (its middle, -1..1), User.z: how many times larger (0: all of it).
    float2 ndc = (pixel + 0.5) / TargetSize.xy * float2(2, -2) + float2(-1, 1);
    float larger = max(User.z, 1.0);
    ndc = ndc / larger + User.xy;
    float3 d = normalize(Forward.xyz + (Right.xyz * ndc.x * TargetSize.x / TargetSize.y + Up.xyz * ndc.y) * Camera.w);
    float3 o = Camera.xyz;
    const float3 hazeColor = float3(0.38, 0.52, 0.7);
    float2 ground = PcSphere(o, d, PC_RADIUS), lowest = PcSphere(o, d, PC_RADIUS + 0.15), shell = PcSphere(o, d, PC_RADIUS + PC_TOP);
    bool hitsGround = ground.x <= ground.y && ground.x > 0.0;
    float3 background = float3(0.02, 0.04, 0.1);
    if (hitsGround)
    {
        float3 g = o + d * ground.x;
        background = lerp(float3(0.012, 0.045, 0.1) * 3.0 * (0.25 + saturate(dot(g / PC_RADIUS, Sun.xyz)) * SunThroughAir(g)), float3(0.3, 0.45, 0.65), Haze(g, d));
    }
    float to = min(shell.y, hitsGround ? ground.x : 1.0e9);
    to = lowest.x <= lowest.y && lowest.x > 0.0 ? min(to, lowest.x) : to;
    float from = Forward.w > PC_TOP ? (shell.x <= shell.y ? max(shell.x, 0.0) : 1e9) : 0.0;
    const float footPerKm = User.w > 0.0 ? User.w : 2.0 * Camera.w / TargetSize.y;
    float4 tops = PcFindTops(o, d, from, to, footPerKm);
    FPcRay ray = PcLitTops(o, d, tops, footPerKm);
    float3 color = lerp(ray.color, hazeColor * (1.0 - ray.through), ray.distance > 0.0 ? Haze(o + d * ray.distance, d) : 0.0);
    float through = ray.through;
    float2 sheet = PcSphere(o, d, PC_RADIUS + kPcHigh);
    [branch] if (Forward.w > kPcHigh && sheet.x <= sheet.y && sheet.x > 0.0)
    {
        float4 h = PcHighClouds(o + d * sheet.x, d, sheet.x * footPerKm, float3(0.3, 0.42, 0.64) * 0.75);
        color = h.rgb + color * (1.0 - h.a);
        through *= 1.0 - h.a;
    }
    float3 result = (color + background * through) * Sun.w;
    if (K0.x > 0.5)
    {
        result = K0.x < 1.5 ? float3(tops.z, tops.w, 0.0) : ray.steps / 80.0;
    }
    Target[pixel] = float4(result, 1.0);
}
