// CloudLab for the aurora: draws Shaders/Public/Aurora.ush over a dark Earth and stars.
//   python -I Tools/CloudLab/cloudlab.py --lab aurora.hlsl --clouds Shaders/Public/Aurora.ush aurora
// u0: activity, u1: time (s), u2: steps, u3: brightness
Texture3D ShapeNoise : register(t0);
SamplerState Wrap : register(s0);
RWTexture2D<float4> Target : register(u0);

cbuffer Constants : register(b0)
{
    float4 Camera, Forward, Right, Up, Sun, March, Light, Cloud, Noise, Wind, TargetSize, User, Cyclone;
};

@CLOUDS@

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
    float2 ndc = (pixel + 0.5 + aa) / TargetSize.xy * float2(2, -2) + float2(-1, 1);
    float3 d = normalize(Forward.xyz + (Right.xyz * ndc.x * TargetSize.x / TargetSize.y + Up.xyz * ndc.y) * Camera.w);
    float3 o = Camera.xyz;
    const float earth = 6371.0;
    float2 ground = PSASphere(o, d, earth);
    bool hits = ground.x <= ground.y && ground.x > 0.0;
    float3 color = hits ? float3(0.002, 0.003, 0.005) : float3(0.0015, 0.002, 0.004);
    float3 cell = floor(d * 160.0);
    float star = frac(sin(dot(cell, float3(12.9898, 78.233, 37.719))) * 43758.5453);
    if (!hits && star > 0.9985)
    {
        color += 0.3 * smoothstep(0.35, 0.0, length(frac(d * 160.0) - 0.5));
    }
    const float3 pole = float3(0.0480, -0.1543, 0.9869);  // 80.7 N, 72.7 W
    float jitter = frac(52.9829189 * frac(dot(float2(pixel) + 5.588238 * (frame % 64), float2(0.06711056, 0.00583715))));
    float bright = User.w > 0.0 ? User.w : 1.0;
    color += bright * PlanetSimAurora(o, d, 1e6, earth, pole, Sun.xyz, User.y, User.x, User.z > 0.0 ? User.z : 24.0, jitter, 2.0 * Camera.w / TargetSize.y, ShapeNoise, Wrap);
    color += bright * 0.1 * PSAAirglow(o, d, hits ? ground.x : 1e6, earth, Sun.xyz);
    Target[pixel] = (frame == 0 ? 0.0 : Target[pixel]) + float4(color * Sun.w, 1.0);
}
