// AstroCore: basic orbital maneuver maths.
#pragma once

#include "Astro/Constants.h"

#include <cmath>

namespace astro {

// Speed at radius r on an orbit with semi-major axis a (vis-viva).
inline double VisVivaSpeed(double r, double semiMajorAxis, double mu) {
    return std::sqrt(mu * (2.0 / r - 1.0 / semiMajorAxis));
}

inline double CircularSpeed(double r, double mu) { return std::sqrt(mu / r); }

inline double EscapeSpeed(double r, double mu) { return std::sqrt(2.0 * mu / r); }

struct HohmannTransfer {
    double deltaV1 = 0.0;       // burn at r1, m/s
    double deltaV2 = 0.0;       // burn at r2, m/s
    double totalDeltaV = 0.0;   // m/s
    double transferTime = 0.0;  // s, half the transfer orbit
};

// Coplanar Hohmann transfer between circular orbits of radius r1 and r2.
inline HohmannTransfer Hohmann(double r1, double r2, double mu) {
    const double a = 0.5 * (r1 + r2);
    HohmannTransfer t;
    t.deltaV1 = std::fabs(VisVivaSpeed(r1, a, mu) - CircularSpeed(r1, mu));
    t.deltaV2 = std::fabs(CircularSpeed(r2, mu) - VisVivaSpeed(r2, a, mu));
    t.totalDeltaV = t.deltaV1 + t.deltaV2;
    t.transferTime = kPi * std::sqrt(a * a * a / mu);
    return t;
}

}  // namespace astro
