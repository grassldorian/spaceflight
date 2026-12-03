#include "Weather/Aurora.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace weather {

namespace {

// 0..1, fixed for a whole number and a purpose.
double HashUnit(int64_t index, uint64_t purpose) {
    uint64_t x = static_cast<uint64_t>(index) * 0x9E3779B97F4A7C15ull + purpose * 0xD1B54A32D192ED03ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    x ^= x >> 31;
    return static_cast<double>(x >> 11) / 9007199254740992.0;
}

// Smooth noise in time, 0..1.
double TimeNoise(double ut, double period, uint64_t purpose) {
    const double t = ut / period;
    const double i = std::floor(t);
    const double f = t - i;
    const double s = f * f * (3.0 - 2.0 * f);
    const int64_t k = static_cast<int64_t>(i);
    return HashUnit(k, purpose) * (1.0 - s) + HashUnit(k + 1, purpose) * s;
}

}  // namespace

double AuroraActivity(double ut) {
    constexpr double kHour = 3600.0, kWindow = 5.0 * 86400.0;
    double activity = 0.16 + 0.3 * TimeNoise(ut, 7.0 * kHour, 1) + 0.12 * (TimeNoise(ut, 0.6 * kHour, 2) - 0.5);
    // Storms: in three of five windows of five days, rising in hours and dying away over a day
    // or so. Most are small.
    const int64_t window = static_cast<int64_t>(std::floor(ut / kWindow));
    for (int64_t k = window - 1; k <= window; ++k) {
        if (HashUnit(k, 10) > 0.6) {
            continue;
        }
        const double start = (static_cast<double>(k) + HashUnit(k, 11)) * kWindow;
        const double hours = (ut - start) / kHour;
        if (hours <= 0.0) {
            continue;
        }
        const double size = HashUnit(k, 12);
        const double peak = 0.2 + 0.7 * size * size;
        const double length = 8.0 + 20.0 * HashUnit(k, 13);
        activity += peak * (1.0 - std::exp(-hours / 2.5)) * std::exp(-hours / length) * (0.7 + 0.3 * TimeNoise(ut, 1.5 * kHour, 3));
    }
    return std::clamp(activity, 0.0, 1.0);
}

double AuroraColatitudeDeg(double activity, double cosMidnight) { return 17.0 + 3.2 * cosMidnight + 10.0 * activity * activity; }

}  // namespace weather
