#include "Weather/WeatherModel.h"

#include "Astro/SolarSystem.h"
#include "Terrain/Noise.h"

#include <algorithm>
#include <iterator>
#include <cmath>

namespace weather {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDegToRad = kPi / 180.0;
constexpr double kKmPerDegree = 111.195;
constexpr double kDay = 86400.0;
constexpr double kYearDays = 365.2422;
constexpr double kStep = 3.0 * 3600.0;  // storm track integration step, s

double Clamp01(double x) { return std::clamp(x, 0.0, 1.0); }

double SmoothStep(double a, double b, double x) {
    const double t = Clamp01((x - a) / (b - a));
    return t * t * (3.0 - 2.0 * t);
}

double Gauss(double x, double centre, double width) {
    const double d = (x - centre) / width;
    return std::exp(-d * d);
}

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

uint64_t Mix(uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

uint64_t Hash(uint64_t a, uint64_t b, uint64_t c = 0, uint64_t d = 0) { return Mix(a ^ Mix(b ^ Mix(c ^ Mix(d)))); }

struct Rng {
    uint64_t state;
    double Next() {
        state = Mix(state);
        return static_cast<double>(state >> 11) * (1.0 / 9007199254740992.0);
    }
    double Range(double lo, double hi) { return lo + (hi - lo) * Next(); }
};

astro::Vec3d Direction(double latitudeDeg, double longitudeDeg) {
    const double lat = latitudeDeg * kDegToRad, lon = longitudeDeg * kDegToRad;
    return {std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat)};
}

double Fbm(const astro::Vec3d& p, int octaves) {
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
double SteeringWind(double latitudeDeg, double summer) {
    const double a = std::fabs(latitudeDeg);
    const double winter = std::max(0.0, -summer);
    return (15.0 + 10.0 * winter) * Gauss(a, 42.0 + 6.0 * summer, 13.0) - 6.0 * Gauss(a, 0.0, 16.0);
}

// Surface zonal wind: trade easterlies, mid-latitude westerlies, polar easterlies.
double SurfaceZonalWind(double latitudeDeg) {
    const double a = std::fabs(latitudeDeg);
    return -7.0 * Gauss(a, 14.0, 9.0) + 9.0 * Gauss(a, 48.0, 10.0) - 4.0 * Gauss(a, 72.0, 8.0);
}

double SummerFactor(double latitudeDeg, double declinationDeg) {
    return std::clamp((latitudeDeg >= 0.0 ? 1.0 : -1.0) * declinationDeg / 23.44, -1.0, 1.0);
}

double DistanceToSegment(double px, double py, double ax, double ay, double bx, double by) {
    const double dx = bx - ax, dy = by - ay;
    const double t = std::clamp(((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy), 0.0, 1.0);
    return std::hypot(px - ax - t * dx, py - ay - t * dy);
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

const Basin kBasins[] = {
    // Extratropical: busiest in winter, still active (and further poleward) in summer.
    {StormKind::Extratropical, 33.0, 47.0, -82.0, -55.0, 0.55, 0.30, 15.0, 0.0},    // North Atlantic, off North America
    {StormKind::Extratropical, 30.0, 45.0, 130.0, 165.0, 0.55, 0.30, 15.0, 0.0},    // North Pacific, off Asia
    {StormKind::Extratropical, 35.0, 48.0, -112.0, -95.0, 0.30, 0.15, 60.0, 0.0},   // lee of the Rockies
    {StormKind::Extratropical, 50.0, 62.0, -30.0, 0.0, 0.25, 0.20, 15.0, 0.0},      // Iceland and the North Sea
    {StormKind::Extratropical, 36.0, 44.0, -5.0, 25.0, 0.20, 0.03, 15.0, 0.0},      // Mediterranean, winter
    {StormKind::Extratropical, -52.0, -38.0, -70.0, 0.0, 0.45, 0.30, 196.0, 0.0},   // South Atlantic
    {StormKind::Extratropical, -52.0, -38.0, 20.0, 110.0, 0.45, 0.30, 196.0, 0.0},  // Southern Indian Ocean
    {StormKind::Extratropical, -52.0, -38.0, 140.0, 220.0, 0.45, 0.30, 196.0, 0.0}, // South Pacific
    // Tropical: a season around the peak.
    {StormKind::Tropical, 10.0, 20.0, -60.0, -20.0, 0.16, 0.0, 253.0, 40.0},   // North Atlantic, peak 10 September
    {StormKind::Tropical, 10.0, 17.0, -120.0, -95.0, 0.16, 0.0, 225.0, 45.0},  // East Pacific
    {StormKind::Tropical, 8.0, 20.0, 130.0, 165.0, 0.20, 0.02, 240.0, 60.0},   // West Pacific, all year
    {StormKind::Tropical, 8.0, 18.0, 60.0, 95.0, 0.05, 0.0, 300.0, 30.0},      // North Indian, autumn
    {StormKind::Tropical, -18.0, -9.0, 50.0, 100.0, 0.10, 0.0, 40.0, 45.0},    // South Indian
    {StormKind::Tropical, -18.0, -9.0, 125.0, 185.0, 0.10, 0.0, 45.0, 45.0},   // Australia and the South Pacific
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
    double clearing = 0.0;  // dry slots and eyes clear the background clouds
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

// Pattern coordinates: x east, y north (mirrored in the south), km from the centre.
void AddExtratropical(const Storm& storm, double x, double y, double noise, double ocean, Layers& layers) {
    const double R = storm.radius;
    const double r = std::hypot(x, y);
    if (r > 2.6 * R) {
        return;
    }
    const double rr = r / R;
    const double strength = storm.intensity;
    // The cloud pattern winds around the low, more as the storm matures and occludes.
    const double twist = (0.5 + 1.2 * storm.age) * std::log(rr + 0.12);
    const double theta = std::atan2(y, x) + twist;
    const double xs = rr * std::cos(theta), ys = rr * std::sin(theta);
    const double thetaDeg = theta / kDegToRad;

    // The comma head wraps the north and west of the low.
    const double head = Gauss(rr, 0.35, 0.32) * Gauss(WrapDegrees(thetaDeg - 150.0), 0.0, 85.0);
    // The warm front runs east-south-east; its cloud shield lies on the cold (north)
    // side and reaches far ahead: cirrus first, then altostratus, then nimbostratus.
    const double ex = std::cos(-15.0 * kDegToRad), ey = std::sin(-15.0 * kDegToRad);
    const double along = xs * ex + ys * ey;
    const double across = ex * ys - ey * xs;
    auto shield = [&](double reach, double depth) {
        return SmoothStep(-0.25, 0.05, along) * (1.0 - SmoothStep(reach * 0.7, reach, along)) * SmoothStep(-0.12, 0.03, across) *
               (1.0 - SmoothStep(depth * 0.6, depth, across - 0.2 * along));
    };
    const double shieldHigh = shield(2.0, 1.2), shieldMid = shield(1.4, 0.8), shieldLow = shield(0.8, 0.45);
    // The cold front runs south from the low, then curves south-west: a narrow line of
    // cumulonimbus with anvils spreading ahead of it.
    double cold = DistanceToSegment(xs, ys, 0.0, 0.0, 0.08, -0.6);
    cold = std::min(cold, DistanceToSegment(xs, ys, 0.08, -0.6, -0.12, -1.3));
    cold = std::min(cold, DistanceToSegment(xs, ys, -0.12, -1.3, -0.55, -1.95));
    const double fade = 1.0 - SmoothStep(1.6, 2.3, rr);
    const double coldLine = Gauss(cold, 0.0, 0.07) * fade;
    const double coldAnvil = Gauss(cold, 0.0, 0.18) * fade;
    // The dry slot wraps in behind the cold front; behind the front, open-cell cumulus
    // over cold water; in the warm sector, low stratus.
    const double dry = Gauss(WrapDegrees(thetaDeg + 125.0), 0.0, 35.0) * Gauss(rr, 0.55, 0.35);
    const double coldSector = Gauss(WrapDegrees(thetaDeg + 150.0), 0.0, 55.0) * SmoothStep(0.5, 0.9, rr) * (1.0 - SmoothStep(1.8, 2.5, rr));
    const double cells = coldSector * ocean * SmoothStep(0.0, 0.25, std::fabs(noise));
    const double warmSector = Gauss(WrapDegrees(thetaDeg + 45.0), 0.0, 35.0) * (1.0 - SmoothStep(0.8, 1.5, rr));

    const double a = strength * (1.0 - 0.85 * dry);
    layers.AddLow(a * head * 0.9, 0.15);
    layers.AddLow(a * shieldLow, 0.12);
    layers.AddLow(a * coldLine, 0.9);
    layers.AddLow(a * warmSector * 0.6, 0.05);
    layers.AddLow(a * cells * 0.6, 0.35);
    layers.mid = std::max(layers.mid, a * std::max({head * 0.85, shieldMid, coldAnvil * 0.6}));
    layers.high = std::max(layers.high, a * std::max({shieldHigh, coldAnvil * 0.9, head * 0.5}));
    layers.precipitation = std::max(layers.precipitation, a * std::max({shieldLow * 0.7, coldLine, head * 0.5}));
    layers.clearing = std::max(layers.clearing, strength * dry);
    // Counter-clockwise circulation (in pattern coordinates), strongest about half a radius out.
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
    const astro::Vec3d toSun = astro::BodyStateRelativeTo(astro::BodyId::Sun, astro::BodyId::Earth, ut).position;
    const astro::Vec3d fixed = astro::BodyFixedToEcliptic(astro::BodyId::Earth, ut).Transposed() * toSun.Normalized();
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
        const astro::Vec3d offset(static_cast<double>(h & 0xFFFF) / 655.36, static_cast<double>((h >> 16) & 0xFFFF) / 655.36,
                                  static_cast<double>((h >> 32) & 0xFFFF) / 655.36);
        sum += (i == 0 ? 1.0 - f : f) * Fbm(p * frequency + offset, octaves);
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

    // --- Noise drifting with the wind, mapped to roughly 0..1
    const double ut = context.ut;
    const double steer = SteeringWind(lat, summer);
    auto uniform = [](double n) { return Clamp01(0.5 + 0.9 * n); };
    // The map only needs features of about 100 km and up: single clouds come from the
    // cloud shader's own noise, which turns fractional cover into scattered clouds.
    const double synoptic = EvolvingNoise(lat, lon, ut, 2.0, 3, 11, steer);                       // weather regimes, ~3000 km
    const double clusters = uniform(EvolvingNoise(lat, lon, ut, 6.0, 2, 13, 0.5 * steer));         // convective clusters, ~1000 km
    // Low clouds swirl around the synoptic pattern (domain warping).
    const double nLow = uniform(EvolvingNoise(lat + 6.0 * synoptic, lon + 9.0 * synoptic, ut, 8.0, 3, 23, 0.6 * steer));
    const double nMid = uniform(EvolvingNoise(lat + 5.0 * synoptic, lon, ut, 4.5, 3, 37, steer));
    const double bands = Clamp01(1.0 - 2.2 * std::fabs(EvolvingNoise(lat, lon, ut, 3.0, 3, 43, steer)));  // frontal bands
    const double nHigh = uniform(EvolvingNoise(lat + 4.0 * synoptic, lon, ut, 4.0, 3, 41, 1.4 * steer, 3.0));
    // Dry land (deserts, cold plateaus) suppresses every layer.
    const double dryLand = land * (1.0 - humidity);
    const double damp = 1.0 - 0.85 * dryLand;
    // A layer covers about `target` of the sky, the noise deciding where: the threshold
    // sits at the noise's (1 - target) quantile (the noise is roughly normal around 0.5
    // with a spread of about 0.18; the logistic stands in for the inverse normal).
    auto coverage = [](double target, double noise, double softness) {
        const double p = Clamp01(target);
        if (p < 0.002) {
            return 0.0;
        }
        const double t = 0.5 + 0.106 * std::log((1.0 - std::min(p, 0.998)) / std::min(p, 0.998));
        return SmoothStep(t - softness, t + softness, noise);
    };

    Layers layers;
    // Stratocumulus decks over cool, subsiding seas; low stratus over polar seas and in the
    // storm tracks; fog on cool coasts in the morning.
    const double fog = morning * ocean * SmoothStep(0.0, 0.4, ground.upwelling) * Clamp01(1.0 - ground.coast / 400.0);
    const double stratusTarget = ocean * (1.1 * ground.upwelling + 0.7 * stormTrack * (0.6 + 0.4 * bands) + 0.75 * polar +
                                          0.15 * subsidence * (1.0 - warm)) + 0.3 * land * polar * damp + fog;
    const double stratus = coverage(stratusTarget, nLow, 0.2);
    // Shallow cumulus: the trades over warm seas, fair weather over moist land in the afternoon.
    const double cumulusTarget = ocean * warm * (0.4 - 0.25 * ground.upwelling) + 0.25 * ocean * stormTrack +
                                 land * humidity * (0.12 + 0.5 * afternoon) * (1.0 + 0.4 * mountains);
    // A cumulus field rarely covers more than about half the sky: areas of fields with
    // the target's mean cover, not solid patches.
    constexpr double kCumulusField = 0.6;
    const double cumulus = kCumulusField * coverage(cumulusTarget * damp / kCumulusField, 1.0 - nLow, 0.4);
    // Deep convection: clusters in the rain belt, moist land on summer afternoons, warm seas.
    const double instability = warm * humidity * (0.9 * itcz * clusters + land * afternoon * (0.4 + 0.4 * Clamp01(summer + 0.5)) + 0.15 * ocean * warm) +
                               0.2 * mountains * afternoon * humidity - 0.5 * subsidence;
    const double deep = coverage(Clamp01(instability * 1.2) * damp, 0.6 * nLow + 0.4 * clusters, 0.2);
    const double deepDepth = 0.62 + 0.38 * SmoothStep(0.3, 0.7, instability + 0.2 * (nLow - 0.5));
    layers.AddLow(stratus, 0.07);
    layers.AddLow(cumulus, 0.3);
    layers.AddLow(deep, deepDepth);
    // Altostratus and altocumulus in fronts and the rain belt; cirrus streaks along the jet
    // and anvils spreading from the convection.
    const double midTarget = 0.5 * itcz * clusters + 0.5 * stormTrack * (0.3 + 0.7 * bands) + 0.25 * polar + 0.6 * deep - 0.35 * subsidence;
    layers.mid = coverage(midTarget * damp, nMid, 0.28);
    const double highTarget = 0.6 * itcz * clusters + 0.45 * stormTrack * (0.3 + 0.7 * bands) + 0.8 * deep + 0.2 - 0.3 * subsidence;
    layers.high = coverage(highTarget * damp, nHigh, 0.35);
    // Thin cirrus drifts over everywhere now and then, the clear subtropics and deserts too.
    const double nWisps = 0.5 + 0.9 * EvolvingNoise(lat, lon, ut, 3.5, 3, 47, 1.4 * steer, 3.0);
    const double wisps = 0.5 * SmoothStep(0.3, 1.0, nWisps) * (1.0 - 0.4 * dryLand);
    layers.high += wisps * (1.0 - layers.high);
    layers.precipitation = Clamp01(0.9 * deep * deepDepth + 0.3 * layers.mid * stratus);
    layers.windEast = steer;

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
            AddExtratropical(storm, x, y * mirror, nLow - 0.5, ocean, one);
        } else {
            AddTropical(storm, x, y * mirror, nLow - 0.5, one);
        }
        // Texture: storm clouds are lumpy and torn at the edges, not painted on.
        storms.AddLow(Clamp01(one.low * (0.7 + 0.6 * nLow)), one.depth);
        storms.mid = std::max(storms.mid, Clamp01(one.mid * (0.7 + 0.6 * nMid)));
        storms.high = std::max(storms.high, Clamp01(one.high * (0.65 + 0.7 * nHigh)));
        storms.precipitation = std::max(storms.precipitation, one.precipitation);
        storms.clearing = std::max(storms.clearing, one.clearing);
        storms.windEast += one.windEast;
        storms.windNorth += one.windNorth * mirror;
        storms.gust = std::max(storms.gust, one.gust);
    }
    const double keep = 1.0 - 0.85 * storms.clearing;

    WeatherSample sample;
    sample.low = std::max(layers.low * keep, storms.low);
    sample.convective = std::max(layers.depth * Clamp01(layers.low * keep * 8.0), storms.depth);
    sample.mid = std::max(layers.mid * keep, storms.mid);
    sample.high = std::max(layers.high * keep, storms.high);
    sample.precipitation = std::max(layers.precipitation * keep, storms.precipitation);
    sample.windEast = layers.windEast + 0.7 * storms.windEast;
    sample.windNorth = 0.7 * storms.windNorth;
    sample.surfaceWind = std::fabs(SurfaceZonalWind(lat)) + storms.gust;
    // Cloud base: the condensation level, higher over dry land; fog and stratus hug the sea.
    const double base = land > 0.5 ? 0.4 + 2.2 * (1.0 - humidity) : 0.35 + 0.4 * (1.0 - humidity);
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

void WeatherModel::BuildMaps(double ut, int width, int height, std::vector<uint8_t>& mapA, std::vector<uint8_t>& mapB) const {
    mapA.assign(static_cast<size_t>(width) * height * 4, 0);
    mapB.assign(static_cast<size_t>(width) * height * 4, 0);
    BuildMapRows(MakeContext(ut), width, height, 0, height, mapA.data(), mapB.data());
}

}  // namespace weather
