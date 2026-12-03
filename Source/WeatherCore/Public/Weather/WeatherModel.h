// WeatherCore: Earth's weather as a pure function of time.
//
// No state is integrated, so time warp, saves and jumps in time all give the same
// sky. The weather at (latitude, longitude, UT) is built from:
//  - the climate belts for the season and the hour (the Sun's subsolar point): the
//    rain belt (ITCZ) following the thermal equator, further over continents;
//    clear subtropical highs, with stratocumulus decks over cool eastern oceans;
//    the mid-latitude storm tracks; low polar stratus; afternoon convection over
//    land; morning fog on cool coasts;
//  - storms from a hashed schedule per basin: extratropical cyclones drifting east
//    and poleward with their comma clouds (warm-front shield, cold-front line of
//    cumulonimbus, comma head, dry slot, open cells behind), and tropical cyclones
//    in season (eye, eyewall, spiral bands, cirrus canopy) that recurve and decay
//    over land and cold water;
//  - noise that drifts east with the wind and is re-seeded every few hours,
//    cross-fading, so cloud patterns move and evolve without popping.
//
// The result is four cloud layers per point: low cover (stratus, stratocumulus,
// cumulus), convective depth (0 flat stratus .. 1 cumulonimbus to the
// tropopause), mid cover (altostratus, altocumulus, nimbostratus) and high cover
// (cirrus, cirrostratus, anvils), plus wind, precipitation and the cloud base.
#pragma once

#include "Weather/Climate.h"
#include "Weather/WeatherApi.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace weather {

struct WeatherSample {
    double low = 0.0;          // cover, 0..1
    double convective = 0.0;   // depth of the low clouds, 0 (stratus) .. 1 (cumulonimbus)
    double mid = 0.0;          // cover, 0..1
    double high = 0.0;         // cover, 0..1
    double windEast = 0.0;     // m/s at the steering level (about 5 km), for cloud drift and cirrus streaks
    double windNorth = 0.0;
    double surfaceWind = 0.0;  // m/s, speed at the surface (sea roughness)
    double precipitation = 0.0;  // 0..1
    double cloudBase = 1.0;    // km above the ground, low clouds

    double TotalCover() const { return 1.0 - (1.0 - low) * (1.0 - mid) * (1.0 - high); }
};

enum class StormKind { Extratropical, Tropical };

struct Storm {
    StormKind kind = StormKind::Extratropical;
    uint64_t id = 0;
    double latitude = 0.0;   // deg, centre now
    double longitude = 0.0;
    double intensity = 0.0;  // 0..1 (tropical: depression .. category 5)
    double radius = 1000.0;  // km: the comma, or the cirrus canopy
    double age = 0.0;        // 0..1 through its life
    double genesis = 0.0;    // UT, s
};

// The middle of a tropical cyclone, finer than the maps resolve: an overcast shield around an eye.
struct CycloneCore {
    double reach = 0.0;  // km from the centre to the shield's edge; 0: not organised enough for one
    double eye = 0.0;    // km: its radius at the sea; 0: closed
};
WEATHERCORE_API CycloneCore CoreOf(const Storm& storm);

struct WeatherSettings {
    uint64_t seed = 20261201;
    double noiseWindow = 8.0 * 3600.0;  // s: cloud patterns are re-seeded and cross-faded over this
};

// Everything that depends only on the time: the Sun and the storms.
struct WeatherContext {
    double ut = 0.0;
    double subsolarLatitude = 0.0;   // deg
    double subsolarLongitude = 0.0;  // deg
    double dayOfYear = 0.0;          // 0 at 1 January
    std::vector<Storm> storms;
};

// Map encoding (equirectangular, row 0 at the north edge, column 0 at -180):
//   A: R low cover, G convective depth, B mid cover, A high cover
//   B: R east wind, G north wind (0.5 + m/s / 80), B precipitation, A cloud base (km / 4)
class WeatherModel {
public:
    WEATHERCORE_API explicit WeatherModel(std::shared_ptr<const ClimateGrid> climate, WeatherSettings settings = {});

    WEATHERCORE_API WeatherContext MakeContext(double ut) const;
    WEATHERCORE_API std::vector<Storm> StormsAt(double ut) const;
    WEATHERCORE_API WeatherSample Sample(double latitudeDeg, double longitudeDeg, const WeatherContext& context) const;
    WEATHERCORE_API WeatherSample Sample(double latitudeDeg, double longitudeDeg, double ut) const;

    // Rows [rowBegin, rowEnd) of the two RGBA8 maps (width x height texels, 4 bytes each).
    WEATHERCORE_API void BuildMapRows(const WeatherContext& context, int width, int height, int rowBegin, int rowEnd,
        uint8_t* mapA, uint8_t* mapB) const;
    WEATHERCORE_API void BuildMaps(double ut, int width, int height, std::vector<uint8_t>& mapA, std::vector<uint8_t>& mapB) const;

    // Subsolar point (deg) at UT.
    WEATHERCORE_API static void Subsolar(double ut, double& latitudeDeg, double& longitudeDeg);
    // Tropopause height (km) at a latitude: cumulonimbus tops and cirrus.
    WEATHERCORE_API static double TropopauseKm(double latitudeDeg);

    const ClimateGrid& Climate() const { return *climate_; }
    const WeatherSettings& Settings() const { return settings_; }

private:
    double EvolvingNoise(double latitudeDeg, double longitudeDeg, double ut, double frequency, int octaves, uint64_t salt,
        double windEast, double stretchNorth = 1.0) const;

    std::shared_ptr<const ClimateGrid> climate_;
    WeatherSettings settings_;
};

}  // namespace weather
