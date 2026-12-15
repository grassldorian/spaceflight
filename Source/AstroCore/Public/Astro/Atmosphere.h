// AstroCore: atmosphere models (pressure, temperature, density, speed of sound
// versus altitude).
#pragma once

#include "Astro/AstroApi.h"

#include "Astro/SolarSystem.h"

namespace astro {

struct AtmosphereSample {
    double pressure = 0.0;      // Pa
    double temperature = 0.0;   // K (kinetic temperature)
    double density = 0.0;       // kg/m^3
    double speedOfSound = 0.0;  // m/s
};

// US Standard Atmosphere 1976. Exact layer formulas for 0-86 km (geometric
// altitude), table interpolation from 86-1000 km, and vacuum above 1000 km.
// Below sea level, the troposphere formula is extrapolated down to -5 km.
ASTROCORE_API AtmosphereSample SampleUS76(double geometricAltitude);

// Simple Mars model (NASA Glenn Research Center), with temperature held at
// 140 K or above in the upper atmosphere so density stays physical.
ASTROCORE_API AtmosphereSample SampleMars(double altitude);

// Samples a body's atmosphere model at an altitude in the game, where air reaches kAirScale
// times as high as the models say; returns vacuum above the atmosphere height and for
// bodies without an atmosphere.
ASTROCORE_API AtmosphereSample SampleAtmosphere(const BodyInfo& body, double altitude);

// Sutton-Graves stagnation heating constant k of a body's atmosphere gas, for
// q = k * sqrt(rho / nose radius) * v^3 in SI units (W/m^2). 0 without an atmosphere.
ASTROCORE_API double SuttonGravesConstant(const BodyInfo& body);

}  // namespace astro
