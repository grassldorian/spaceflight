#include "Weather/WeatherModel.h"

#include "Astro/Constants.h"
#include "Astro/SolarSystem.h"
#include "Weather/AirFlow.h"
#include "WeatherMath.h"

#include <algorithm>
#include <iterator>
#include <cmath>

namespace weather {

namespace {

constexpr double kKmPerDegree = 111.195;
constexpr double kDay = 86400.0;
constexpr double kYearDays = 365.2422;
constexpr double kStep = 3.0 * 3600.0;  // storm track integration step, s

// To [-180, 180).
double WrapDegrees(double a) {
    a = std::fmod(a + 180.0, 360.0);
    if (a < 0.0) a += 360.0;
    return a - 180.0;
}

// To [-12, 12).
double WrapHours(double h) {
    h = std::fmod(h + 12.0, 24.0);
    if (h < 0.0) h += 24.0;
    return h - 12.0;
}

double DayDistance(double a, double b) {
    const double d = std::fabs(std::fmod(a - b, kYearDays));
    return std::min(d, kYearDays - d);
}

struct Rng {
    uint64_t state;
    double Next() {
        state = Mix(state);
        return static_cast<double>(state >> 11) * (1.0 / 9007199254740992.0);
    }
    double Range(double lo, double hi) { return lo + (hi - lo) * Next(); }
};

// Surface zonal wind: trade easterlies, mid-latitude westerlies, polar easterlies.
double SurfaceZonalWind(double latitudeDeg) {
    const double a = std::fabs(latitudeDeg);
    return -7.0 * Gauss(a, 14.0, 9.0) + 9.0 * Gauss(a, 48.0, 10.0) - 4.0 * Gauss(a, 72.0, 8.0);
}

// --- Storm schedule ----------------------------------------------------------------------

struct Basin {
    StormKind kind;
    double lat0, lat1, lon0, lon1;  // genesis box, deg
    double peakRate;                // storms per day at the height of the season
    double offRate;                 // storms per day out of season
    double peakDay;                 // day of the year
    double seasonWidth;             // days (tropical cyclones)
};

constexpr double kExtratropicalWindow = 1.0 * kDay;
constexpr double kTropicalWindow = 2.0 * kDay;
constexpr double kExtratropicalMaxLife = 7.0 * kDay;
constexpr double kTropicalMaxLife = 12.0 * kDay;

// The home planet's oceans (Data/Planet/home.txt), where Earth's storms would form on it.
const Basin kBasins[] = {
    // Extratropical: busiest in winter, still active (and further poleward) in summer.
    {StormKind::Extratropical, 33.0, 47.0, -72.0, -45.0, 0.55, 0.30, 15.0, 0.0},    // off the home continent's east coast
    {StormKind::Extratropical, 30.0, 45.0, 95.0, 125.0, 0.55, 0.30, 15.0, 0.0},     // east of the Neck
    {StormKind::Extratropical, 35.0, 48.0, -100.0, -88.0, 0.30, 0.15, 60.0, 0.0},   // in the lee of the Rim
    {StormKind::Extratropical, 50.0, 62.0, -40.0, -12.0, 0.25, 0.20, 15.0, 0.0},    // the northern ocean, by Fire Island
    {StormKind::Extratropical, 34.0, 44.0, 15.0, 55.0, 0.20, 0.03, 15.0, 0.0},      // the Middle Sea, in winter
    {StormKind::Extratropical, -52.0, -38.0, -30.0, 40.0, 0.45, 0.30, 196.0, 0.0},  // the southern ocean...
    {StormKind::Extratropical, -52.0, -38.0, 40.0, 110.0, 0.45, 0.30, 196.0, 0.0},
    {StormKind::Extratropical, -52.0, -38.0, 140.0, 220.0, 0.45, 0.30, 196.0, 0.0},
    // Tropical: a season around the peak.
    {StormKind::Tropical, 10.0, 20.0, -60.0, -20.0, 0.16, 0.0, 253.0, 40.0},    // the central ocean, peak 10 September
    {StormKind::Tropical, 8.0, 16.0, -150.0, -125.0, 0.16, 0.0, 225.0, 45.0},   // west of the home continent
    {StormKind::Tropical, 8.0, 20.0, 172.0, 200.0, 0.20, 0.02, 240.0, 60.0},    // east of the Shards, all year
    {StormKind::Tropical, 8.0, 18.0, 78.0, 105.0, 0.05, 0.0, 300.0, 30.0},      // east of Sunland, autumn
    {StormKind::Tropical, -18.0, -9.0, 80.0, 115.0, 0.10, 0.0, 40.0, 45.0},     // south of it
    {StormKind::Tropical, -18.0, -9.0, -150.0, -110.0, 0.10, 0.0, 45.0, 45.0},  // south-west of the home continent
};

double DayOfYear(double ut) {
    // J2000 is 1 January 2000, 12:00.
    double day = std::fmod(ut / kDay + 0.5, kYearDays);
    return day < 0.0 ? day + kYearDays : day;
}

double BasinRate(const Basin& basin, double dayOfYear) {
    if (basin.kind == StormKind::Extratropical) {
        const double season = 0.5 + 0.5 * std::cos(2.0 * kPi * (dayOfYear - basin.peakDay) / kYearDays);
        return basin.offRate + (basin.peakRate - basin.offRate) * season;
    }
    return basin.offRate + basin.peakRate * Gauss(DayDistance(dayOfYear, basin.peakDay), 0.0, basin.seasonWidth);
}

bool Evolve(const Basin& basin, uint64_t id, double genesis, double ut, const ClimateGrid& climate, Storm& out) {
    Rng rng{id};
    const bool southern = basin.lat0 < 0.0;
    const double hemisphere = southern ? -1.0 : 1.0;
    const double genesisDay = DayOfYear(genesis);
    double lat = rng.Range(basin.lat0, basin.lat1);
    double lon = rng.Range(basin.lon0, basin.lon1);
    const double life = basin.kind == StormKind::Extratropical ? rng.Range(3.0, 7.0) * kDay : rng.Range(5.0, 12.0) * kDay;
    const double peak = basin.kind == StormKind::Extratropical ? rng.Range(0.55, 1.0) : rng.Range(0.3, 1.0);
    const double radius = basin.kind == StormKind::Extratropical ? rng.Range(1100.0, 1800.0) : rng.Range(300.0, 600.0);
    const double recurve = rng.Range(22.0, 30.0);
    if (ut < genesis || ut >= genesis + life) {
        return false;
    }
    // Summer storms start further poleward.
    const double summerAtGenesis = std::clamp(hemisphere * 23.44 * std::sin(2.0 * kPi * (genesisDay - 80.0) / kYearDays) / 23.44, -1.0, 1.0);
    if (basin.kind == StormKind::Extratropical) {
        lat += hemisphere * 5.0 * std::max(0.0, summerAtGenesis);
    }
    double landHours = 0.0, coldHours = 0.0;
    for (double t = genesis; t < ut; t += kStep) {
        const double dt = std::min(kStep, ut - t);
        double east, north;
        if (basin.kind == StormKind::Extratropical) {
            east = 0.75 * SteeringWind(lat, summerAtGenesis) + 3.0;
            north = hemisphere * 2.0;
        } else {
            const double turn = SmoothStep(recurve - 3.0, recurve + 4.0, std::fabs(lat));
            east = -5.5 + 12.5 * turn;
            north = hemisphere * (1.8 + 2.2 * turn);
            if (climate.Sample(lat, lon).land > 0.5) landHours += dt / 3600.0;
            if (std::fabs(lat) > 32.0) coldHours += dt / 3600.0;
        }
        lat += north * dt / 1000.0 / kKmPerDegree;
        lon += east * dt / 1000.0 / (kKmPerDegree * std::max(std::cos(lat * kDegToRad), 0.1));
        lat = std::clamp(lat, -80.0, 80.0);
    }
    const double age = (ut - genesis) / life;
    out.id = id;
    out.kind = basin.kind;
    out.latitude = lat;
    out.longitude = WrapDegrees(lon);
    out.age = age;
    out.genesis = genesis;
    if (basin.kind == StormKind::Extratropical) {
        out.intensity = peak * std::pow(std::sin(kPi * age), 0.6);
        out.radius = radius * (0.7 + 0.5 * age);
    } else {
        out.intensity = peak * SmoothStep(0.0, 0.45, age) * (1.0 - SmoothStep(0.8, 1.0, age)) * std::exp(-landHours / 16.0) * std::exp(-coldHours / 30.0);
        out.radius = radius * (0.6 + 0.6 * SmoothStep(0.0, 0.5, age));
    }
    return out.intensity > 0.05;
}

// --- Cloud layers ------------------------------------------------------------------------

struct Layers {
    double low = 0.0, mid = 0.0, high = 0.0, depth = 0.0, precipitation = 0.0;
    double clearing = 0.0;  // eyes clear the background clouds
    double head = 0.0;      // the middle of a low: cloud all round it
    double windEast = 0.0, windNorth = 0.0, gust = 0.0;
    double typeWeight = 0.0;  // for the cover-weighted cloud type

    // The low cover is the largest of the kinds present; the cloud type is their mean,
    // weighted by the square of cover (the main kind decides) and more by depth (a few
    // towers rising through a deck make it a convective sky, a few cumulus under a deck
    // don't).
    void AddLow(double cover, double convectiveDepth) {
        low = std::max(low, cover);
        const double weight = cover * cover * (1.0 + 3.0 * convectiveDepth * convectiveDepth);
        if (weight > 0.0) {
            depth = (depth * typeWeight + convectiveDepth * weight) / (typeWeight + weight);
            typeWeight += weight;
        }
    }
};

// Pattern coordinates: x east, y north (mirrored in the south), km from the centre. Their fronts, dry
// slots and commas come from the wind (AirFlow.h); what they add themselves is the cloud round their middle.
void AddExtratropical(const Storm& storm, double x, double y, Layers& layers) {
    const double R = storm.radius;
    const double r = std::hypot(x, y);
    if (r > 2.6 * R) {
        return;
    }
    const double rr = r / R;
    const double strength = storm.intensity;
    layers.head = std::max(layers.head, strength * Gauss(rr, 0.12, 0.35));
    layers.precipitation = std::max(layers.precipitation, 0.5 * strength * Gauss(rr, 0.2, 0.3));
    // Counter-clockwise circulation, strongest about half a radius out.
    const double rm = 0.5 * R;
    const double speed = 2.0 * 18.0 * strength * (r / rm) / (1.0 + (r / rm) * (r / rm));
    if (r > 1.0) {
        layers.windEast += -y / r * speed;
        layers.windNorth += x / r * speed;
    }
    layers.gust = std::max(layers.gust, speed);
}

void AddTropical(const Storm& storm, double x, double y, double noise, Layers& layers) {
    const double R = storm.radius;
    const double r = std::hypot(x, y);
    if (r > 2.0 * R) {
        return;
    }
    const double strength = storm.intensity;
    // The eye is drawn at least about two map texels wide (real eyes are 10-60 km), so it
    // moves smoothly instead of flickering between texels. The cloud shader draws the one
    // nearest to the camera finer (CoreOf).
    const double eyeRadius = 35.0 + 30.0 * (1.0 - strength);  // km
    const double eye = std::exp(-(r / eyeRadius) * (r / eyeRadius)) * SmoothStep(0.45, 0.7, strength);
    const double core = Gauss(r, 0.0, 0.28 * R + 2.5 * eyeRadius);
    const double theta = std::atan2(y, x);
    const double spiral = theta + 2.4 * std::log(r / (0.25 * R) + 0.05);
    const double bands = SmoothStep(0.45, 0.9, 0.5 + 0.5 * std::cos(3.0 * spiral + 2.0 * noise)) * SmoothStep(0.12, 0.3, r / R) *
                         (1.0 - SmoothStep(1.0, 1.6, r / R));
    const double canopy = Gauss(r, 0.0, 0.8 * R);
    const double a = SmoothStep(0.05, 0.3, strength);
    layers.AddLow(a * core * (1.0 - eye), 1.0);
    layers.AddLow(a * bands * 0.85, 0.8);
    layers.mid = std::max(layers.mid, a * core * (1.0 - eye));
    layers.high = std::max(layers.high, a * std::max(canopy * (0.6 + 0.4 * strength), core) * (1.0 - eye));
    layers.precipitation = std::max(layers.precipitation, a * std::max(core * (1.0 - eye), bands * 0.7));
    layers.clearing = std::max(layers.clearing, eye);
    // Rankine-like vortex: solid rotation inside the eyewall, decaying outside.
    const double vmax = 18.0 + 50.0 * strength;
    const double rm = 25.0 + 30.0 * (1.0 - strength);
    const double speed = r < rm ? vmax * r / rm : vmax * std::pow(rm / r, 0.6);
    if (r > 1.0) {
        layers.windEast += -y / r * speed;
        layers.windNorth += x / r * speed;
    }
    layers.gust = std::max(layers.gust, speed);
}

uint8_t Byte(double v) { return static_cast<uint8_t>(std::lround(Clamp01(v) * 255.0)); }

}  // namespace

CycloneCore CoreOf(const Storm& storm) {
    CycloneCore core;
    if (storm.kind == StormKind::Tropical) {
        core.reach = (60.0 + 0.28 * storm.radius) * SmoothStep(0.3, 0.6, storm.intensity);
        core.eye = (12.0 + 18.0 * (1.0 - storm.intensity) + 0.02 * storm.radius) * SmoothStep(0.45, 0.7, storm.intensity);
    }
    return core;
}

WeatherModel::WeatherModel(std::shared_ptr<const ClimateGrid> climate, WeatherSettings settings)
    : climate_(std::move(climate)), settings_(settings) {
    if (!climate_) {
        climate_ = ClimateGrid::Ocean();
    }
}

void WeatherModel::Subsolar(double ut, double& latitudeDeg, double& longitudeDeg) {
    const double t = ut * astro::kTimeScale;
    const astro::Vec3d toSun = astro::BodyStateRelativeTo(astro::BodyId::Sun, astro::BodyId::Earth, t).position;
    const astro::Vec3d fixed = astro::BodyFixedToEcliptic(astro::BodyId::Earth, t).Transposed() * toSun.Normalized();
    const astro::LatLonAlt point = astro::BodyFixedToLatLonAlt(fixed, 1.0);
    latitudeDeg = point.latitude / kDegToRad;
    longitudeDeg = point.longitude / kDegToRad;
}

double WeatherModel::TropopauseKm(double latitudeDeg) {
    return 16.5 - 7.5 * SmoothStep(15.0, 60.0, std::fabs(latitudeDeg));
}

std::vector<Storm> WeatherModel::StormsAt(double ut) const {
    std::vector<Storm> storms;
    for (size_t b = 0; b < std::size(kBasins); ++b) {
        const Basin& basin = kBasins[b];
        if (basin.kind == StormKind::Tropical && !settings_.tropicalCyclones) {
            continue;
        }
        const double window = basin.kind == StormKind::Extratropical ? kExtratropicalWindow : kTropicalWindow;
        const double maxLife = basin.kind == StormKind::Extratropical ? kExtratropicalMaxLife : kTropicalMaxLife;
        const int64_t first = static_cast<int64_t>(std::floor((ut - maxLife) / window));
        const int64_t last = static_cast<int64_t>(std::floor(ut / window));
        for (int64_t k = first; k <= last; ++k) {
            const double start = static_cast<double>(k) * window;
            const double expected = BasinRate(basin, DayOfYear(start + 0.5 * window)) * window / kDay;
            Rng rng{Hash(settings_.seed, b + 1, static_cast<uint64_t>(k))};
            int count = static_cast<int>(std::floor(expected));
            if (rng.Next() < expected - count) {
                ++count;
            }
            for (int i = 0; i < std::min(count, 3); ++i) {
                const uint64_t id = Hash(settings_.seed, b + 101, static_cast<uint64_t>(k), static_cast<uint64_t>(i));
                const double genesis = start + Rng{id ^ 0x5bd1e995ull}.Range(0.0, window);
                Storm storm;
                if (Evolve(basin, id, genesis, ut, *climate_, storm)) {
                    storms.push_back(storm);
                }
            }
        }
    }
    return storms;
}

WeatherContext WeatherModel::MakeContext(double ut) const {
    WeatherContext context;
    context.ut = ut;
    Subsolar(ut, context.subsolarLatitude, context.subsolarLongitude);
    context.dayOfYear = DayOfYear(ut);
    context.storms = StormsAt(ut);
    std::vector<std::vector<Storm>> past{context.storms};
    for (int level = 1; level < AirFlow::kLevels; ++level) {
        past.push_back(StormsAt(ut - level * AirFlow::kLevel));
    }
    context.flow = std::make_shared<const AirFlow>(ut, settings_.seed, context.subsolarLatitude, past);
    return context;
}

double WeatherModel::EvolvingNoise(double latitudeDeg, double longitudeDeg, double ut, double frequency, int octaves, uint64_t salt,
    double windEast, double stretchNorth) const {
    // Two noise instances, each drifting east with the wind from its own epoch and
    // re-seeded every window; they cross-fade, so patterns move and slowly change.
    const double window = settings_.noiseWindow;
    const double position = ut / window;
    const double k = std::floor(position);
    const double f = position - k;
    const double degreesPerSecond = windEast / (kKmPerDegree * 1000.0 * std::max(std::cos(latitudeDeg * kDegToRad), 0.05));
    double sum = 0.0;
    for (int i = 0; i < 2; ++i) {
        const double index = k + i;
        astro::Vec3d p = Direction(latitudeDeg, longitudeDeg - degreesPerSecond * (ut - index * window));
        p.z *= stretchNorth;
        const uint64_t h = Hash(settings_.seed, salt, static_cast<uint64_t>(static_cast<int64_t>(index)));
        sum += (i == 0 ? 1.0 - f : f) * Fbm(p * frequency + NoiseOffset(h), octaves);
    }
    return sum / std::sqrt((1.0 - f) * (1.0 - f) + f * f);
}

WeatherSample WeatherModel::Sample(double latitudeDeg, double longitudeDeg, double ut) const {
    return Sample(latitudeDeg, longitudeDeg, MakeContext(ut));
}

WeatherSample WeatherModel::Sample(double lat, double lon, const WeatherContext& context) const {
    const ClimateCell ground = climate_->Sample(lat, lon);
    const double land = Clamp01(ground.land);
    const double ocean = 1.0 - land;
    const double absLat = std::fabs(lat);
    const double declination = context.subsolarLatitude;
    const double summer = SummerFactor(lat, declination);
    const double winter = std::max(0.0, -summer);
    const double solarHour = 12.0 + WrapDegrees(lon - context.subsolarLongitude) / 15.0;
    const double noonElevation = 90.0 - std::fabs(lat - declination);

    // --- Climate belts for the season
    // The rain belt follows the thermal equator, which lags the Sun by about a month,
    // swinging further where there are continents (monsoons).
    const double laggedDeclination = 23.44 * std::sin(2.0 * kPi * (context.dayOfYear - 110.0) / kYearDays);
    const double belt = climate_->Sample(std::clamp(laggedDeclination * 0.7, -25.0, 25.0), lon).landbelt;
    const double itczLat = 4.0 + laggedDeclination * (0.25 + 0.45 * Clamp01(belt * 1.3));
    const double itcz = Gauss(lat, itczLat, 6.0);
    // Subtropical highs sit near 25-30 degrees whatever the monsoons do.
    const double subsidence = Gauss(absLat, 27.0 + 4.0 * summer, 9.0) * (0.75 + 0.35 * winter) * (1.0 - itcz);
    const double stormTrack = Gauss(absLat, 48.0 + 4.0 * summer, 11.0) * (0.75 + 0.35 * winter);
    const double polar = SmoothStep(62.0, 80.0, absLat);

    // Moisture: the sea is moist; land dries with distance from the sea and with height.
    const double inland = std::max(0.0, -ground.coast);
    const double landMoisture = Clamp01(0.25 + 0.6 * std::exp(-inland / 900.0) + 0.3 * itcz - 0.4 * subsidence * (1.0 - itcz));
    double humidity = ocean * 0.9 + land * landMoisture;
    humidity *= 1.0 - 0.5 * SmoothStep(1500.0, 4500.0, ground.elevation);
    humidity = Clamp01(humidity - 0.3 * polar * land);
    // Warmth (a sea-surface-temperature proxy): warm waters in the tropics, cool upwelling coasts.
    const double warm = Gauss(lat, declination * 0.4, 24.0) * (1.0 - 0.6 * ground.upwelling);
    // Afternoon heating over land, and morning fog on cool coasts.
    const double sunUp = Clamp01(std::sin(std::max(noonElevation, 0.0) * kDegToRad) * 1.2);
    const double afternoon = Gauss(WrapHours(solarHour - 15.0), 0.0, 3.2) * sunUp;
    const double morning = Gauss(WrapHours(solarHour - 7.0), 0.0, 2.5);
    const double mountains = SmoothStep(800.0, 2500.0, ground.elevation);

    // --- The patterns, each roughly normal round 0 with a spread of 1
    const double ut = context.ut;
    const double steer = SteeringWind(lat, summer);
    const AirPath air = context.flow->At(Direction(lat, lon));
    auto here = [&](double frequency, int octaves, uint64_t salt, double windEast, double stretchNorth = 1.0) {
        return 4.2 * EvolvingNoise(lat, lon, ut, frequency, octaves, salt, windEast, stretchNorth);
    };
    auto carried = [&](double frequency, int octaves, uint64_t salt) {
        double sum = 0.0;
        for (int i = 0; i < 2; ++i) {
            sum += air.weight[i] * Fbm(air.from[i] * frequency + NoiseOffset(Hash(settings_.seed, salt, static_cast<uint64_t>(air.pattern[i]))), octaves);
        }
        return 4.2 * sum / std::hypot(air.weight[0], air.weight[1]);
    };
    const double regime = here(2.2, 2, 11, steer);        // weather regimes, ~3000 km
    const double local = here(11.0, 3, 13, 0.5 * steer);  // clusters of convection, ~500 km and less
    const double drawn = carried(5.0, 3, 23);             // what the wind has drawn out: from ~1000 km across to filaments
    const double fine = carried(16.0, 3, 37);             // and from ~300 km
    // Dry land (deserts, cold plateaus) suppresses every layer.
    const double dryLand = land * (1.0 - humidity);
    const double damp = 1.0 - 0.85 * dryLand;
    // A layer covers about `target` of the sky, the pattern deciding where: the threshold sits
    // at the pattern's (1 - target) quantile (the logistic stands in for the inverse normal).
    auto coverage = [](double target, double pattern, double softness) {
        const double p = std::min(Clamp01(target), 0.998);
        if (p < 0.002) {
            return 0.0;
        }
        const double t = 0.588 * std::log((1.0 - p) / p);
        return SmoothStep(t - softness, t + softness, pattern);
    };

    // --- Storms
    Layers storms;
    const double cosLat = std::cos(lat * kDegToRad);
    for (const Storm& storm : context.storms) {
        const double y = (lat - storm.latitude) * kKmPerDegree;
        const double reach = (storm.kind == StormKind::Extratropical ? 2.6 : 2.0) * storm.radius;
        if (std::fabs(y) > reach) {
            continue;
        }
        const double x = WrapDegrees(lon - storm.longitude) * kKmPerDegree * 0.5 * (cosLat + std::cos(storm.latitude * kDegToRad));
        if (std::fabs(x) > reach) {
            continue;
        }
        const double mirror = storm.latitude >= 0.0 ? 1.0 : -1.0;
        Layers one;
        if (storm.kind == StormKind::Extratropical) {
            AddExtratropical(storm, x, y * mirror, one);
        } else {
            AddTropical(storm, x, y * mirror, 0.2 * local, one);
        }
        // Texture: storm clouds are lumpy and torn at the edges, not painted on.
        storms.AddLow(Clamp01(one.low * (1.0 + 0.1 * local)), one.depth);
        storms.mid = std::max(storms.mid, Clamp01(one.mid * (1.0 + 0.1 * drawn)));
        storms.high = std::max(storms.high, Clamp01(one.high * (1.0 + 0.12 * drawn)));
        storms.precipitation = std::max(storms.precipitation, one.precipitation);
        storms.clearing = std::max(storms.clearing, one.clearing);
        storms.head = std::max(storms.head, one.head);
        storms.windEast += one.windEast;
        storms.windNorth += one.windNorth * mirror;
        storms.gust = std::max(storms.gust, one.gust);
    }
    // --- Fronts: air brought towards the pole rises and clouds over from top to bottom. Where it meets
    // the air breaking in behind it the edge is sharp; ahead of it the high clouds thin out slowly.
    Layers layers;
    const double track = Clamp01(Gauss(absLat, 47.0 + 4.0 * summer, 16.0) * (0.85 + 0.25 * winter));
    const double lift = std::clamp(air.poleward / 6.5, -2.2, 2.2);
    const double rising = (0.75 * lift + 0.55 * drawn + 0.35 * fine) / 1.0 + 1.5 * storms.head;
    // (Never one solid sheet: the wind has drawn rifts and thinner streaks into it.)
    const double streaks = SmoothStep(-1.6, 0.9, 0.75 * fine + 0.45 * drawn + 0.35 * carried(40.0, 2, 53));
    const double shield = coverage(0.42 * track * damp, rising, 0.7) * (0.4 + 0.6 * streaks);
    const double veil = coverage(0.56 * track * damp, rising + 0.25 * fine, 1.1);
    const double sharp = SmoothStep(1.5, 4.5, air.front);
    const double coldLine = track * sharp * SmoothStep(-0.3, 0.5, rising) * (1.0 - SmoothStep(1.2, 2.2, rising)) * SmoothStep(-1.2, 0.6, local + drawn) * damp;
    // Behind them the cold air sinks: first hardly a cloud, then cumulus in open cells over the warmer sea.
    const double coldAir = track * SmoothStep(0.1, 1.0, -lift);
    const double cells = coldAir * ocean * (1.0 - 0.8 * sharp) * SmoothStep(-1.8, 0.6, drawn + 0.6 * local);

    // --- Stratocumulus decks over cool, subsiding seas; low stratus over polar seas and in the
    // storm tracks; fog on cool coasts in the morning.
    const double fog = morning * ocean * SmoothStep(0.0, 0.4, ground.upwelling) * Clamp01(1.0 - ground.coast / 400.0);
    const double stratusTarget = ocean * (1.1 * ground.upwelling + 1.15 * track * (1.0 - 0.5 * coldAir) + 1.4 * polar +
                                          0.55 * subsidence * (1.0 - 0.5 * warm)) + land * (1.1 * polar + 0.8 * track) * damp + fog;
    const double stratus = coverage(stratusTarget, (0.75 * drawn + 0.45 * regime + 0.45 * fine) / 0.98, 0.7);
    // Shallow cumulus: the trades over warm seas, fair weather over moist land in the afternoon.
    const double cumulusTarget = ocean * (0.12 + warm * (0.38 - 0.2 * ground.upwelling)) + 0.35 * ocean * stormTrack +
                                 land * humidity * (0.3 + 0.5 * afternoon) * (1.0 + 0.4 * mountains);
    // A cumulus field rarely covers more than about half the sky: areas of fields with
    // the target's mean cover, not solid patches.
    constexpr double kCumulusField = 0.7;
    const double cumulus = kCumulusField * coverage(cumulusTarget * damp / kCumulusField, (0.7 * drawn + 0.5 * local + 0.4 * fine) / 0.95, 1.3);
    // Deep convection: clusters in the rain belt, moist land on summer afternoons, warm seas.
    const double instability = warm * humidity * (0.55 * itcz + land * afternoon * (0.35 + 0.35 * Clamp01(summer + 0.5)) + 0.10 * ocean * warm) +
                               0.2 * mountains * afternoon * humidity - 0.4 * subsidence;
    const double gather = (0.75 * local + 0.6 * regime + 0.3 * fine) / 1.0;
    const double deep = coverage(Clamp01(0.5 * instability) * damp, gather, 0.4);
    const double deepDepth = 0.66 + 0.34 * SmoothStep(0.0, 1.5, gather);
    layers.AddLow((0.6 + 0.35 * streaks) * stratus, 0.05);
    layers.AddLow(cumulus, 0.25);
    layers.AddLow(0.9 * cells, 0.42);
    layers.AddLow(0.8 * shield, 0.06);
    layers.AddLow(0.9 * coldLine, 0.85);
    layers.AddLow(0.9 * deep, deepDepth);
    // Altostratus and altocumulus: in the fronts, round the convection, over the polar seas.
    const double midTarget = 0.08 * itcz + 0.13 + 0.15 * polar - 0.3 * subsidence;
    layers.mid = std::max({0.95 * shield, 0.6 * deep, 0.8 * coverage(midTarget * damp, (0.8 * drawn + 0.5 * fine + 0.3 * local) / 0.99, 0.8)});
    // Cirrus: ahead of the fronts, blown out of the convection, and thin streaks of it
    // anywhere now and then, the clear subtropics and deserts too.
    const double outflow = coverage(Clamp01(0.8 * instability) * damp, gather + 0.2 * drawn, 0.8);
    const double wisps = 0.78 * SmoothStep(-0.2, 1.9, 0.6 * here(3.5, 3, 47, 1.4 * steer, 3.0) + 0.6 * drawn + 0.5 * fine) * (1.0 - 0.75 * dryLand) * (1.0 - 0.35 * subsidence);
    layers.high = std::max({0.95 * veil, 0.9 * outflow, 0.8 * coldLine});
    layers.high += wisps * (1.0 - layers.high);
    layers.precipitation = Clamp01(std::max({0.9 * deep * deepDepth, coldLine, 0.6 * shield * SmoothStep(0.0, 1.0, rising)}));
    layers.windEast = air.windEast;
    layers.windNorth = air.windNorth;

    const double keep = 1.0 - 0.85 * storms.clearing;

    WeatherSample sample;
    sample.low = std::max(layers.low * keep, storms.low);
    sample.convective = std::max(layers.depth * Clamp01(layers.low * keep * 8.0), storms.depth);
    sample.mid = std::max(layers.mid * keep, storms.mid);
    sample.high = std::max(layers.high * keep, storms.high);
    sample.precipitation = std::max(layers.precipitation * keep, storms.precipitation);
    sample.windEast = layers.windEast;
    sample.windNorth = layers.windNorth;
    sample.surfaceWind = std::fabs(SurfaceZonalWind(lat)) + storms.gust;
    // Cloud base: the condensation level, higher over dry land; fog and stratus hug the sea.
    // (Heaps over the sea stand higher than the decks.)
    const double base = land > 0.5 ? 0.4 + 2.2 * (1.0 - humidity) : 0.35 + 0.4 * (1.0 - humidity) + 0.3 * SmoothStep(0.1, 0.25, sample.convective);
    sample.cloudBase = base + (0.15 - base) * Clamp01(fog * 1.5);
    return sample;
}

void WeatherModel::BuildMapRows(const WeatherContext& context, int width, int height, int rowBegin, int rowEnd, uint8_t* mapA,
    uint8_t* mapB) const {
    for (int row = std::max(rowBegin, 0); row < std::min(rowEnd, height); ++row) {
        const double lat = 90.0 - (row + 0.5) * 180.0 / height;
        for (int col = 0; col < width; ++col) {
            const double lon = -180.0 + (col + 0.5) * 360.0 / width;
            const WeatherSample s = Sample(lat, lon, context);
            uint8_t* a = mapA + (static_cast<size_t>(row) * width + col) * 4;
            uint8_t* b = mapB + (static_cast<size_t>(row) * width + col) * 4;
            a[0] = Byte(s.low);
            a[1] = Byte(s.convective);
            a[2] = Byte(s.mid);
            a[3] = Byte(s.high);
            b[0] = Byte(0.5 + s.windEast / 80.0);
            b[1] = Byte(0.5 + s.windNorth / 80.0);
            b[2] = Byte(s.precipitation);
            b[3] = Byte(s.cloudBase / 4.0);
        }
    }
}

void WeatherModel::SmoothMaps(int width, int height, std::vector<uint8_t>& scratch, uint8_t* mapA, uint8_t* mapB) {
    const size_t stride = static_cast<size_t>(width) * 4;
    // Two rows as they were: the one above and this one (the one below hasn't been touched yet).
    for (uint8_t* map : {mapA, mapB}) {
        const bool covers = map == mapA;
        scratch.assign(map, map + stride);
        scratch.resize(stride * 2);
        for (int row = 0; row < height; ++row) {
            uint8_t* out = map + row * stride;
            uint8_t* above = scratch.data() + (row & 1 ? 0 : stride);
            uint8_t* here = scratch.data() + (row & 1 ? stride : 0);
            std::copy(out, out + stride, here);
            const uint8_t* rows[3] = {row > 0 ? above : here, here, row + 1 < height ? out + stride : here};
            for (int col = 0; col < width; ++col) {
                const size_t at[3] = {static_cast<size_t>((col + width - 1) % width) * 4, static_cast<size_t>(col) * 4, static_cast<size_t>((col + 1) % width) * 4};
                int sum[4] = {}, weighted = 0, weights = 0;
                for (int i = 0; i < 9; ++i) {
                    const uint8_t* texel = rows[i / 3] + at[i % 3];
                    const int weight = (i / 3 == 1 ? 2 : 1) * (i % 3 == 1 ? 2 : 1);
                    for (int k = 0; k < 4; ++k) {
                        sum[k] += weight * texel[k];
                    }
                    // What kind the low clouds are is for the places that have some to say.
                    weighted += weight * texel[0] * texel[1];
                    weights += weight * texel[0];
                }
                uint8_t* texel = out + at[1];
                if (covers) {
                    texel[0] = static_cast<uint8_t>((sum[0] + 8) / 16);
                    texel[1] = static_cast<uint8_t>(weights > 0 ? (weighted + weights / 2) / weights : 0);
                    texel[2] = static_cast<uint8_t>((sum[2] + 8) / 16);
                }
                texel[3] = static_cast<uint8_t>((sum[3] + 8) / 16);
            }
        }
    }
}

void WeatherModel::BuildMaps(double ut, int width, int height, std::vector<uint8_t>& mapA, std::vector<uint8_t>& mapB) const {
    mapA.assign(static_cast<size_t>(width) * height * 4, 0);
    mapB.assign(static_cast<size_t>(width) * height * 4, 0);
    BuildMapRows(MakeContext(ut), width, height, 0, height, mapA.data(), mapB.data());
    std::vector<uint8_t> scratch;
    SmoothMaps(width, height, scratch, mapA.data(), mapB.data());
}

}  // namespace weather
