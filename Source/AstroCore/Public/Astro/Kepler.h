// AstroCore: Kepler's equation and anomaly conversions.
#pragma once

namespace astro {

// Wraps an angle to [-pi, pi).
double WrapAnglePi(double angle);
// Wraps an angle to [0, 2pi).
double WrapAngle2Pi(double angle);

// Solves M = E - e sin E for the eccentric anomaly E (0 <= e < 1).
// Accepts any M; the result keeps the same number of whole revolutions as M.
// Uses a bracketed Newton iteration, so it converges for every e < 1.
double SolveKeplerElliptic(double meanAnomaly, double eccentricity);

// Solves M = e sinh H - H for the hyperbolic anomaly H (e > 1).
double SolveKeplerHyperbolic(double meanAnomaly, double eccentricity);

double TrueFromEccentricAnomaly(double eccentricAnomaly, double eccentricity);
double EccentricFromTrueAnomaly(double trueAnomaly, double eccentricity);
double TrueFromHyperbolicAnomaly(double hyperbolicAnomaly, double eccentricity);
// Only valid for |trueAnomaly| below the asymptote angle acos(-1/e).
double HyperbolicFromTrueAnomaly(double trueAnomaly, double eccentricity);

double MeanFromEccentricAnomaly(double eccentricAnomaly, double eccentricity);
double MeanFromHyperbolicAnomaly(double hyperbolicAnomaly, double eccentricity);

}  // namespace astro
