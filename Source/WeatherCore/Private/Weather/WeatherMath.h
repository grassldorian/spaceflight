// WeatherCore: small functions its files share.
#pragma once

#include "Astro/Vec3d.h"
#include "Terrain/Noise.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace weather {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDegToRad = kPi / 180.0;

inline double Clamp01(double x) { return std::clamp(x, 0.0, 1.0); }

inline double SmoothStep(double a, double b, double x) {
    const double t = Clamp01((x - a) / (b - a));
    return t * t * (3.0 - 2.0 * t);
}

inline double Gauss(double x, double centre, double width) {
    const double d = (x - centre) / width;
    return std::exp(-d * d);
}

inline uint64_t Mix(uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

inline uint64_t Hash(uint64_t a, uint64_t b, uint64_t c = 0, uint64_t d = 0) { return Mix(a ^ Mix(b ^ Mix(c ^ Mix(d)))); }

inline astro::Vec3d Direction(double latitudeDeg, double longitudeDeg) {
    const double lat = latitudeDeg * kDegToRad, lon = longitudeDeg * kDegToRad;
    return {std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat)};
}

inline double Fbm(const astro::Vec3d& p, int octaves) {
    double sum = 0.0, amplitude = 0.5, frequency = 1.0, norm = 0.0;
    for (int i = 0; i < octaves; ++i) {
        sum += amplitude * terrain::SimplexNoise(p * frequency);
        norm += amplitude;
        amplitude *= 0.5;
        frequency *= 2.03;
    }
    return sum / norm;
}

// Zonal wind at the steering level (about 5 km), m/s, positive east. summer is -1 in
// that hemisphere's winter .. 1 in its summer: the jet is stronger and nearer the
// equator in winter.
inline double SteeringWind(double latitudeDeg, double summer) {
    const double a = std::fabs(latitudeDeg);
    const double winter = std::max(0.0, -summer);
    return (15.0 + 10.0 * winter) * Gauss(a, 42.0 + 6.0 * summer, 13.0) - 6.0 * Gauss(a, 0.0, 16.0);
}

inline double SummerFactor(double latitudeDeg, double declinationDeg) {
    return std::clamp((latitudeDeg >= 0.0 ? 1.0 : -1.0) * declinationDeg / 23.44, -1.0, 1.0);
}

// Somewhere else in the noise for every seed.
inline astro::Vec3d NoiseOffset(uint64_t h) {
    return {static_cast<double>(h & 0xFFFF) / 655.36, static_cast<double>((h >> 16) & 0xFFFF) / 655.36, static_cast<double>((h >> 32) & 0xFFFF) / 655.36};
}

}  // namespace weather
