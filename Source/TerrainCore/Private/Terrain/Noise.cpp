// Ported from SebLague/Solar-System (MIT), see Noise.h and ThirdParty/SebLague/NOTICE.md.
#include "Terrain/Noise.h"

#include <algorithm>
#include <cmath>

namespace terrain {

namespace {

double Mod289(double x) { return x - std::floor(x / 289.0) * 289.0; }
double Permute(double x) { return Mod289((x * 34.0 + 1.0) * x); }

uint64_t SplitMix(uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

uint64_t HashCell(int64_t x, int64_t y, int64_t z, uint64_t salt) {
    uint64_t h = SplitMix(static_cast<uint64_t>(x) ^ (salt * 0x632BE59BD9B4E019ull));
    h = SplitMix(h ^ static_cast<uint64_t>(y));
    return SplitMix(h ^ static_cast<uint64_t>(z));
}

// Uniform in [0, 1) from 16 bits of a hash.
double Unit(uint64_t h, int slot) { return static_cast<double>((h >> (slot * 16)) & 0xFFFF) / 65536.0; }

astro::Vec3d SeedOffset(uint32_t seed) {
    const uint64_t h = SplitMix(seed + 1u);
    return {Unit(h, 0) * 1000.0, Unit(h, 1) * 1000.0, Unit(h, 2) * 1000.0};
}

// Weight of an octave of the given wavelength when features below featureSize are dropped.
double OctaveWeight(double wavelength, double featureSize) {
    if (featureSize <= 0.0) {
        return 1.0;
    }
    return std::clamp(wavelength / (2.0 * featureSize) - 1.0, 0.0, 1.0);
}

}  // namespace

double SimplexNoise(const astro::Vec3d& v) {
    constexpr double Cx = 1.0 / 6.0;
    constexpr double Cy = 1.0 / 3.0;

    // First corner
    const double s = (v.x + v.y + v.z) * Cy;
    astro::Vec3d i{std::floor(v.x + s), std::floor(v.y + s), std::floor(v.z + s)};
    const double t = (i.x + i.y + i.z) * Cx;
    const astro::Vec3d x0 = v - i + astro::Vec3d(t, t, t);

    // Other corners: g = step(x0.yzx, x0.xyz), l = 1 - g
    const double gx = x0.x >= x0.y ? 1.0 : 0.0;
    const double gy = x0.y >= x0.z ? 1.0 : 0.0;
    const double gz = x0.z >= x0.x ? 1.0 : 0.0;
    const double lx = 1.0 - gx, ly = 1.0 - gy, lz = 1.0 - gz;
    const astro::Vec3d i1{std::min(gx, lz), std::min(gy, lx), std::min(gz, ly)};
    const astro::Vec3d i2{std::max(gx, lz), std::max(gy, lx), std::max(gz, ly)};
    const astro::Vec3d corners[4] = {x0, x0 - i1 + astro::Vec3d(Cx, Cx, Cx), x0 - i2 + astro::Vec3d(Cy, Cy, Cy),
                                     x0 - astro::Vec3d(0.5, 0.5, 0.5)};

    // Permutations
    i = {Mod289(i.x), Mod289(i.y), Mod289(i.z)};
    const double oz[4] = {0.0, i1.z, i2.z, 1.0};
    const double oy[4] = {0.0, i1.y, i2.y, 1.0};
    const double ox[4] = {0.0, i1.x, i2.x, 1.0};

    double result = 0.0;
    for (int k = 0; k < 4; ++k) {
        const double p = Permute(Permute(Permute(i.z + oz[k]) + i.y + oy[k]) + i.x + ox[k]);
        // Gradients: 7x7 points over a square, mapped onto an octahedron.
        const double j = p - 49.0 * std::floor(p / 49.0);
        const double xq = std::floor(j / 7.0);
        const double yq = std::floor(j - 7.0 * xq);
        const double x = (xq * 2.0 + 0.5) / 7.0 - 1.0;
        const double y = (yq * 2.0 + 0.5) / 7.0 - 1.0;
        const double h = 1.0 - std::fabs(x) - std::fabs(y);
        const double sh = h <= 0.0 ? -1.0 : 0.0;
        const double sx = std::floor(x) * 2.0 + 1.0;
        const double sy = std::floor(y) * 2.0 + 1.0;
        const astro::Vec3d g = astro::Vec3d(x + sx * sh, y + sy * sh, h).Normalized();
        const double m = std::max(0.6 - astro::Dot(corners[k], corners[k]), 0.0);
        const double m2 = m * m;
        result += m2 * m2 * astro::Dot(corners[k], g);
    }
    return 42.0 * result;
}

double FractalNoise(const astro::Vec3d& p, const FractalSettings& s, double featureSize) {
    const astro::Vec3d offset = SeedOffset(s.seed);
    double sum = 0.0;
    double amplitude = s.amplitude;
    double wavelength = s.wavelength;
    for (int octave = 0; octave < s.octaves; ++octave) {
        const double weight = OctaveWeight(wavelength, featureSize);
        if (weight <= 0.0) {
            break;
        }
        sum += SimplexNoise(p / wavelength + offset) * amplitude * weight;
        amplitude *= s.persistence;
        wavelength /= s.lacunarity;
    }
    return sum;
}

double RidgeNoise(const astro::Vec3d& p, const FractalSettings& s, double featureSize, double power, double gain) {
    const astro::Vec3d offset = SeedOffset(s.seed);
    double sum = 0.0;
    double amplitude = s.amplitude;
    double wavelength = s.wavelength;
    double ridgeWeight = 1.0;
    for (int octave = 0; octave < s.octaves; ++octave) {
        const double weight = OctaveWeight(wavelength, featureSize);
        if (weight <= 0.0) {
            break;
        }
        double value = 1.0 - std::fabs(SimplexNoise(p / wavelength + offset));
        value = std::pow(value, power) * ridgeWeight;
        ridgeWeight = std::clamp(value * gain, 0.0, 1.0);
        sum += value * amplitude * weight;
        amplitude *= s.persistence;
        wavelength /= s.lacunarity;
    }
    return sum;
}

double SmoothMin(double a, double b, double k) {
    k = std::max(0.0, k);
    if (k <= 0.0) {
        return std::min(a, b);
    }
    const double h = std::clamp((b - a + k) / (2.0 * k), 0.0, 1.0);
    return a * h + b * (1.0 - h) - k * h * (1.0 - h);
}

double SmoothMax(double a, double b, double k) {
    return -SmoothMin(-a, -b, k);
}

double CraterHeight(const astro::Vec3d& position, double sphereRadius, const CraterSettings& s, double featureSize) {
    if (s.maxRadius <= 0.0) {
        return 0.0;
    }
    const double reachFactor = 1.0 + s.rimWidth + s.smoothness;
    double total = 0.0;
    double radius = s.maxRadius;
    for (int octave = 0; radius >= s.minRadius && radius >= featureSize; ++octave, radius *= 0.5) {
        const double cell = s.cellFactor * radius;
        const double reach = reachFactor * radius * 1.3;  // with size jitter
        const int64_t x0 = static_cast<int64_t>(std::floor((position.x - reach) / cell));
        const int64_t x1 = static_cast<int64_t>(std::floor((position.x + reach) / cell));
        const int64_t y0 = static_cast<int64_t>(std::floor((position.y - reach) / cell));
        const int64_t y1 = static_cast<int64_t>(std::floor((position.y + reach) / cell));
        const int64_t z0 = static_cast<int64_t>(std::floor((position.z - reach) / cell));
        const int64_t z1 = static_cast<int64_t>(std::floor((position.z + reach) / cell));
        const uint64_t salt = (static_cast<uint64_t>(s.seed) << 8) | static_cast<uint64_t>(octave);
        for (int64_t cz = z0; cz <= z1; ++cz) {
            for (int64_t cy = y0; cy <= y1; ++cy) {
                for (int64_t cx = x0; cx <= x1; ++cx) {
                    const uint64_t h = HashCell(cx, cy, cz, salt);
                    if (Unit(h, 3) >= s.probability) {
                        continue;
                    }
                    // A random point in the cell, moved onto the sphere; it counts only if
                    // it stays inside this cell, so every crater has exactly one owner.
                    const astro::Vec3d inCell{(static_cast<double>(cx) + Unit(h, 0)) * cell, (static_cast<double>(cy) + Unit(h, 1)) * cell,
                                              (static_cast<double>(cz) + Unit(h, 2)) * cell};
                    const astro::Vec3d centre = inCell.Normalized() * sphereRadius;
                    if (std::floor(centre.x / cell) != static_cast<double>(cx) || std::floor(centre.y / cell) != static_cast<double>(cy) ||
                        std::floor(centre.z / cell) != static_cast<double>(cz)) {
                        continue;
                    }
                    const uint64_t h2 = SplitMix(h);
                    const double r = radius * (0.7 + 0.6 * Unit(h2, 0));
                    const double x = astro::Distance(position, centre) / r;
                    if (x >= reachFactor) {
                        continue;
                    }
                    const double floorLevel = -(0.35 + 0.45 * Unit(h2, 1));
                    const double freshness = 0.35 + 0.65 * Unit(h2, 2);
                    // Crater shape from SebLague's Craters.cginc.
                    const double cavity = x * x - 1.0;
                    const double rimX = std::min(x - 1.0 - s.rimWidth, 0.0);
                    const double rim = s.rimSteepness * rimX * rimX;
                    double shape = SmoothMax(cavity, floorLevel, s.smoothness);
                    shape = SmoothMin(shape, rim, s.smoothness);
                    total += shape * s.depthRatio * r * freshness;
                }
            }
        }
    }
    return total;
}

}  // namespace terrain
