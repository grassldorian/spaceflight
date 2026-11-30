// AstroCore: two-body Keplerian orbits (elliptic and hyperbolic).
//
// This is the "on rails" model. A vessel far from the player, or any vessel
// during high time warp, is stored as an Orbit and moved analytically, so it
// never drifts no matter how long the warp runs.
#pragma once

#include "Astro/AstroApi.h"

#include "Astro/Vec3d.h"

#include <optional>

namespace astro {

struct StateVector {
    Vec3d position;  // m, relative to the central body
    Vec3d velocity;  // m/s, relative to the central body
};

struct ASTROCORE_API Orbit {
    double mu = 0.0;                    // gravitational parameter of the central body, m^3/s^2
    double semiMajorAxis = 0.0;         // m; negative for hyperbolic orbits
    double eccentricity = 0.0;          // 0 <= e < 1 elliptic, e > 1 hyperbolic
    double inclination = 0.0;           // rad
    double raan = 0.0;                  // longitude of the ascending node, rad
    double argumentOfPeriapsis = 0.0;   // rad
    double meanAnomalyAtEpoch = 0.0;    // rad
    double epoch = 0.0;                 // UT (s since J2000) at which meanAnomalyAtEpoch applies

    // Builds an orbit from a position/velocity relative to the central body at time `epoch`.
    // Exactly circular or equatorial orbits are handled by measuring angles from the
    // x axis; the state round-trips regardless.
    static Orbit FromStateVector(const Vec3d& position, const Vec3d& velocity, double mu, double epoch);
    static Orbit FromStateVector(const StateVector& state, double mu, double epoch) {
        return FromStateVector(state.position, state.velocity, mu, epoch);
    }

    static Orbit FromElements(double semiMajorAxis, double eccentricity, double inclination, double raan,
                              double argumentOfPeriapsis, double meanAnomalyAtEpoch, double epoch, double mu);

    bool IsElliptic() const { return eccentricity < 1.0; }
    bool IsHyperbolic() const { return eccentricity > 1.0; }

    // Mean motion, rad/s.
    double MeanMotion() const;
    // Orbital period, s (infinity for hyperbolic orbits).
    double Period() const;
    double PeriapsisRadius() const;
    // Infinity for hyperbolic orbits.
    double ApoapsisRadius() const;
    double SemiLatusRectum() const;
    double SpecificEnergy() const;
    double SpecificAngularMomentum() const;
    // Unit vector along the angular momentum.
    Vec3d Normal() const;
    // Unit vector from the central body towards periapsis.
    Vec3d PeriapsisDirection() const;
    // Asymptote true anomaly acos(-1/e) of a hyperbola (pi for elliptic orbits).
    double MaxTrueAnomaly() const;

    double MeanAnomalyAt(double t) const;
    double TrueAnomalyAt(double t) const;
    StateVector StateAt(double t) const;
    Vec3d PositionAt(double t) const { return StateAt(t).position; }

    double RadiusAtTrueAnomaly(double trueAnomaly) const;
    StateVector StateAtTrueAnomaly(double trueAnomaly) const;

    // First time >= afterTime at which the body reaches the given true anomaly.
    // Empty for hyperbolic orbits when that anomaly is beyond the asymptote or already passed.
    std::optional<double> NextTimeAtTrueAnomaly(double trueAnomaly, double afterTime) const;
    // Time of the periapsis passage nearest to the epoch.
    double TimeOfPeriapsis() const;
};

}  // namespace astro
