// CloudLab's ray marcher: UE's VolumetricCloud.usf in miniature (see cloudlab.cpp).
Texture3D ShapeNoise : register(t0);
Texture3D DetailNoise : register(t1);
Texture2D WeatherMapA : register(t2);
Texture2D WeatherMapB : register(t3);
Texture3D Patterns : register(t4);  // the cloud layer's (CloudVolume.ush reads them)
SamplerState Wrap : register(s0);
SamplerState LatLon : register(s1);
RWTexture2D<float4> Target : register(u0);

cbuffer Constants : register(b0)
{
    float4 Camera, Forward, Right, Up, Sun, March, Light, Cloud, Noise, Wind, TargetSize, User, Cyclone;
};

#define PSC_USER User  // u0..u3: knobs for whatever is being tuned

@CLOUDS@

#if defined(PSV_SCALED)  // the home planet at 1/5, its air 0.65 as tall (radius from cloudlab.py)
#define EarthKm (Wind.w)
#define BottomKm (Wind.w + 0.03)
#define TopKm (Wind.w + 16.85 * kPslHeight)
#else
static const float EarthKm = 6371.0;
static const float BottomKm = EarthKm + 0.05, TopKm = EarthKm + 16.85;
#endif

struct FMedium
{
    float density;
    float twilight;
    float ao;
};

// Whether there may be cloud at p (what UE calls the conservative density), and the medium.
#if defined(PSC_TWO_STAGE)
float PixelKm(float3 p)
{
    return distance(p, Camera.xyz) * Noise.x;
}
float3 Bounds(float3 p)
{
#if defined(PSV_SCALED)
    return PlanetSimCloudShapeScaled(p * 1e5, float3(1, 0, 0), float3(0, -1, 0), float3(0, 0, 1), EarthKm, Noise.w, float3(0, 0, 0), Wind.xyz,
        Cyclone, WeatherMapA, LatLon, WeatherMapB, LatLon, ShapeNoise, Wrap, Patterns, Wrap, PixelKm(p));
#else
    return PlanetSimCloudShape(p * 1e5, float3(1, 0, 0), float3(0, -1, 0), float3(0, 0, 1), EarthKm, float3(0, 0, 0), Wind.xyz,
        Cyclone, WeatherMapA, LatLon, WeatherMapB, LatLon, ShapeNoise, Wrap, PixelKm(p));
#endif
}
#if defined(PSV_SCALED)
#define PlanetSimCloudDetail PlanetSimCloudDetailScaled
#endif
FMedium Medium(float3 p, float3 bounds, float shadowKm)
{
    FMedium m;
    float4 v = PlanetSimCloudDetail(bounds, p * 1e5, float3(1, 0, 0), float3(0, -1, 0), float3(0, 0, 1), EarthKm, Noise.w, float3(0, 0, 0),
        Sun.xyz * float3(1, -1, 1), 1.0, float3(0, 0, 0), 1e6, Cyclone, ShapeNoise, Wrap, DetailNoise, Wrap, PixelKm(p), shadowKm);
    m.density = v.x;
    m.ao = Light.w > 0 ? v.y : -1.0;
    m.twilight = v.w;
    return m;
}
#else
float3 Bounds(float3 p)
{
    return 1.0;
}
FMedium Medium(float3 p, float3 bounds, float shadowKm)
{
    FMedium m;
    float4 v = PlanetSimCloudDensity(p * 1e5, float3(1, 0, 0), float3(0, -1, 0), float3(0, 0, 1), EarthKm, Noise.w, float3(0, 0, 0), Wind.xyz,
        Sun.xyz * float3(1, -1, 1), 1.0, float3(0, 0, 0), 1e6, WeatherMapA, LatLon, WeatherMapB, LatLon, ShapeNoise, Wrap, DetailNoise, Wrap,
        18.0, Noise.y, Noise.z, distance(p, Camera.xyz));
    m.density = v.x;
    m.ao = -1.0;
    m.twilight = v.w;
    return m;
}
#endif

// Distances along the ray to a sphere around the Earth's centre (x > y: missed).
float2 Sphere(float3 o, float3 d, float r)
{
    float b = dot(o, d), c = dot(o, o) - r * r, h = b * b - c;
    if (h < 0.0)
    {
        return float2(1e9, -1e9);
    }
    h = sqrt(h);
    return float2(-b - h, -b + h);
}

float3 SunThroughAir(float3 p)
{
    float r = length(p), h = max(r - EarthKm, 0.0);
    float s = dot(p / r, Sun.xyz);
    float elevation = degrees(asin(s)) + degrees(acos(saturate(EarthKm / r)));
    float airMass = 1.0 / (max(s, 0.0) + 0.15 * pow(max(elevation, 0.0) + 3.885, -1.253));
    float3 t = exp(-min(airMass, 40.0) * exp(-h / 8.0) * float3(0.06, 0.125, 0.29));
    return t * smoothstep(-1.0, 0.5, elevation);
}

float Henyey(float g, float c)
{
    return (1.0 - g * g) / (12.566 * pow(max(1.0 + g * g - 2.0 * g * c, 1e-4), 1.5));
}

float3 SkyColor(float3 p, float3 d)
{
    float h = length(p) - EarthKm;
    float up = dot(d, p / length(p));
    float3 sky = lerp(float3(0.75, 0.95, 1.2), float3(0.12, 0.3, 0.85), pow(saturate(up), 0.45)) * 0.55 * exp(-h / 18.0);
    return sky + 0.25 * exp(-h / 18.0) * Henyey(0.8, dot(d, Sun.xyz)) + 1500.0 * smoothstep(0.99998, 0.99999, dot(d, Sun.xyz));
}

// What the air in front of something at p adds: a haze that thickens with distance near the
// ground, and towards the limb from above it.
float Haze(float3 p, float3 d, float t)
{
    return 1.0 - exp(-min(t / 110.0, 0.12 / max(-dot(d, normalize(p)), 0.06) + (Forward.w > 15.0 ? 0.0 : 1e3)));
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
    float2 ndc = (pixel + 0.5 + aa) / TargetSize.xy * float2(2, -2) + float2(-1, 1);
    float3 d = normalize(Forward.xyz + (Right.xyz * ndc.x * TargetSize.x / TargetSize.y + Up.xyz * ndc.y) * Camera.w);
    float3 o = Camera.xyz;

    // What is behind the clouds.
    float2 ground = Sphere(o, d, EarthKm);
    bool hitsGround = ground.x <= ground.y && ground.x > 0.0;
    float3 background = SkyColor(o, d);
    if (hitsGround)
    {
        float3 g = o + d * ground.x, n = g / EarthKm;
        float3 sea = float3(0.012, 0.045, 0.1) * (0.1 + saturate(dot(n, Sun.xyz))) * 3.0 * SunThroughAir(g);
        sea += 0.02 * SkyColor(g, reflect(d, n)) + SunThroughAir(g) * 0.02 * Henyey(0.95, dot(reflect(d, n), Sun.xyz));
        float haze = Haze(g, d, ground.x);
        background = lerp(sea, float3(0.3, 0.45, 0.65), haze);
    }

    // The stretch of the ray inside the cloud layer.
    float2 top = Sphere(o, d, TopKm), bottom = Sphere(o, d, BottomKm);
    float r = length(o);
    float tMin = 0.0, tMax = 0.0;
    if (r > TopKm)
    {
        tMin = top.x > top.y ? 1e9 : top.x;
        tMax = bottom.x <= bottom.y ? bottom.x : top.y;
    }
    else if (r < BottomKm)
    {
        tMin = bottom.y;
        tMax = hitsGround ? -1.0 : top.y;
    }
    else
    {
        tMax = bottom.x <= bottom.y && bottom.x > 0.0 ? bottom.x : top.y;
    }
    if (tMin < 0.0 || tMin > 1e8)
    {
        tMin = 0.0;
        tMax = -1.0;
    }
    tMax = min(tMax, tMin + March.w);
    float3 color = 0.0;
    float through = 1.0;
#if defined(PSC_TWO_STAGE)
    if (User.w > 0.5)  // the far shell instead
    {
        float2 shell = Sphere(o, d, EarthKm + 8.0);
        tMax = -1.0;
        if (shell.x <= shell.y && shell.x > 0.0)
        {
            float3 p = o + d * shell.x;
            float3 c = PlanetSimCloudShell(p, EarthKm, Noise.w, float3(0, 0, 0), Sun.xyz, 1.0, Cyclone, WeatherMapA, LatLon, ShapeNoise, Wrap, shell.x * Noise.x);
            float3 n = normalize(p);
            color = 0.9 * c.x * c.y * (12.0 / 3.14159 * saturate(dot(n, Sun.xyz)) * SunThroughAir(p) + c.z * float3(0.28, 0.42, 0.68) * 0.75);
            through = 1.0 - c.x;
        }
    }
#endif
    float firstHit = 1e9, weightSum = 0.0, depthSum = 0.0;
    if (tMax > tMin)
    {
        uint steps = (uint)max(2.0, March.x * saturate((tMax - tMin) / March.z));
        float stepKm = (tMax - tMin) / steps;
        float jitter = frac(52.9829189 * frac(dot(float2(pixel) + 5.588238 * (frame % 64), float2(0.06711056, 0.00583715))));
        float t = tMin + jitter * stepKm;
        float c = dot(d, Sun.xyz);
        float phase = lerp(Henyey(0.6, c), Henyey(-0.3, c), 0.5);
        const float iso = 1.0 / 12.566;
        [loop]
        for (uint i = 0; i < steps; ++i)
        {
            float3 p = o + d * t;
            float3 bounds = Bounds(p);
            if (bounds.x <= 0.0)
            {
                i += (uint)March.y - 1;
                t += March.y * stepKm;
                continue;
            }
            FMedium m = Medium(p, bounds, 0.0);
            float extinction = m.density * Cloud.x;  // per metre
            if (extinction > 0.0)
            {
                float optical = 0.0, previous = 0.0;
                [loop]
                for (uint j = 1; j <= (uint)Light.x; ++j)
                {
                    float at = j / Light.x;
                    at *= at;
                    float3 q = p + Sun.xyz * Light.y * 0.5 * (at + previous);
                    float3 b = Bounds(q);
                    if (b.x > 0.0)
                    {
                        optical += Medium(q, b, distance(p, q)).density * (at - previous);
                    }
                    previous = at;
                }
                optical *= Cloud.x * Light.y * 1000.0;
                float h = (length(p) - EarthKm - 0.05) / 16.8;
                float ao = m.ao >= 0.0 ? m.ao : saturate(0.4 + h);
                float3 sunLight = 12.0 * SunThroughAir(p);
                float3 scattered = 0.0;
                float a = 1.0, e = 1.0, g = 1.0;
                for (uint octave = 0; octave < 3; ++octave)
                {
                    scattered += a * exp(-optical * e) * lerp(iso, phase, g) * sunLight;
                    a *= Cloud.y;
                    e *= Cloud.z;
                    g *= Cloud.w;
                }
                scattered += float3(0.28, 0.42, 0.68) * ao * 0.75;
                scattered *= 0.95;
                float stepTransmittance = exp(-extinction * stepKm * 1000.0);
                float absorbed = through * (1.0 - stepTransmittance);
                color += scattered * absorbed;
                depthSum += t * absorbed;
                weightSum += absorbed;
                through *= stepTransmittance;
                if (through < Light.z)
                {
                    break;
                }
            }
            t += stepKm;
        }
    }
    if (weightSum > 0.0)
    {
        float haze = Haze(o + d * (depthSum / weightSum), d, depthSum / weightSum);
        color = lerp(color, float3(0.38, 0.52, 0.7) * weightSum, haze);
    }
    float3 result = (color + background * through) * Sun.w;
    Target[pixel] = (frame == 0 ? 0.0 : Target[pixel]) + float4(result, 1.0);
}
