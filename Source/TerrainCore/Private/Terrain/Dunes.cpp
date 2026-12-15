#include "Terrain/Dunes.h"

#include "Terrain/Noise.h"

#include <algorithm>
#include <cmath>

namespace terrain {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDegree = kPi / 180.0;

double Smooth(double edge0, double edge1, double x) {
    const double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

struct Belt {
    double latitude;     // degrees: where the pattern keeps its spacing
    double east, north;  // where the sand goes
};

// The trade winds (towards the west and the equator) and the westerlies (towards the east and
// the pole) of each hemisphere.
constexpr Belt kBelts[4] = {{20.0, -0.92, -0.39}, {-20.0, -0.92, 0.39}, {42.0, 0.95, 0.31}, {-42.0, 0.95, -0.31}};

double BeltWeight(int belt, double latitude) {
    const double hemisphere = Smooth(-4.0, 4.0, latitude);
    const double side = belt % 2 == 0 ? hemisphere : 1.0 - hemisphere;
    const double westerly = Smooth(26.0, 34.0, std::fabs(latitude));
    return side * (belt < 2 ? 1.0 - westerly : westerly);
}

// Crests are lines of whole phase; the phase grows downwind, one a spacing. Round the planet it
// makes a whole number of turns, so that nothing steps where the longitude wraps.
double Phase(const Belt& belt, double latitude, double longitude, double radius, double spacing, double turn) {
    const double c = std::cos(turn), s = std::sin(turn);
    const double east = belt.east * c - belt.north * s, north = belt.east * s + belt.north * c;
    const double around = 2.0 * kPi * radius * std::cos(belt.latitude * kDegree) / spacing;
    return longitude / (2.0 * kPi) * std::round(around * east) + latitude * radius / spacing * north;
}

// A dune's cross-section: t the share of the way from one trough to the next, downwind.
double Profile(double t, double spacing, double height, double slipSlope, double rounding) {
    const double slipWidth = std::min(height / slipSlope, 0.45 * spacing);
    const double along = t * spacing;
    const double x = along / (spacing - slipWidth);
    // The windward side steepens a little towards the crest; the slip face is straight.
    const double windward = height * (x <= 1.0 ? x * (1.25 - 0.25 * x) : 1.0 + 0.75 * (x - 1.0));
    const double slip = (spacing - along) * height / std::max(slipWidth, 1e-6);
    return std::max(SmoothMin(windward, slip, rounding), 0.0);
}

// Seen coarser than it is, a dune is its mean height (about 53% of the crest).
double Prefiltered(double t, double spacing, double height, double slipSlope, double featureSize, double fade) {
    const double mean = 0.53 * height;
    if (fade <= 0.0) {
        return mean;
    }
    const double rounding = std::max(2.0 * featureSize, 0.06 * height);
    return mean + (Profile(t, spacing, height, slipSlope, rounding) - mean) * fade;
}

void LatLon(const astro::Vec3d& d, double& latitude, double& longitude) {
    latitude = std::asin(std::clamp(d.z, -1.0, 1.0));
    longitude = std::atan2(d.y, d.x);
}

}  // namespace

astro::Vec3d DuneWind(const astro::Vec3d& direction) {
    double latitude = 0.0, longitude = 0.0;
    LatLon(direction, latitude, longitude);
    const astro::Vec3d east(-std::sin(longitude), std::cos(longitude), 0.0);
    const astro::Vec3d north(-std::sin(latitude) * std::cos(longitude), -std::sin(latitude) * std::sin(longitude), std::cos(latitude));
    astro::Vec3d wind(0.0, 0.0, 0.0);
    for (int b = 0; b < 4; ++b) {
        wind = wind + (east * kBelts[b].east + north * kBelts[b].north) * BeltWeight(b, latitude / kDegree);
    }
    return wind.Length() > 1e-6 ? wind.Normalized() : east;
}

double DuneHeight(const astro::Vec3d& direction, double radius, double sand, const DuneSettings& settings, double featureSize) {
    if (settings.height <= 0.0 || sand <= settings.minSand) {
        return 0.0;
    }
    const astro::Vec3d p = direction * radius;
    const double seed = 37.0 * (settings.seed % 97u);
    // More sand, higher dunes; where it thins out, separate dunes with bare ground between them.
    const double amount = Smooth(settings.minSand, 0.8, sand);
    const double patches = 0.5 + 0.5 * SimplexNoise(p / 1300.0 + astro::Vec3d(seed, 11.0, 0.0));
    const double cover = std::clamp((patches - (0.7 - 0.9 * sand)) / 0.25, 0.0, 1.0);
    const double vary = 0.65 + 0.7 * (0.5 + 0.5 * SimplexNoise(p / 30000.0 + astro::Vec3d(0.0, seed, 5.0)));
    const double height = settings.height * amount * cover * vary;
    if (height < 0.05) {
        return 0.0;
    }
    // Crests bent into sinuous ridges (in spacings), the small dunes' on their own. Gently: where the
    // bending changed the phase by more than about a third of a spacing per spacing, it squeezed the
    // dunes together and their slip faces grew steeper than sand can stand.
    FractalSettings bend;
    bend.wavelength = 6000.0;
    bend.amplitude = 0.3;
    bend.octaves = 3;
    bend.persistence = 0.4;
    bend.seed = settings.seed + 1;
    FractalSettings sweep = bend;
    sweep.wavelength = 40000.0;
    sweep.amplitude = 0.8;
    sweep.octaves = 2;
    sweep.seed = settings.seed + 2;
    FractalSettings ripple = bend;
    ripple.wavelength = 1500.0;
    ripple.amplitude = 0.2;
    ripple.octaves = 2;
    ripple.seed = settings.seed + 3;
    const double warp = FractalNoise(p, bend, 0.0) + FractalNoise(p, sweep, 0.0);
    const double smallSpacing = settings.spacing / 5.3, smallHeight = 0.14 * height;
    const bool small = featureSize < smallSpacing / 5.0;
    const double smallWarp = small ? FractalNoise(p, ripple, 0.0) : 0.0;
    double latitude = 0.0, longitude = 0.0;
    LatLon(direction, latitude, longitude);
    double total = 0.0;
    for (int b = 0; b < 4; ++b) {
        // Where two belts meet, both patterns at full height: they cross.
        const double weight = Smooth(0.0, 0.5, BeltWeight(b, latitude / kDegree));
        if (weight <= 0.001) {
            continue;
        }
        const double phase = Phase(kBelts[b], latitude, longitude, radius, settings.spacing, 0.0) + warp;
        const double t = phase - std::floor(phase);
        const double bigFade = 1.0 - Smooth(settings.spacing / 10.0, settings.spacing / 3.0, featureSize);
        double h = Prefiltered(t, settings.spacing, height, settings.slipSlope, featureSize, bigFade);
        // The small dunes ride on the windward sides only: the slip faces are bare.
        const double slipStart = 1.0 - std::min(height / settings.slipSlope, 0.45 * settings.spacing) / settings.spacing;
        const double onWindward = Smooth(0.0, 0.06, t) * (1.0 - Smooth(slipStart - 0.08, slipStart - 0.01, t));
        const double meanWindward = slipStart - 0.1;
        const double mask = meanWindward + (onWindward - meanWindward) * bigFade;
        if (small) {
            // The small dunes turned a little against the big ones, as the wind veers over them.
            const double phase2 = Phase(kBelts[b], latitude, longitude, radius, smallSpacing, 0.26) + smallWarp;
            // They come in over some three halvings of the mesh: all at once, its next finer piece stood out with a hard edge.
            const double smallFade = std::clamp(1.0 - std::log2(std::max(featureSize, 1e-3) * 32.0 / smallSpacing) / std::log2(32.0 / 5.0), 0.0, 1.0);
            h += mask * Prefiltered(phase2 - std::floor(phase2), smallSpacing, smallHeight, settings.slipSlope, featureSize, smallFade);
        } else {
            h += mask * 0.53 * smallHeight;
        }
        total = std::max(total, weight * h);
    }
    return total;
}

}  // namespace terrain
