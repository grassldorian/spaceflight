// The clouds as a satellite sees them, straight from above: the game's own columns (CloudMaps.ush), one look per pixel,
// with simple light. For judging how the cloud fields lie, and how much they cover. Run by satellite.py.
//   User.x: how wide the picture is, km (0: the whole planet, by latitude and longitude)
//   User.y: 0 the picture; 1 how much is hidden by the clouds below; 2 by all of them, cirrus too;
//           3 the share a cell of the game's map, User.z km wide, takes as covered (0: the truth)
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
RWTexture2D<float4> Target : register(u0);

cbuffer Constants : register(b0)
{
    float4 Camera, Forward, Right, Up, Sun, MarchOld, LightOld, CloudOld, Noise, Wind, TargetSize, User, Cyclone;
    float4 PcCamera, PcSun, PcGrid, PcGrid2, PcEast[6], PcNorth[6], PcZenith[6], PcBox[6], PcToBody[3];
    float4 Making;
    float4 K0, K1, K2;
};
static const float4 PcCyclone = 0.0;
float3 PcSunlight(float3 p)
{
    return 5.0 * saturate(dot(normalize(p), PcSun.xyz) * 8.0);
}
float3 PcDusk(float3 p)
{
    return 1.0;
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

// x: top, y: how deep inside, z: thick
float3 At(float3 up, float cell)
{
    float4 a = PcLowColumn(up, cell, true), b = PcHighColumn(up, 2.0 * cell);
    float4 m = b.z > 0.0 ? b : a;
    return m.z > 0.0 ? float3(m.x, m.z, a.z > 0.0 && b.z > 0.0 ? max(a.x, b.x) - a.y : m.x - m.y) : float3(0.0, max(a.z, b.z), 0.0);
}

[numthreads(8, 8, 1)]
void Main(uint3 id : SV_DispatchThreadID)
{
    uint2 pixel = id.xy + uint2(0, (uint)TargetSize.w);
    if (pixel.x >= (uint)TargetSize.x || pixel.y >= (uint)TargetSize.y)
    {
        return;
    }
    float2 on = (pixel + 0.5) / TargetSize.xy * float2(2, -2) + float2(-1, 1);
    float3 up;
    float cell;
    if (User.x > 0.0)
    {
        cell = User.x / TargetSize.x;
        on *= 0.5 * User.x * float2(1.0, TargetSize.y / TargetSize.x);
        float left = PC_RADIUS * PC_RADIUS - dot(on, on);
        if (left <= 0.0)
        {
            Target[pixel] = 0.0;
            return;
        }
        up = normalize(PcEast[0].xyz * on.x + PcNorth[0].xyz * on.y + PcZenith[0].xyz * sqrt(left));
    }
    else
    {
        cell = 0.5;
        float lat = on.y * 1.5707963, lon = on.x * 3.14159265;
        up = float3(cos(lat) * cos(lon), cos(lat) * sin(lon), sin(lat));
    }
    float seen = max(cell, 0.1);
    float3 here = At(up, min(seen, 0.5));
    float hidden = saturate(here.y / (0.05 + 0.2 * min(seen, 1.0)));
    if (User.y > 2.5)
    {
        // What a cell of the game's map from above, User.z km wide, takes for its share (MapMipsCS); 0: what is so.
        float inside = PcLowColumn(up, 0.25, true).z;
        float wide = User.z;
        [branch] if (wide > 0.0)
        {
            // How much it changes from one cell to the next.
            float3 east = normalize(cross(float3(0.0, 0.0, 1.0), up)), north = cross(up, east);
            float dx = PcLowColumn(normalize(up * PC_RADIUS + east * wide), 0.25, true).z - inside, dy = PcLowColumn(normalize(up * PC_RADIUS + north * wide), 0.25, true).z - inside;
            wide = User.w > 0.0 ? clamp(User.w * (abs(dx) + abs(dy)), 0.06, min(wide, 1.8)) : min(wide, 1.8);
        }
        Target[pixel] = wide > 0.0 ? saturate(0.5 + inside / wide) : step(0.0, inside);
        return;
    }
    float4 high = PcHighClouds(up * (PC_RADIUS + kPcHigh), -up, min(seen, 2.0), float3(0.3, 0.42, 0.64) * 0.6);
    if (User.y > 0.5)
    {
        Target[pixel] = User.y > 1.5 ? 1.0 - (1.0 - hidden) * (1.0 - high.a) : hidden;
        return;
    }
    float low = saturate(dot(up, PcSun.xyz) * 6.0), lit = 1.0;
    float3 p = up * (PC_RADIUS + here.x);
    [loop]
    for (int i = 1; i <= 6; ++i)
    {
        float far = max(0.35, seen) * i * (1.0 + 0.3 * i);
        float3 q = p + PcSun.xyz * far;
        float3 there = At(normalize(q), min(seen, 0.5));
        lit *= 1.0 - 0.8 * saturate((there.x - (length(q) - PC_RADIUS)) * 1.5) * step(0.0, there.y);
    }
    float dh = max(0.5, seen);
    float3 nx = At(normalize(up * PC_RADIUS + PcEast[0].xyz * dh), min(seen, 0.5)), ny = At(normalize(up * PC_RADIUS + PcNorth[0].xyz * dh), min(seen, 0.5));
    float2 slope = float2(nx.y > 0.0 && here.y > 0.0 ? nx.x - here.x : 0.0, ny.y > 0.0 && here.y > 0.0 ? ny.x - here.x : 0.0) / dh;
    lit *= saturate(0.75 - 0.9 * dot(clamp(slope, -0.8, 0.8), float2(dot(PcSun.xyz, PcEast[0].xyz), dot(PcSun.xyz, PcNorth[0].xyz))));
    float3 sun = float3(1.0, 0.97, 0.92) * low, sky = float3(0.25, 0.34, 0.5) * (0.2 + 0.8 * low);
    float3 sea = float3(0.010, 0.030, 0.075) * (low * lerp(0.45, 1.0, lit) + 0.1) + float3(0.02, 0.05, 0.10) * low;
    float3 cloud = lerp(0.6, 1.05, saturate(0.4 * here.z)) * (0.85 * sun * lit + 0.55 * sky);
    float3 color = lerp(sea, cloud, hidden);
    color = color * (1.0 - high.a) + high.a * (0.8 * sun + 0.5 * sky);
    Target[pixel] = float4(color * 1.1, 1.0);
}
