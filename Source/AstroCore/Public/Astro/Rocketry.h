// AstroCore: rocket equation and engine helpers.
#pragma once

#include "Astro/Constants.h"

#include <algorithm>
#include <cmath>

namespace astro {

// Tsiolkovsky rocket equation, m/s.
inline double DeltaV(double isp, double wetMass, double dryMass) {
    return isp * kG0 * std::log(wetMass / dryMass);
}

// Propellant mass flow of an engine, kg/s.
inline double MassFlowRate(double thrust, double isp) {
    return thrust / (isp * kG0);
}

// Time to deliver deltaV at constant thrust starting from startMass, s.
inline double BurnTime(double deltaV, double thrust, double isp, double startMass) {
    const double endMass = startMass * std::exp(-deltaV / (isp * kG0));
    return (startMass - endMass) / MassFlowRate(thrust, isp);
}

inline double SurfaceGravity(double mu, double radius) {
    return mu / (radius * radius);
}

inline double ThrustToWeight(double thrust, double mass, double gravity) {
    return thrust / (mass * gravity);
}

// Specific impulse at an ambient pressure, interpolated linearly between the
// vacuum and sea-level values (extrapolated above 1 atm, never below zero).
inline double IspAtPressure(double ispVacuum, double ispSeaLevel, double pressurePa) {
    const double atmospheres = std::max(0.0, pressurePa / kStandardAtmosphere);
    return std::max(0.0, ispVacuum - (ispVacuum - ispSeaLevel) * atmospheres);
}

}  // namespace astro
