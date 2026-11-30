// AstroCore: Kepler's equation and anomaly conversions.
#pragma once

#include "Astro/AstroApi.h"

namespace astro {

// Wraps an angle to [-pi, pi).
ASTROCORE_API double WrapAnglePi(double angle);
// Wraps an angle to [0, 2pi).
ASTROCORE_API double WrapAngle2Pi(double angle);

// Solves M = E - e sin E for the eccentric anomaly E (0 <= e < 1).
// Accepts any M; the result keeps the same number of whole revolutions as M.
// Uses a bracketed Newton iteration, so it converges for every e < 1.
ASTROCORE_API double SolveKeplerElliptic(double meanAnomaly, double eccentricity);

// Solves M = e sinh H - H for the hyperbolic anomaly H (e > 1).
ASTROCORE_API double SolveKeplerHyperbolic(double meanAnomaly, double eccentricity);

ASTROCORE_API double TrueFromEccentricAnomaly(double eccentricAnomaly, double eccentricity);
ASTROCORE_API double EccentricFromTrueAnomaly(double trueAnomaly, double eccentricity);
ASTROCORE_API double TrueFromHyperbolicAnomaly(double hyperbolicAnomaly, double eccentricity);
// Only valid for |trueAnomaly| below the asymptote angle acos(-1/e).
ASTROCORE_API double HyperbolicFromTrueAnomaly(double trueAnomaly, double eccentricity);

ASTROCORE_API double MeanFromEccentricAnomaly(double eccentricAnomaly, double eccentricity);
ASTROCORE_API double MeanFromHyperbolicAnomaly(double hyperbolicAnomaly, double eccentricity);

}  // namespace astro
