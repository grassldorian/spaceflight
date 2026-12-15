// CloudLab for the cloud layer (Shaders/Public/CloudLayer.ush): the home planet from above with
// its clouds, the ground from its colour map, the air as in the game. Run with
//   python Tools/CloudLab/cloudlab.py --lab layer.hlsl --clouds "Shaders/Public/Clouds.ush;Shaders/Public/CloudLayer.ush" homelow ...
Texture3D ShapeNoise : register(t0);
Texture3D DetailNoise : register(t1);
Texture2D WeatherMapA : register(t2);
Texture2D WeatherMapB : register(t3);
Texture3D Patterns : register(t4);
Texture2D Ground : register(t5);
SamplerState Wrap : register(s0);
SamplerState LatLon : register(s1);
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
    if (User.x > 3.5 && User.x < 4.5)  // u0=4: nothing (the lab's own cost)
    {
        Target[pixel] = 0.0;
        return;
    }
    float R = Wind.w;
    float2 aa = frac(float2(frame * 0.7548777, frame * 0.5698403)) - 0.5;
    float2 ndc = (pixel + 0.5 + aa) / TargetSize.xy * float2(2, -2) + float2(-1, 1);
    float3 d = normalize(Forward.xyz + (Right.xyz * ndc.x * TargetSize.x / TargetSize.y + Up.xyz * ndc.y) * Camera.w);
    float3 o = Camera.xyz;
    float3 sun = Sun.xyz;
    float pixelAngle = 2.0 * Camera.w / TargetSize.y;
    float haze = 1.0;

    FPslView v;
    v.camera = o;
    v.dir = d;
    v.radius = R;
    v.sun = sun;
    v.drift = 0.0;
    v.time = Noise.w;
    v.cyclone = Cyclone;
    v.pixel = pixelAngle;
    v.steps = March.x;          // samples=: relief steps
    v.shadowSteps = Light.x;    // lightsamples=: shadow steps
    v.haze = haze;
    v.hidden = (int)User.y;     // u1: layers to leave out

    // The ground: colours from the map, lit through the air and the clouds' shadows.
    float2 g = PslSphere(o, d, R);
    bool hitsGround = g.x <= g.y && g.x > 0.0;
    v.tMax = hitsGround ? g.x : 1e9;
    float3 background;
    float3 through;
    if (User.x > 2.5)  // u0=3: the clouds alone, on black (for timing them)
    {
        background = 0.0;
    }
    else if (hitsGround)
    {
        float3 p = o + d * g.x, n = p / R;
        float lat = asin(clamp(n.z, -1.0, 1.0)), lon = atan2(n.y, n.x);
        float foot = PslFoot(g.x, dot(d, n), pixelAngle);
        float lod = log2(max(foot / (2.0 * PSL_PI * R / 4096.0), 1.0));
        float3 albedo = pow(Ground.SampleLevel(LatLon, float2(lon / (2.0 * PSL_PI) + 0.5, 0.5 - lat / PSL_PI), lod).rgb, 2.2);
        float water = saturate((albedo.b - albedo.r - 0.01) * 30.0) * saturate((0.06 - dot(albedo, 0.333)) * 30.0);
        float3 sunlight = PslSunThroughAir(p, sun, R, haze) * PlanetSimCloudShadow(p, v, WeatherMapA, WeatherMapB, LatLon, Patterns, Wrap);
        float3 lit = albedo * (sunlight * saturate(dot(n, sun)) + PslSkyLight(p, sun, R)) / PSL_PI;
        // The sea's glint.
        float3 h = normalize(sun - d);
        float nh = saturate(dot(n, h));
        float rough = 0.06;
        float ggx = rough * rough / (PSL_PI * pow(nh * nh * (rough * rough - 1.0) + 1.0, 2.0));
        float fresnel = 0.02 + 0.98 * pow(1.0 - saturate(dot(-d, n)), 5.0);
        lit += water * sunlight * saturate(dot(n, sun)) * ggx * 0.25 * fresnel / max(dot(-d, n), 0.05);
        lit += water * fresnel * float3(0.3, 0.5, 1.0) * 0.05;
        float3 air = PslAirBetween(o, d, g.x, sun, R, haze, 16, through);
        background = lit * through + air;
    }
    else
    {
        background = PslAirBetween(o, d, 1e9, sun, R, haze, 16, through);
    }
    float4 clouds = (User.x > 1.5 && User.x < 2.5) ? 0.0 : PlanetSimCloudLayer(v, WeatherMapA, WeatherMapB, LatLon, Patterns, Wrap);  // u0=2: no clouds
    float3 result = (clouds.rgb + (1.0 - clouds.a) * background) * 10.0 * Sun.w;
    if (User.x > 0.5 && User.x < 1.5)  // u0=1: the clouds' alpha in red, their colour (unpremultiplied, x10) in green
    {
        result = float3(clouds.a, clouds.rgb.g / max(clouds.a, 1e-3) * 10.0 * 0.25, 0.0);
    }
    if (User.x > 5.5)  // u0=6: kinds: red popcorn, green open cells, blue closed-cell decks (dark: sheets)
    {
        result = PslDebugKinds * clouds.a * 0.5 + 0.02;
    }
    else if (User.x > 4.5)  // u0=5: the debug value (steps): blue 1, green 4, red 10
    {
        result = float3(saturate((PslDebug - 4.0) / 6.0), saturate(PslDebug / 4.0) * (1.0 - saturate((PslDebug - 4.0) / 6.0)), PslDebug > 0.5 ? 0.3 : 0.0) * 3.0;
    }
    Target[pixel] = (frame == 0 ? 0.0 : Target[pixel]) + float4(result, 1.0);
}
