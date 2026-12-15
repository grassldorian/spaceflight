// Ported from SebLague/Solar-System (MIT), see Noise.h and ThirdParty/SebLague/NOTICE.md.
#include "Terrain/Noise.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace terrain {

namespace {

double Mod289(double x) { return x - std::floor(x / 289.0) * 289.0; }

// The shader's permutation ((34 x + 1) x mod 289) and gradients only ever see whole numbers:
// tables give the same values several times faster. (SimplexNoise is most of the time a
// terrain chunk takes.) Sums of two permuted values and a step reach 577.
struct SimplexTables {
    std::array<int, 578> permute;
    std::array<astro::Vec3d, 289> gradient;

    SimplexTables() {
        for (int x = 0; x < 578; ++x) {
            permute[static_cast<size_t>(x)] = ((x * 34 + 1) * x) % 289;
        }
        for (int p = 0; p < 289; ++p) {
            // 7x7 points over a square, mapped onto an octahedron.
            const double j = p % 49;
            const double xq = std::floor(j / 7.0);
            const double yq = std::floor(j - 7.0 * xq);
            const double x = (xq * 2.0 + 0.5) / 7.0 - 1.0;
            const double y = (yq * 2.0 + 0.5) / 7.0 - 1.0;
            const double h = 1.0 - std::fabs(x) - std::fabs(y);
            const double sh = h <= 0.0 ? -1.0 : 0.0;
            const double sx = std::floor(x) * 2.0 + 1.0;
            const double sy = std::floor(y) * 2.0 + 1.0;
            gradient[static_cast<size_t>(p)] = astro::Vec3d(x + sx * sh, y + sy * sh, h).Normalized();
        }
    }
};
const SimplexTables kSimplex;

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
    const astro::Vec3d i{std::floor(v.x + s), std::floor(v.y + s), std::floor(v.z + s)};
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
    const int ix = static_cast<int>(Mod289(i.x)), iy = static_cast<int>(Mod289(i.y)), iz = static_cast<int>(Mod289(i.z));
    const int oz[4] = {0, static_cast<int>(i1.z), static_cast<int>(i2.z), 1};
    const int oy[4] = {0, static_cast<int>(i1.y), static_cast<int>(i2.y), 1};
    const int ox[4] = {0, static_cast<int>(i1.x), static_cast<int>(i2.x), 1};

    double result = 0.0;
    for (int k = 0; k < 4; ++k) {
        const double m = 0.6 - astro::Dot(corners[k], corners[k]);
        if (m <= 0.0) {
            continue;
        }
        const int pz = kSimplex.permute[static_cast<size_t>(iz + oz[k])];
        const int py = kSimplex.permute[static_cast<size_t>(pz + iy + oy[k])];
        const int p = kSimplex.permute[static_cast<size_t>(py + ix + ox[k])];
        const double m2 = m * m;
        result += m2 * m2 * astro::Dot(corners[k], kSimplex.gradient[static_cast<size_t>(p)]);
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

uint32_t GullyHash(int32_t x, int32_t y, int32_t z, uint32_t salt) {
    // lowbias32 (Chris Wellons) over the cell's coordinates: the shader does the same in 32 bits.
    uint32_t h = static_cast<uint32_t>(x) * 73856093u ^ static_cast<uint32_t>(y) * 19349663u ^ static_cast<uint32_t>(z) * 83492791u ^
                 salt * 2654435761u;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}

double ErosionNoise(const astro::Vec3d& p, const astro::Vec3d& up, const astro::Vec3d& slope, const ErosionSettings& s, double featureSize,
                    ErosionState* outState) {
    constexpr double kTau = 6.28318530717958647692;
    astro::Vec3d along = slope - up * astro::Dot(slope, up);
    double sum = 0.0;
    double amplitude = s.amplitude;
    double wavelength = s.wavelength;
    for (int octave = 0; octave < s.octaves; ++octave) {
        const double weight = OctaveWeight(wavelength, featureSize);
        const double length = along.Length();
        if (weight <= 0.0 || length < 1e-9) {
            break;
        }
        const astro::Vec3d across = astro::Cross(up, along) / length;  // along the ground, across the slope
        double value = 0.0, rate = 0.0;  // rate: change of value per metre across the slope
        if (s.gridded) {
            // Keep in step with GullyOctaves in TERRAIN_HLSL (Tools/Content/make_assets.py).
            const astro::Vec3d q = p / wavelength;
            const astro::Vec3d cell(std::floor(q.x), std::floor(q.y), std::floor(q.z));
            const astro::Vec3d f = q - cell;
            const double wx = f.x * f.x * (3.0 - 2.0 * f.x), wy = f.y * f.y * (3.0 - 2.0 * f.y), wz = f.z * f.z * (3.0 - 2.0 * f.z);
            const uint32_t salt = s.seed * 977u + static_cast<uint32_t>(octave);
            for (int corner = 0; corner < 8; ++corner) {
                const int dx = corner & 1, dy = (corner >> 1) & 1, dz = corner >> 2;
                const double w = (dx ? wx : 1.0 - wx) * (dy ? wy : 1.0 - wy) * (dz ? wz : 1.0 - wz);
                const uint32_t h = GullyHash(static_cast<int32_t>(cell.x) + dx, static_cast<int32_t>(cell.y) + dy, static_cast<int32_t>(cell.z) + dz, salt);
                const double t = astro::Dot(f - astro::Vec3d(dx, dy, dz), across) + static_cast<double>(h >> 8) * (1.0 / 16777216.0);
                // x from -1 to 1 across a stripe: crests at its edges, the gully in its middle.
                const double x = 2.0 * (t - std::floor(t)) - 1.0;
                const double round = 2.0 * x * x - 1.0, roundRate = 8.0 * x;
                const double sharp = 2.0 * std::fabs(x) - 1.0, sharpRate = x > 0.0 ? 4.0 : -4.0;
                value += w * (round + s.sharpness * (sharp - round));
                rate += w * (roundRate + s.sharpness * (sharpRate - roundRate)) / wavelength;
            }
        } else {
            const astro::Vec3d q = p / wavelength + SeedOffset(s.seed + static_cast<uint32_t>(octave));
            const astro::Vec3d cell(std::floor(q.x), std::floor(q.y), std::floor(q.z));
            const astro::Vec3d f = q - cell;
            const double wx = f.x * f.x * (3.0 - 2.0 * f.x), wy = f.y * f.y * (3.0 - 2.0 * f.y), wz = f.z * f.z * (3.0 - 2.0 * f.z);
            for (int corner = 0; corner < 8; ++corner) {
                const int dx = corner & 1, dy = (corner >> 1) & 1, dz = corner >> 2;
                const double w = (dx ? wx : 1.0 - wx) * (dy ? wy : 1.0 - wy) * (dz ? wz : 1.0 - wz);
                const uint64_t h = HashCell(static_cast<int64_t>(cell.x) + dx, static_cast<int64_t>(cell.y) + dy, static_cast<int64_t>(cell.z) + dz,
                                            s.seed * 977u + static_cast<uint64_t>(octave));
                // A wave across the slope: rounded (cosine) or with sharp crests and V-shaped gullies (triangle).
                const double t = astro::Dot(f - astro::Vec3d(dx, dy, dz), across) + Unit(h, 0);
                const double round = std::cos(kTau * t), roundRate = -std::sin(kTau * t) * kTau;
                const double fraction = t - std::floor(t);
                const double sharp = 4.0 * std::fabs(fraction - 0.5) - 1.0, sharpRate = fraction > 0.5 ? 4.0 : -4.0;
                value += w * (round + s.sharpness * (sharp - round));
                rate += w * (roundRate + s.sharpness * (sharpRate - roundRate)) / wavelength;
            }
        }
        sum += value * amplitude * weight;
        along = along + across * (s.steer * rate * amplitude * weight);  // the gully's own sides steer the finer ones
        amplitude *= s.persistence;
        wavelength *= 0.5;
    }
    if (outState) {
        outState->along = along;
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
