// CloudLab for the reentry glow: draws Shaders/Public/Reentry.ush round a craft's map (reentry.py: the map and the
// craft's sections are packed as floats into the second noise volume).
// u0: which way the camera looks from (deg round the flow, 0: side on), u1: time (s), u2: steps, u3: background (0 space, 1 day sky)
// cloud params: Cloud.x strength, March... see Main
Texture3D ShapeNoise : register(t0);
Texture3D Packed : register(t1);
SamplerState Wrap : register(s0);
RWTexture2D<float4> Target : register(u0);
cbuffer Constants : register(b0)
{
    float4 Camera, Forward, Right, Up, Sun, March, Light, Cloud, Noise, Wind, TargetSize, User, Cyclone;
};
float Raw(int i)
{
    uint4 b = (uint4)round(Packed.Load(int4(i & 63, (i >> 6) & 63, i >> 12, 0)) * 255.0);
    return asfloat(b.x | (b.y << 8) | (b.z << 16) | (b.w << 24));
}
float3 Raw3(int i) { return float3(Raw(i), Raw(i + 1), Raw(i + 2)); }
float4 Cell(int y, int z)
{
    int i = 64 + 4 * (clamp(z, 0, (int)Raw(17) - 1) * (int)Raw(17) + clamp(y, 0, (int)Raw(17) - 1));
    return float4(Raw(i), Raw(i + 1), Raw(i + 2), Raw(i + 3));
}
float4 Map(float2 uv)
{
    float2 p = clamp(uv * Raw(17) - 0.5, 0.0, Raw(17) - 1.0);
    int2 i = (int2)floor(p);
    float2 f = p - i;
    return lerp(lerp(Cell(i.x, i.y), Cell(i.x + 1, i.y), f.x), lerp(Cell(i.x, i.y + 1), Cell(i.x + 1, i.y + 1), f.x), f.y);
}
#define PSR_DECLARE
#define PSR_PASS
#define PSR_MAP(uv) Map(uv)
#define PSR_NOISE(p) ShapeNoise.SampleLevel(Wrap, p, 0.0)
@CLOUDS@

// The craft itself, from its sections (truncated cones and discs): distance along the ray, its normal.
bool Craft(float3 o, float3 d, out float tBest, out float3 normal)
{
    tBest = 1e30;
    normal = 0.0;
    int count = (int)Raw(20000);
    [loop] for (int k = 0; k < count; k++)
    {
        float3 a = Raw3(20001 + 8 * k), b = Raw3(20005 + 8 * k);
        float ra = Raw(20004 + 8 * k), rb = Raw(20008 + 8 * k);
        float h = b.z - a.z;
        if (abs(h) < 1e-5)
        {
            float t = (a.z - o.z) / d.z;
            float2 p = o.xy + t * d.xy - a.xy;
            if (t > 0.0 && t < tBest && dot(p, p) <= pow(max(ra, rb), 2.0)) { tBest = t; normal = float3(0, 0, d.z > 0.0 ? -1 : 1); }
            continue;
        }
        float m = (rb - ra) / h;
        float2 q = o.xy - a.xy;
        float r0 = ra + m * (o.z - a.z);
        float A = dot(d.xy, d.xy) - m * m * d.z * d.z;
        float B = 2.0 * (dot(q, d.xy) - m * d.z * r0);
        float C = dot(q, q) - r0 * r0;
        float disc = B * B - 4.0 * A * C;
        if (disc < 0.0) continue;
        for (int e = -1; e <= 1; e += 2)
        {
            float t = (-B + e * sqrt(disc) * (A > 0 ? 1 : -1)) / (2.0 * A);
            float z = o.z + t * d.z;
            if (t > 0.0 && t < tBest && z >= min(a.z, b.z) && z <= max(a.z, b.z) && ra + m * (z - a.z) >= 0.0)
            {
                tBest = t;
                normal = normalize(float3(q + t * d.xy, -m * (ra + m * (z - a.z))));
            }
        }
    }
    return tBest < 1e29;
}

[numthreads(8, 8, 1)]
void Main(uint3 id : SV_DispatchThreadID)
{
    uint2 pixel = id.xy + uint2(0, (uint)TargetSize.w);
    uint frame = (uint)TargetSize.z;
    if (pixel.x >= (uint)TargetSize.x || pixel.y >= (uint)TargetSize.y) return;
    float2 aa = frac(float2(frame * 0.7548777, frame * 0.5698403)) - 0.5;
    float2 uv = ((pixel + 0.5 + aa) / TargetSize.xy - 0.5) * float2(TargetSize.x / TargetSize.y, 1.0);
    FPSReentry P;
    P.Half = float2(Raw(0), Raw(1));
    P.Length = Raw(2);
    P.Thick = Raw(3);
    float reach = Raw(4);
    P.Strength = Cloud.x;
    P.Wake = (6.0 * P.Thick + 0.4 * (P.Length + 2.0 * reach)) * (2.0 + 2.2 * min(P.Strength, 3.0));
    P.Seed = 0.37;
    P.Time = User.y;
    // As PlanetSimFx::ReentryLook has them.
    float v = Cloud.y;   // 0: low orbit, 1: return from the Moon
    float s1 = saturate(P.Strength);
    P.HotColor = lerp(lerp(float3(1.0, 0.42, 0.40), float3(1.0, 0.72, 0.42), s1), float3(1.0, 0.82, 0.86), v);
    P.MidColor = lerp(lerp(float3(1.0, 0.24, 0.26), float3(1.0, 0.36, 0.09), s1), float3(1.0, 0.40, 0.30), v);
    P.WakeColor = lerp(lerp(float3(1.0, 0.20, 0.30), float3(1.0, 0.27, 0.08), s1), float3(0.95, 0.30, 0.42), v);
    float bright = Cloud.z * pow(max(P.Strength, 0.0), 0.65);

    // The camera goes round the craft in the flow's frame, looking at its middle.
    float yaw = User.x * 0.0174533, pitch = Cloud.w * 0.0174533;
    float far = March.y > 0.0 ? March.y : 8.0;
    float size = max(P.Length * abs(cos(yaw)), 2.0 * reach) + 2.0 * P.Thick;
    float3 at = float3(0.5 * P.Length + March.x * P.Thick, 0.0, 0.0);
    float3 way = float3(sin(yaw) * cos(pitch), sin(pitch), -cos(yaw) * cos(pitch));
    float3 eye = at + way * (far * size);
    float3 f = -way;
    float3 r = normalize(cross(f, float3(0.0, 1.0, 0.0)));
    float3 u = cross(r, f);
    float show = March.z > 0.0 ? March.z : 1.6;
    float3 d = normalize(f * far * size + (r * uv.x - u * uv.y) * show * size);
    if (dot(r, float3(1, 0, 0)) < 0.0 && abs(User.x) < 1.0) d = d;

    float3 day = lerp(float3(0.30, 0.42, 0.60), float3(0.75, 0.8, 0.85), smoothstep(0.45, 0.6, PSR_NOISE(float3(uv * 0.8, 0.4)).r));
    float3 color = User.w > 0.5 ? day * 0.8 : float3(0.004, 0.006, 0.012) + 0.05 * float3(0.2, 0.4, 1.0) * smoothstep(0.1, 0.5, uv.y);
    // Into craft space and back: across, other, downstream.
    float3 ex = Raw3(5), ey = Raw3(8), ez = Raw3(11), origin = Raw3(14);
    float3 oc = origin + ex * eye.x + ey * eye.y + ez * eye.z;
    float3 dc = ex * d.x + ey * d.y + ez * d.z;
    float tHull;
    float3 normal;
    if (Craft(oc, dc, tHull, normal))
    {
        float3 sun = normalize(float3(0.4, -0.6, 0.5));
        float lit = saturate(dot(normal, sun));
        float flow = saturate(dot(normal, -ex));
        color = 0.75 * (0.9 * lit + 0.04) + P.MidColor * bright * 0.10 * flow;
        color += flow > 0.6 ? P.MidColor * 1.5 * s1 : 0.0;
    }
    float t0, t1;
    if (PSRBox(P, eye, d, t0, t1))
    {
        float jitter = frac(52.9829189 * frac(dot(float2(pixel) + 5.588238 * (frame % 8), float2(0.06711056, 0.00583715))));
        t0 = max(t0, 0.0);
        t1 = min(t1, tHull);
        if (t1 > t0)
        {
            float4 glow = PlanetSimReentry(P, eye, d, t0, t1, User.z > 0.0 ? (int)User.z : 20, jitter - 0.5);
            color = color * (1.0 - glow.a) + bright * glow.rgb;
        }
    }
    Target[pixel] = (frame == 0 ? 0.0 : Target[pixel]) + float4(color * Sun.w, 1.0);
}
