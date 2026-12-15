// The offline lab round the clouds near the camera: CloudLab's sky and sea, and the passes as
// gridlab.cpp runs them. The clouds themselves are the game's: Shaders/Private/CloudGrid.ush,
// which gridlab.py puts in below.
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
SamplerState PcWrap : register(s0);
SamplerState PcLatLon : register(s1);
SamplerState PcClamp : register(s2);
RWTexture3D<float2> OutGrid : register(u0);
RWTexture3D<float> OutNear : register(u0);
RWTexture2D<float4> Target : register(u0);

cbuffer Constants : register(b0)
{
    float4 Camera, Forward, Right, Up, Sun, MarchOld, LightOld, CloudOld, Noise, Wind, TargetSize, User, Cyclone;
    float4 PcCamera, PcSun, PcGrid, PcGrid2, PcEast[6], PcNorth[6], PcZenith[6], PcBox[6], PcToBody[3];
    float4 Making;  // x: the level being made
    float4 K0, K1, K2;
};

float3 SunThroughAir(float3 p);
float3 PcSunlight(float3 p)
{
    return 12.0 * SunThroughAir(p);
}
float3 PcDusk(float3 p)
{
    return 1.0;
}
float4 PcAir(float3 d, float t)
{
    return float4(0.0, 0.0, 0.0, 1.0);
}

static const float4 PcCyclone = @CYCLONE@;  // (gridlab.py: CLOUDLAB_CYCLONE)
float3 PcFlashLight(float3 p)
{
    return 0.0;
}
@CLOUDS@

[numthreads(8, 8, 4)]
void Fill(uint3 id : SV_DispatchThreadID)
{
    // Columns, each in four parts.
    int level = (int)Making.x;
    float cell = PcCell(level), part = PcGrid.y / 4.0;
    FPcColumn column = PcColumnOf(normalize(PcCellPlace(uint3(id.xy, 0), level, float3(PcGrid.x, PcGrid.x, PcGrid.y))), cell);
    uint end = (uint)((id.z + 1.0) * part);
    [loop]
    for (uint z = (uint)(id.z * part); z < end; ++z)
    {
        OutGrid[uint3(id.x, id.y + (uint)(PcSlot(level) * PcGrid.x), z)] = PcCloudIn(column, PcHeightOf((z + 0.5) / PcGrid.y), cell);
    }
}
[numthreads(8, 8, 4)]
void NearStart(uint3 id : SV_DispatchThreadID)
{
    OutNear[id] = PcNearStart(id, (int)Making.x);
}
[numthreads(8, 8, 4)]
void NearX(uint3 id : SV_DispatchThreadID)
{
    OutNear[id] = PcNearX(id, (int)Making.x, PcGaps);
}
[numthreads(8, 8, 4)]
void NearY(uint3 id : SV_DispatchThreadID)
{
    OutNear[id] = PcNearY(id, (int)Making.x, PcGaps);
}
[numthreads(8, 8, 4)]
void NearZ(uint3 id : SV_DispatchThreadID)
{
    OutNear[uint3(id.x, id.y + (uint)(PcSlot((int)Making.x) * PcGrid.x * 0.5), id.z)] = PcNearZ(id, PcGaps);
}
[numthreads(8, 8, 4)]
void Light(uint3 id : SV_DispatchThreadID)
{
    int level = (int)Making.x;
    OutGrid[uint3(id.x, id.y + (uint)(PcSlot(level) * PcGrid.x * 0.5), id.z)] = PcLightCell(id, level);
}

// Sky, sea, haze and sunlight: CloudLab's stand-ins (lab.hlsl), so that old and new compare.
float3 SunThroughAir(float3 p)
{
    float r = length(p), h = max(r - PC_RADIUS, 0.0);
    float s = dot(p / r, Sun.xyz);
    float elevation = degrees(asin(s)) + degrees(acos(saturate(PC_RADIUS / r)));
    float airMass = 1.0 / (max(s, 0.0) + 0.15 * pow(max(elevation, 0.0) + 3.885, -1.253));
    float3 t = exp(-min(airMass, 40.0) * exp(-h / 8.0) * float3(0.06, 0.125, 0.29));
    return t * smoothstep(-1.0, 0.5, elevation);
}
float3 SkyColor(float3 p, float3 d)
{
    float h = length(p) - PC_RADIUS;
    float up = dot(d, p / length(p));
    float3 sky = lerp(float3(0.75, 0.95, 1.2), float3(0.12, 0.3, 0.85), pow(saturate(up), 0.45)) * 0.55 * exp(-h / 18.0);
    return sky + 0.25 * exp(-h / 18.0) * PcHenyey(0.8, dot(d, Sun.xyz)) + 1500.0 * smoothstep(0.99998, 0.99999, dot(d, Sun.xyz));
}
float Haze(float3 p, float3 d, float t)
{
    return 1.0 - exp(-min(t / 110.0, 0.12 / max(-dot(d, normalize(p)), 0.06) + (Forward.w > 15.0 ? 0.0 : 1e3)));
}

[numthreads(8, 8, 1)]
void March(uint3 id : SV_DispatchThreadID)
{
    uint2 pixel = id.xy + uint2(0, (uint)TargetSize.w);
    if (pixel.x >= (uint)TargetSize.x || pixel.y >= (uint)TargetSize.y)
    {
        return;
    }
    float2 ndc = (pixel + 0.5) / TargetSize.xy * float2(2, -2) + float2(-1, 1);
    float3 d = normalize(Forward.xyz + (Right.xyz * ndc.x * TargetSize.x / TargetSize.y + Up.xyz * ndc.y) * Camera.w);
    float3 o = Camera.xyz;
    const float3 skyLight = float3(0.3, 0.42, 0.64) * 0.75;
    const float3 hazeColor = float3(0.38, 0.52, 0.7);

    float2 ground = PcSphere(o, d, PC_RADIUS);
    bool hitsGround = ground.x <= ground.y && ground.x > 0.0;
    float3 background = SkyColor(o, d);
    if (hitsGround)
    {
        float3 g = o + d * ground.x, n = g / PC_RADIUS;
        float3 sunAt = SunThroughAir(g) * exp(-0.35 * min(PcReadLight(n * (PC_RADIUS + 0.05)).x, 12.0));
        float3 sea = float3(0.012, 0.045, 0.1) * 3.0 * (0.25 + saturate(dot(n, Sun.xyz)) * sunAt);
        sea += 0.02 * SkyColor(g, reflect(d, n)) + sunAt * 0.02 * PcHenyey(0.95, dot(reflect(d, n), Sun.xyz));
        background = lerp(sea, float3(0.3, 0.45, 0.65), Haze(g, d, ground.x));
    }

    float2 shell = PcSphere(o, d, PC_RADIUS + PC_TOP);
    float to = hitsGround ? ground.x : shell.y;
    float from = Forward.w > PC_TOP ? (shell.x <= shell.y ? max(shell.x, 0.0) : 1e9) : 0.0;
    to = min(to, from + 0.46 * PcPlannedCell(PcGrid.z - 1.0) * PcGrid.x);
    const float footPerKm = 2.0 * Camera.w / TargetSize.y;
    FPcRay ray = PcMarch(o, d, from, to, footPerKm, skyLight);
    float3 color = lerp(ray.color, hazeColor * (1.0 - ray.through), Haze(o + d * ray.distance, d, ray.distance));
    float through = ray.through;

    // The high clouds: always behind the lower ones from below, and in front of them from above.
    float2 sheet = PcSphere(o, d, PC_RADIUS + kPcHigh);
    bool under = Forward.w < kPcHigh;
    float at = under ? sheet.y : sheet.x;
    [branch] if (sheet.x <= sheet.y && at > 0.0 && !(under && hitsGround))
    {
        float4 h = PcHighClouds(o + d * at, d, at * footPerKm, skyLight);
        h.rgb = lerp(h.rgb, hazeColor * h.a, Haze(o + d * at, d, at));
        color = under ? color + h.rgb * through : h.rgb + color * (1.0 - h.a);
        through *= 1.0 - h.a;
    }
    float3 result = (color + background * through) * Sun.w;
    if (K0.x > 0.5)
    {
        result = ray.steps / 160.0;
    }
    Target[pixel] = float4(result, 1.0);
}
