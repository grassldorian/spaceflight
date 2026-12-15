#include "TestFramework.h"

#include "Weather/Aurora.h"
#include "Weather/Climate.h"
#include "Weather/WeatherModel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

using namespace weather;

namespace {

constexpr double kDay = 86400.0;
constexpr double kPi = 3.14159265358979323846;

std::string ClimatePath() {
    // Source/PlanetSimTests/Private/WeatherCore/ -> project root.
    const std::filesystem::path root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path().parent_path();
    return (root / "Data" / "Weather" / "earth_climate.bin").string();
}

std::shared_ptr<const ClimateGrid> EarthClimate() {
    static std::shared_ptr<ClimateGrid> grid = [] {
        auto g = std::make_shared<ClimateGrid>();
        g->Load(ClimatePath());
        return g;
    }();
    return grid;
}

// Seconds since J2000 for a day in 2027 (day 0 = 1 January), at a UTC hour.
double Ut2027(int dayOfYear, double hour = 12.0) {
    // 1 January 2027 00:00 is 9862 days after 1 January 2000 00:00, half a day before J2000 + 9862 d.
    return (9862.0 - 0.5 + dayOfYear) * kDay + hour * 3600.0;
}

// Area-weighted mean of f(sample) over a latitude/longitude box on a coarse grid.
template <typename F>
double BoxMean(const WeatherModel& model, const WeatherContext& context, double lat0, double lat1, double lon0, double lon1, F f, double step = 2.0) {
    double sum = 0.0, weight = 0.0;
    for (double lat = lat0 + step * 0.5; lat < lat1; lat += step) {
        const double w = std::cos(lat * kPi / 180.0);
        for (double lon = lon0 + step * 0.5; lon < lon1; lon += step) {
            sum += w * f(model.Sample(lat, lon, context));
            weight += w;
        }
    }
    return weight > 0.0 ? sum / weight : 0.0;
}

double Deep(const WeatherSample& s) { return s.low * (s.convective > 0.6 ? 1.0 : 0.0); }

// Set PLANETSIM_WEATHER_DUMP to a folder to get the maps as raw RGBA (720 x 360) for a look.
std::string DumpFolder() {
#if defined(_MSC_VER)
    char* value = nullptr;
    size_t length = 0;
    std::string folder;
    if (_dupenv_s(&value, &length, "PLANETSIM_WEATHER_DUMP") == 0 && value) {
        folder = value;
    }
    std::free(value);
    return folder;
#else
    const char* value = std::getenv("PLANETSIM_WEATHER_DUMP");
    return value ? value : "";
#endif
}

void DumpIfAsked(const WeatherModel& model, double ut, const char* name) {
    const std::string folder = DumpFolder();
    if (folder.empty()) {
        return;
    }
    std::vector<uint8_t> a, b;
    model.BuildMaps(ut, 720, 360, a, b);
    std::ofstream out(folder + "/" + name + ".rgba", std::ios::binary);
    out.write(reinterpret_cast<const char*>(a.data()), static_cast<std::streamsize>(a.size()));
}

}  // namespace

ASTRO_TEST("Weather/the climate grid knows land, sea and cool coasts") {
    const auto climate = EarthClimate();
    ASTRO_CHECK(climate->Valid());
    ASTRO_CHECK(climate->Width() == 360 && climate->Height() == 180);
    // The home planet (Data/Planet/home.txt); distances as on an Earth-size globe.
    ASTRO_CHECK(climate->Sample(40.0, -100.0).land > 0.9);          // the home continent
    ASTRO_CHECK(climate->Sample(0.0, -150.0).land < 0.01);          // the western ocean
    ASTRO_CHECK(climate->Sample(0.0, -150.0).coast > 1500.0);
    ASTRO_CHECK(climate->Sample(69.5, 29.5).coast < -1200.0);       // deep in the northern lands
    ASTRO_CHECK(climate->Sample(-22.5, -68.5).upwelling > 0.3);     // off the red land's west coast
    ASTRO_CHECK(climate->Sample(25.0, -60.0).upwelling < 0.05);     // the open central ocean
    ASTRO_CHECK(climate->Sample(10.5, 32.5).elevation > 3500.0);    // Sunland's Spine
}

ASTRO_TEST("Weather/the same time gives the same sky") {
    const WeatherModel model(EarthClimate());
    std::vector<uint8_t> a1, b1, a2, b2;
    model.BuildMaps(Ut2027(100), 90, 45, a1, b1);
    model.BuildMaps(Ut2027(100), 90, 45, a2, b2);
    ASTRO_CHECK(a1 == a2 && b1 == b2);
    const WeatherModel other(EarthClimate(), WeatherSettings{7});
    std::vector<uint8_t> a3, b3;
    other.BuildMaps(Ut2027(100), 90, 45, a3, b3);
    ASTRO_CHECK(a1 != a3);  // another seed, another sky
}

ASTRO_TEST("Weather/the rain belt follows the sun") {
    const WeatherModel model(EarthClimate());
    // Latitude of the strongest deep convection over the Indian Ocean and South Asia, July vs January.
    auto peak = [&](int day) {
        const WeatherContext context = model.MakeContext(Ut2027(day, 9.0));
        double best = -1.0, bestLat = 0.0;
        for (double lat = -30.0; lat <= 30.0; lat += 2.0) {
            const double v = BoxMean(model, context, lat - 1.0, lat + 1.0, 60.0, 100.0, Deep, 1.0);
            if (v > best) {
                best = v;
                bestLat = lat;
            }
        }
        return bestLat;
    };
    const double july = peak(195), january = peak(15);
    std::printf("  monsoon rain belt: %.0f deg in July, %.0f deg in January\n", july, january);
    ASTRO_CHECK(july > 5.0);
    ASTRO_CHECK(january < july - 10.0);
}

ASTRO_TEST("Weather/the subtropics are clearer than the rain belt") {
    // Over the year: on a single day a front can fill one side's subtropics (0.9 to 5 times as much, whatever the seed).
    const WeatherModel model(EarthClimate());
    double belt = 0.0, north = 0.0, south = 0.0;
    for (int day = 15; day < 365; day += 30) {
        const WeatherContext context = model.MakeContext(Ut2027(day));
        const auto deepAndHigh = [](const WeatherSample& s) { return Deep(s) + s.high; };
        belt += BoxMean(model, context, 0.0, 12.0, -180.0, 180.0, deepAndHigh);
        north += BoxMean(model, context, 20.0, 32.0, -180.0, 180.0, deepAndHigh);
        south += BoxMean(model, context, -32.0, -20.0, -180.0, 180.0, deepAndHigh);
    }
    std::printf("  rain belt: %.2f times the northern subtropics' cloud, %.2f times the southern\n", belt / north, belt / south);
    ASTRO_CHECK(belt > 1.8 * north);
    ASTRO_CHECK(belt > 1.8 * south);
}

ASTRO_TEST("Weather/about two thirds of the Earth is cloudy") {
    const WeatherModel model(EarthClimate());
    double mean = 0.0;
    const int days = 8;
    for (int i = 0; i < days; ++i) {
        const int day = 15 + 45 * i;
        const WeatherContext context = model.MakeContext(Ut2027(day, 6.0));
        const double cover = BoxMean(model, context, -90.0, 90.0, -180.0, 180.0, [](const WeatherSample& s) { return s.TotalCover(); }, 3.0);
        std::printf("  day %d: global cloud cover %.2f, %zu storms\n", day, cover, context.storms.size());
        ASTRO_CHECK(cover > 0.5 && cover < 0.78);
        mean += cover / days;
    }
    ASTRO_CHECK(mean > 0.55 && mean < 0.78);
    DumpIfAsked(model, Ut2027(253, 15.0), "september");
    DumpIfAsked(model, Ut2027(15, 15.0), "january");
}

ASTRO_TEST("Weather/storms drift east and live for days") {
    const WeatherModel model(EarthClimate());
    const double ut = Ut2027(20);
    const std::vector<Storm> now = model.StormsAt(ut);
    const std::vector<Storm> later = model.StormsAt(ut + 0.5 * kDay);
    int extratropical = 0, checked = 0, east = 0;
    for (const Storm& s : now) {
        if (s.kind != StormKind::Extratropical) continue;
        ++extratropical;
        for (const Storm& t : later) {
            if (t.id == s.id) {
                ++checked;
                double dlon = t.longitude - s.longitude;
                dlon -= 360.0 * std::round(dlon / 360.0);
                east += dlon > 1.0 ? 1 : 0;
                ASTRO_CHECK(std::fabs(t.latitude) >= std::fabs(s.latitude) - 0.5);  // poleward or steady
            }
        }
    }
    std::printf("  %d extratropical cyclones, %d followed, %d moved east\n", extratropical, checked, east);
    ASTRO_CHECK(extratropical >= 6 && extratropical <= 30);
    ASTRO_CHECK(checked >= 3);
    ASTRO_CHECK(east == checked);
}

ASTRO_TEST("Weather/tropical cyclones come in season") {
    // (Out of the game for now: the settings leave them out unless asked.)
    for (const Storm& s : WeatherModel(EarthClimate()).StormsAt(Ut2027(250))) {
        ASTRO_CHECK(s.kind != StormKind::Tropical);
    }
    WeatherSettings settings;
    settings.tropicalCyclones = true;
    const WeatherModel model(EarthClimate(), settings);
    int september = 0, march = 0, atlanticMarch = 0;
    for (int d = 0; d < 20; ++d) {
        for (const Storm& s : model.StormsAt(Ut2027(245 + d))) {
            september += s.kind == StormKind::Tropical && s.latitude > 0.0 ? 1 : 0;
        }
        for (const Storm& s : model.StormsAt(Ut2027(70 + d))) {
            const bool tropical = s.kind == StormKind::Tropical;
            march += tropical && s.latitude > 0.0 ? 1 : 0;
            atlanticMarch += tropical && s.latitude > 0.0 && s.longitude > -100.0 && s.longitude < 0.0 ? 1 : 0;
        }
    }
    std::printf("  northern tropical cyclone-days: %d in September, %d in March\n", september, march);
    ASTRO_CHECK(september > 20);
    ASTRO_CHECK(march < september / 4);
    ASTRO_CHECK(atlanticMarch == 0);
}

ASTRO_TEST("Weather/strong cyclones have an eye") {
    Storm storm;
    storm.kind = StormKind::Tropical;
    storm.radius = 450.0;
    storm.intensity = 0.2;  // a depression: not organised yet
    ASTRO_CHECK(weather::CoreOf(storm).reach == 0.0);
    storm.intensity = 0.4;  // an overcast shield, without an eye
    ASTRO_CHECK(weather::CoreOf(storm).reach > 10.0);
    ASTRO_CHECK(weather::CoreOf(storm).eye == 0.0);
    storm.intensity = 0.9;
    const weather::CycloneCore strong = weather::CoreOf(storm);
    ASTRO_CHECK(strong.reach > 150.0 && strong.reach < 300.0);
    ASTRO_CHECK(strong.eye > 10.0 && strong.eye < 35.0);
    storm.kind = StormKind::Extratropical;
    ASTRO_CHECK(weather::CoreOf(storm).reach == 0.0);
}

ASTRO_TEST("Weather/stratocumulus decks lie off the cool west coasts") {
    const WeatherModel model(EarthClimate());
    const WeatherContext context = model.MakeContext(Ut2027(250, 12.0));
    // Off the red land's west coast (the home planet's Peru), and the dry south-west of the home
    // continent (its Sahara).
    const double deck = BoxMean(model, context, -25.0, -18.0, -76.0, -68.0, [](const WeatherSample& s) { return s.low; }, 1.0);
    const double deckDepth = BoxMean(model, context, -25.0, -18.0, -76.0, -68.0, [](const WeatherSample& s) { return s.convective; }, 1.0);
    // (A desert has its cloudy days too: the mean of twelve, spread over the year.)
    double desert = 0.0;
    for (int day = 10; day < 370; day += 30) {
        const WeatherContext then = model.MakeContext(Ut2027(day, 12.0));
        desert += BoxMean(model, then, 22.0, 30.0, -125.0, -110.0, [](const WeatherSample& s) { return s.TotalCover(); }, 1.0) / 12.0;
    }
    std::printf("  off the red land: low cover %.2f, depth %.2f; desert total cover %.2f\n", deck, deckDepth, desert);
    ASTRO_CHECK(deck > 0.5);
    ASTRO_CHECK(deckDepth < 0.25);
    ASTRO_CHECK(desert < 0.3);
}

ASTRO_TEST("Weather/clouds change smoothly from minute to minute") {
    const WeatherModel model(EarthClimate());
    std::vector<uint8_t> a1, b1, a2, b2;
    const double ut = Ut2027(130, 10.0);
    model.BuildMaps(ut, 180, 90, a1, b1);
    model.BuildMaps(ut + 600.0, 180, 90, a2, b2);
    double total = 0.0;
    int worst = 0, jumps = 0;
    size_t worstIndex = 0;
    for (size_t i = 0; i < a1.size(); ++i) {
        const int d = std::abs(static_cast<int>(a1[i]) - static_cast<int>(a2[i]));
        total += d;
        jumps += d > 64 ? 1 : 0;
        if (d > worst) {
            worst = d;
            worstIndex = i;
        }
    }
    const double mean = total / a1.size() / 255.0;
    const size_t texel = worstIndex / 4;
    std::printf("  10 minutes: mean change %.4f, largest %d/255 (channel %zu at %.0f, %.0f)\n", mean, worst, worstIndex % 4,
                90.0 - (static_cast<double>(texel / 180) + 0.5) * 2.0, -180.0 + (static_cast<double>(texel % 180) + 0.5) * 2.0);
    std::printf("  %d of %zu values jumped by more than a quarter\n", jumps, a1.size());
    // Weather evolves over hours: a few percent per 10 minutes, and hardly anything pops.
    ASTRO_CHECK(mean < 0.02);
    ASTRO_CHECK(jumps < static_cast<int>(a1.size() / 200));
    // And after a day the sky is different.
    model.BuildMaps(ut + kDay, 180, 90, a2, b2);
    double dayTotal = 0.0;
    for (size_t i = 0; i < a1.size(); ++i) {
        dayTotal += std::abs(static_cast<int>(a1[i]) - static_cast<int>(a2[i]));
    }
    ASTRO_CHECK(dayTotal / a1.size() / 255.0 > 0.04);
}

ASTRO_TEST("Weather/samples stay in range and cumulonimbus needs instability") {
    const WeatherModel model(EarthClimate());
    const WeatherContext context = model.MakeContext(Ut2027(180, 3.0));
    for (double lat = -88.0; lat <= 88.0; lat += 4.0) {
        for (double lon = -178.0; lon <= 178.0; lon += 4.0) {
            const WeatherSample s = model.Sample(lat, lon, context);
            for (const double v : {s.low, s.convective, s.mid, s.high, s.precipitation}) {
                ASTRO_CHECK(v >= 0.0 && v <= 1.0);
            }
            ASTRO_CHECK(s.cloudBase > 0.0 && s.cloudBase < 4.0);
            ASTRO_CHECK(std::fabs(s.windEast) < 120.0 && std::fabs(s.windNorth) < 120.0);
        }
    }
    // No thunderstorms over the Antarctic plateau.
    const double antarctica = BoxMean(model, context, -88.0, -75.0, -180.0, 180.0, Deep, 2.0);
    ASTRO_CHECK(antarctica < 0.02);
    ASTRO_CHECK_NEAR(WeatherModel::TropopauseKm(0.0), 16.5, 0.01);
    ASTRO_CHECK(WeatherModel::TropopauseKm(75.0) < 10.0);
}

ASTRO_TEST("Weather/the aurora is mostly quiet, with storms now and then, and never jumps") {
    const double start = Ut2027(1, 0.0);
    double total = 0.0, largest = 0.0, step = 0.0, last = AuroraActivity(start);
    int stormy = 0, samples = 0;
    for (double t = 0.0; t < 365.0 * kDay; t += 600.0) {
        const double a = AuroraActivity(start + t);
        ASTRO_CHECK(a >= 0.0 && a <= 1.0);
        step = std::max(step, std::fabs(a - last));
        last = a;
        total += a;
        largest = std::max(largest, a);
        stormy += a > 0.6 ? 1 : 0;
        ++samples;
    }
    std::printf("  a year: mean %.2f, largest %.2f, above 0.6 for %.1f%% of the time, largest change in 10 minutes %.3f\n", total / samples, largest,
                100.0 * stormy / samples, step);
    ASTRO_CHECK(total / samples > 0.25 && total / samples < 0.5);
    ASTRO_CHECK(largest > 0.75);
    ASTRO_CHECK(stormy > 0 && stormy < samples / 8);
    ASTRO_CHECK(step < 0.12);
    ASTRO_CHECK_NEAR(AuroraActivity(start + 1234.5), AuroraActivity(start + 1234.5), 0.0);
    // Over Iceland and northern Norway at night (66-68 degrees geomagnetic), further south in a storm.
    const double quiet = AuroraColatitudeDeg(0.3, 1.0), storm = AuroraColatitudeDeg(1.0, 1.0);
    ASTRO_CHECK(quiet > 20.0 && quiet < 23.0);
    ASTRO_CHECK(storm > quiet + 7.0);
    ASTRO_CHECK(AuroraColatitudeDeg(0.3, -1.0) < quiet - 5.0);
}
