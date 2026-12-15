#include "Astro/Atmosphere.h"

#include "Astro/Constants.h"

#include <array>
#include <cmath>

namespace astro {

namespace {

// ---- US Standard Atmosphere 1976 -------------------------------------------

constexpr double kUS76MolarMass = 0.0289644;     // kg/mol, sea-level air
constexpr double kUS76EarthRadius = 6356766.0;   // m, for geopotential altitude
constexpr double kAirGamma = 1.4;

struct US76Layer {
    double baseGeopotentialAltitude;  // m
    double baseTemperature;           // K (molecular-scale)
    double lapseRate;                 // K/m
};

constexpr std::array<US76Layer, 7> kLayers = {{
    {0.0, 288.15, -0.0065},
    {11000.0, 216.65, 0.0},
    {20000.0, 216.65, 0.0010},
    {32000.0, 228.65, 0.0028},
    {47000.0, 270.65, 0.0},
    {51000.0, 270.65, -0.0028},
    {71000.0, 214.65, -0.0020},
}};
constexpr double kTopGeopotentialAltitude = 84852.0;  // = 86 km geometric

double LayerPressure(const US76Layer& layer, double basePressure, double geopotentialAltitude, double temperature) {
    const double dh = geopotentialAltitude - layer.baseGeopotentialAltitude;
    const double exponentFactor = kG0 * kUS76MolarMass / kGasConstantUS76;
    if (layer.lapseRate == 0.0) {
        return basePressure * std::exp(-exponentFactor * dh / layer.baseTemperature);
    }
    return basePressure * std::pow(layer.baseTemperature / temperature, exponentFactor / layer.lapseRate);
}

// Base pressure of each layer, chained from sea level so the profile is continuous.
const std::array<double, 7>& LayerBasePressures() {
    static const std::array<double, 7> pressures = [] {
        std::array<double, 7> p{};
        p[0] = kStandardAtmosphere;
        for (size_t i = 1; i < kLayers.size(); ++i) {
            const US76Layer& below = kLayers[i - 1];
            const double h = kLayers[i].baseGeopotentialAltitude;
            const double t = below.baseTemperature + below.lapseRate * (h - below.baseGeopotentialAltitude);
            p[i] = LayerPressure(below, p[i - 1], h, t);
        }
        return p;
    }();
    return pressures;
}

// US76 table above 86 km (geometric altitude).
struct US76TableRow {
    double altitude;     // m
    double temperature;  // K
    double pressure;     // Pa
    double density;      // kg/m^3
};

constexpr std::array<US76TableRow, 20> kUpperTable = {{
    {86000.0, 186.87, 3.7338e-1, 6.958e-6},
    {90000.0, 186.87, 1.8359e-1, 3.416e-6},
    {95000.0, 188.42, 7.5966e-2, 1.393e-6},
    {100000.0, 195.08, 3.2011e-2, 5.604e-7},
    {110000.0, 240.00, 7.1042e-3, 9.708e-8},
    {120000.0, 360.00, 2.5382e-3, 2.222e-8},
    {130000.0, 469.27, 1.2505e-3, 8.152e-9},
    {140000.0, 559.63, 7.2028e-4, 3.831e-9},
    {150000.0, 634.39, 4.5422e-4, 2.076e-9},
    {160000.0, 696.29, 3.0395e-4, 1.233e-9},
    {180000.0, 787.55, 1.5163e-4, 5.194e-10},
    {200000.0, 854.56, 8.4736e-5, 2.541e-10},
    {250000.0, 941.33, 2.4767e-5, 6.073e-11},
    {300000.0, 976.01, 8.7704e-6, 1.916e-11},
    {400000.0, 995.83, 1.4518e-6, 2.803e-12},
    {500000.0, 999.24, 3.0236e-7, 5.215e-13},
    {600000.0, 999.85, 8.2130e-8, 1.137e-13},
    {700000.0, 999.97, 3.1908e-8, 3.070e-14},
    {800000.0, 999.99, 1.7036e-8, 1.136e-14},
    {1000000.0, 1000.00, 7.5138e-9, 3.561e-15},
}};

double SpeedOfSound(double gamma, double specificGasConstant, double temperature) {
    return std::sqrt(gamma * specificGasConstant * temperature);
}

AtmosphereSample US76Upper(double z) {
    size_t i = 0;
    while (i + 2 < kUpperTable.size() && z > kUpperTable[i + 1].altitude) {
        ++i;
    }
    const US76TableRow& lo = kUpperTable[i];
    const US76TableRow& hi = kUpperTable[i + 1];
    const double f = (z - lo.altitude) / (hi.altitude - lo.altitude);
    AtmosphereSample s;
    s.temperature = lo.temperature + (hi.temperature - lo.temperature) * f;
    // Pressure and density fall roughly exponentially: interpolate their logarithms.
    s.pressure = std::exp(std::log(lo.pressure) + (std::log(hi.pressure) - std::log(lo.pressure)) * f);
    s.density = std::exp(std::log(lo.density) + (std::log(hi.density) - std::log(lo.density)) * f);
    // Composition changes up here; sea-level air constants are a rough but harmless approximation.
    s.speedOfSound = SpeedOfSound(kAirGamma, kGasConstantUS76 / kUS76MolarMass, s.temperature);
    return s;
}

// ---- Mars ------------------------------------------------------------------

constexpr double kMarsGasConstant = 191.8;  // J/(kg K), CO2-dominated
constexpr double kMarsGamma = 1.29;
constexpr double kMarsMinTemperature = 140.0;

}  // namespace

AtmosphereSample SampleUS76(double geometricAltitude) {
    if (geometricAltitude > kUpperTable.back().altitude) {
        return {};
    }
    if (geometricAltitude >= kUpperTable.front().altitude) {
        return US76Upper(geometricAltitude);
    }

    const double z = geometricAltitude < -5000.0 ? -5000.0 : geometricAltitude;
    const double h = kUS76EarthRadius * z / (kUS76EarthRadius + z);  // geopotential altitude

    size_t layerIndex = 0;
    while (layerIndex + 1 < kLayers.size() && h >= kLayers[layerIndex + 1].baseGeopotentialAltitude) {
        ++layerIndex;
    }
    const US76Layer& layer = kLayers[layerIndex];
    const double clampedH = h > kTopGeopotentialAltitude ? kTopGeopotentialAltitude : h;
    const double molecularTemperature = layer.baseTemperature + layer.lapseRate * (clampedH - layer.baseGeopotentialAltitude);

    AtmosphereSample s;
    s.pressure = LayerPressure(layer, LayerBasePressures()[layerIndex], clampedH, molecularTemperature);
    s.density = s.pressure * kUS76MolarMass / (kGasConstantUS76 * molecularTemperature);
    // Below 80 km the molar mass is constant, so kinetic = molecular-scale temperature.
    // From 80-86 km it falls by under 0.05%; that small difference is ignored.
    s.temperature = molecularTemperature;
    s.speedOfSound = SpeedOfSound(kAirGamma, kGasConstantUS76 / kUS76MolarMass, molecularTemperature);
    return s;
}

AtmosphereSample SampleMars(double altitude) {
    const double h = altitude < 0.0 ? 0.0 : altitude;
    double celsius = (h > 7000.0) ? (-23.4 - 0.00222 * h) : (-31.0 - 0.000998 * h);
    double kelvin = celsius + 273.15;
    if (kelvin < kMarsMinTemperature) {
        kelvin = kMarsMinTemperature;
    }
    AtmosphereSample s;
    s.pressure = 699.0 * std::exp(-0.00009 * h);
    s.temperature = kelvin;
    s.density = s.pressure / (kMarsGasConstant * kelvin);
    s.speedOfSound = SpeedOfSound(kMarsGamma, kMarsGasConstant, kelvin);
    return s;
}

AtmosphereSample SampleAtmosphere(const BodyInfo& body, double altitude) {
    if (altitude > body.atmosphereHeight) {
        return {};
    }
    const double real = altitude / kAirScale;
    switch (body.atmosphere) {
        case AtmosphereModel::EarthUS76: return SampleUS76(real);
        case AtmosphereModel::Mars: return SampleMars(real);
        case AtmosphereModel::None:
        default: return {};
    }
}

double SuttonGravesConstant(const BodyInfo& body) {
    switch (body.atmosphere) {
    case AtmosphereModel::EarthUS76:
        return 1.7415e-4;  // air
    case AtmosphereModel::Mars:
        return 1.9027e-4;  // CO2
    default:
        return 0.0;
    }
}

}  // namespace astro
