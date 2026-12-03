// CloudLab for engine flames: draws Shaders/Public/Plume.ush, one flame per column, pointing down:
// kerolox, a cluster of nine, methalox, hydrolox, solid, NTO/UDMH.
//   python -I Tools/CloudLab/cloudlab.py --lab plume.hlsl --clouds Shaders/Public/Plume.ush plume
// u0: how bright the background is, u1: time (s), u2: steps, u3: how much of the length to show (0: all)
Texture3D ShapeNoise : register(t0);
SamplerState Wrap : register(s0);
RWTexture2D<float4> Target : register(u0);

cbuffer Constants : register(b0)
{
    float4 Camera, Forward, Right, Up, Sun, March, Light, Cloud, Noise, Wind, TargetSize, User, Cyclone;
};

@CLOUDS@

FPSPlume Case(int kind)
{
    // As PlanetSim::PlumeShape and PlumeLook have it at sea level.
    FPSPlume P = (FPSPlume)0;
    P.R0 = kind == 1 ? 1.83 : 0.52;
    P.R1 = 1.15 * P.R0;
    P.Len = (kind == 4 ? 31.0 : 24.0) * P.R0;
    P.Expo = 1.0;
    P.Rb0 = 1.6 * (1.08 * P.R0 + 0.3 * (P.R1 - P.R0));
    P.Rb1 = 1.6 * 1.05 * P.R1;
    P.Lambda = 5.4 * P.R0;
    P.Cells = kind == 1 ? 4.0 : 4.0;
    P.CellVis = 1.0;
    P.MachDisk = 0.68;
    P.Rj = 0.9 * P.R0;
    P.FlowSpeed = 12.0;
    P.Time = User.y;
    P.Seed = 3.7 + kind;
    P.NozzleRadius = kind == 1 ? 0.46 : P.R0;
    P.RingCount = kind == 1 ? 8.0 : 0.0;
    P.RingRadius = 1.25;
    P.JoinLength = 14.0 * P.NozzleRadius;
    P.Cut = P.Wall = 1e6;
    if (kind <= 1)      { P.FlameColor = float3(1.0, 0.43, 0.1); P.CoreColor = float3(1.0, 0.72, 0.36); P.ShockColor = float3(1.0, 0.78, 0.48); P.FlameK = 5.2; P.ShockK = 4.0; P.Turb = 0.6; P.Soot = 0.75; P.Opaque = 3.0; }
    else if (kind == 2) { P.FlameColor = float3(0.34, 0.34, 1.0); P.CoreColor = float3(0.75, 0.68, 1.0); P.ShockColor = float3(1.0, 0.62, 0.72); P.FlameK = 0.8; P.ShockK = 4.0; P.Turb = 0.4; P.Soot = 0.05; P.Opaque = 0.25; }
    else if (kind == 3) { P.FlameColor = float3(0.32, 0.42, 1.0); P.CoreColor = float3(0.7, 0.76, 1.0); P.ShockColor = float3(1.0, 0.72, 0.5); P.FlameK = 0.25; P.ShockK = 5.0; P.Turb = 0.3; P.Soot = 0.0; P.Opaque = 0.0; }
    else if (kind == 4) { P.FlameColor = float3(1.0, 0.75, 0.45); P.CoreColor = float3(1.0, 0.95, 0.85); P.ShockColor = float3(1.0, 0.9, 0.7); P.FlameK = 5.6; P.ShockK = 0.15; P.Turb = 0.85; P.Soot = 0.3; P.Opaque = 2.0; }
    else                { P.FlameColor = float3(1.0, 0.5, 0.36); P.CoreColor = float3(1.0, 0.78, 0.66); P.ShockColor = float3(1.0, 0.7, 0.55); P.FlameK = 0.8; P.ShockK = 1.2; P.Turb = 0.4; P.Soot = 0.15; P.Opaque = 0.25; }
    return P;
}

[numthreads(8, 8, 1)]
void Main(uint3 id : SV_DispatchThreadID)
{
    uint2 pixel = id.xy + uint2(0, (uint)TargetSize.w);
    uint frame = (uint)TargetSize.z;
    if (pixel.x >= (uint)TargetSize.x || pixel.y >= (uint)TargetSize.y)
    {
        return;
    }
    float2 aa = frac(float2(frame * 0.7548777, frame * 0.5698403)) - 0.5;
    float2 uv = (pixel + 0.5 + aa) / TargetSize.xy;
    int kind = (int)floor(uv.x * 6.0);
    FPSPlume P = Case(kind);
    float show = (User.w > 0.0 ? User.w : 1.0) * 26.0 * P.R0;
    float across = (frac(uv.x * 6.0) - 0.5) * show * (TargetSize.x / 6.0) / TargetSize.y;
    float down = (uv.y - 0.04) * show;
    // From 60 radii away, a little from above.
    float3 o = float3(-6.0 * P.R0, 0.0, -60.0 * P.R0);
    float3 d = normalize(float3(down, across, 0.0) - o);
    float back = User.x > 0.0 ? User.x : 0.3;
    float3 color = back * (0.85 + 0.3 * frac(floor(uv.y * 26.0) * 0.5)) * float3(1.0, 0.97, 0.92);
    if (down < 0.0 && abs(across) < P.R0)
    {
        color = 0.12;
    }
    float t0, t1;
    if (PSPCone(o, d, P.Rb0, (P.Rb1 - P.Rb0) / P.Len, P.Len, t0, t1))
    {
        float jitter = frac(52.9829189 * frac(dot(float2(pixel) + 5.588238 * (frame % 8), float2(0.06711056, 0.00583715))));
        float4 plume = PlanetSimPlume(P, o, d, t0, t1, User.z > 0.0 ? (int)User.z : 8, jitter);
        float bright = 2.4 * (kind == 3 ? 0.45 : kind == 2 ? 0.6 : kind == 4 ? 1.4 : 1.0);
        color = color * (1.0 - plume.a) + bright * plume.rgb;
    }
    Target[pixel] = (frame == 0 ? 0.0 : Target[pixel]) + float4(color * Sun.w, 1.0);
}
