// WeatherCore: when and where there is aurora on Earth. Drawn by Shaders/Public/Aurora.ush.
#pragma once

#include "Weather/WeatherApi.h"

namespace weather {

// The north geomagnetic pole (dipole, 2025). The southern one is opposite.
inline constexpr double kGeomagneticPoleLatitudeDeg = 80.7;
inline constexpr double kGeomagneticPoleLongitudeDeg = -72.7;

// How active the aurora is at a time (UT, s since J2000): 0 quiet .. 1 a great storm, mostly
// 0.2-0.5. A pure function of time, like the rest of the weather.
WEATHERCORE_API double AuroraActivity(double ut);

// How far from the geomagnetic pole the middle of the oval is (degrees). cosMidnight: 1 on the
// midnight side, -1 on the noon side. The shader has the same formula.
WEATHERCORE_API double AuroraColatitudeDeg(double activity, double cosMidnight);

}  // namespace weather
