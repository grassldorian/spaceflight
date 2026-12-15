// AstroCore: physical constants and unit conversions. SI units throughout.
#pragma once

namespace astro {

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kTwoPi = 2.0 * kPi;
inline constexpr double kHalfPi = 0.5 * kPi;
inline constexpr double kDegToRad = kPi / 180.0;
inline constexpr double kRadToDeg = 180.0 / kPi;

// The game's universe is the Solar System made smaller, with everything in proportion: lengths
// (radii and distances) are a fifth of the real ones and gravity at the surfaces is as it was, so
// gravitational parameters shrink by the square, and speeds and times (days, months and years too)
// by the square root. Orbits keep their shapes and the sky its dates, seasons and phases. Parts,
// engines, people and buildings are real.
inline constexpr double kUniverseScale = 0.2;
inline constexpr double kTimeScale = 0.44721359549995793928;  // sqrt(kUniverseScale): speeds and times
// Air thins out over 65% of the real height: a fifth would be gone before a rocket is fast, and all
// of it would look five times too thick from orbit.
inline constexpr double kAirScale = 0.65;

// Newtonian constant of gravitation (CODATA 2018), m^3 kg^-1 s^-2.
inline constexpr double kGravitationalConstant = 6.67430e-11;

// Astronomical unit (IAU 2012) in this universe, m.
inline constexpr double kAU = 149597870700.0 * kUniverseScale;

// Standard gravity, m/s^2. Used for specific impulse.
inline constexpr double kG0 = 9.80665;

// Stefan-Boltzmann constant, W m^-2 K^-4.
inline constexpr double kStefanBoltzmann = 5.670374419e-8;

// Universal gas constant as used by the US Standard Atmosphere 1976, J/(mol K).
inline constexpr double kGasConstantUS76 = 8.31432;

// A day of the calendar, s (10 h 44 min): what the ephemeris and the home planet's rotation count in.
inline constexpr double kRealSecondsPerDay = 86400.0;
inline constexpr double kSecondsPerDay = kRealSecondsPerDay * kTimeScale;
inline constexpr double kDaysPerJulianYear = 365.25;
inline constexpr double kDaysPerJulianCentury = 36525.0;
inline constexpr double kSecondsPerJulianCentury = kSecondsPerDay * kDaysPerJulianCentury;

// Julian date of the J2000.0 epoch (2000-01-01 12:00 TT).
inline constexpr double kJ2000JulianDate = 2451545.0;

// Mean obliquity of the ecliptic at J2000 (IAU 2006: 84381.406 arcsec).
inline constexpr double kObliquityJ2000 = (84381.406 / 3600.0) * kDegToRad;

// Standard sea-level pressure, Pa.
inline constexpr double kStandardAtmosphere = 101325.0;

}  // namespace astro
