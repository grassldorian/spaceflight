// AstroCore: physical constants and unit conversions. SI units throughout.
#pragma once

namespace astro {

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kTwoPi = 2.0 * kPi;
inline constexpr double kHalfPi = 0.5 * kPi;
inline constexpr double kDegToRad = kPi / 180.0;
inline constexpr double kRadToDeg = 180.0 / kPi;

// Newtonian constant of gravitation (CODATA 2018), m^3 kg^-1 s^-2.
inline constexpr double kGravitationalConstant = 6.67430e-11;

// Astronomical unit (IAU 2012), m.
inline constexpr double kAU = 149597870700.0;

// Standard gravity, m/s^2. Used for specific impulse.
inline constexpr double kG0 = 9.80665;

// Stefan-Boltzmann constant, W m^-2 K^-4.
inline constexpr double kStefanBoltzmann = 5.670374419e-8;

// Universal gas constant as used by the US Standard Atmosphere 1976, J/(mol K).
inline constexpr double kGasConstantUS76 = 8.31432;

inline constexpr double kSecondsPerDay = 86400.0;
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
