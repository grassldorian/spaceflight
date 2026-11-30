#include "TestFramework.h"
#include "TestUtil.h"

#include "Astro/Constants.h"
#include "Astro/Maneuvers.h"
#include "Astro/Orbit.h"
#include "Astro/UniversalPropagator.h"

#include <algorithm>
#include <cmath>

using namespace astro;
using astrotest::RelativeError;
using astrotest::Rng;

namespace {

constexpr double kMuEarth = 3.986004418e14;
constexpr double kEarthRadius = 6371000.0;

// Random but reproducible initial states: elliptic, near-parabolic and hyperbolic.
StateVector RandomState(Rng& rng, double speedFactorMin, double speedFactorMax) {
    const double r = rng.Uniform(6.6e6, 5.0e7);
    const Vec3d rHat = rng.UnitVector();
    Vec3d tangent = Cross(rng.UnitVector(), rHat).Normalized();
    const double flightPathAngle = rng.Uniform(-1.0, 1.0);  // rad, about +-57 degrees
    const double speed = rng.Uniform(speedFactorMin, speedFactorMax) * std::sqrt(kMuEarth / r);
    const Vec3d vHat = (tangent * std::cos(flightPathAngle) + rHat * std::sin(flightPathAngle)).Normalized();
    return {rHat * r, vHat * speed};
}

double SpecificEnergy(const StateVector& s, double mu) {
    return 0.5 * s.velocity.LengthSquared() - mu / s.position.Length();
}

}  // namespace

ASTRO_TEST("Orbit/state -> elements -> state round-trips (random elliptic and hyperbolic)") {
    Rng rng(42);
    double worstPos = 0.0, worstVel = 0.0;
    int hyperbolic = 0;
    for (int i = 0; i < 2000; ++i) {
        const StateVector s = RandomState(rng, 0.3, 2.0);
        const Orbit orbit = Orbit::FromStateVector(s, kMuEarth, 1234.5);
        hyperbolic += orbit.IsHyperbolic() ? 1 : 0;
        const StateVector back = orbit.StateAt(1234.5);
        worstPos = std::max(worstPos, RelativeError(back.position, s.position));
        worstVel = std::max(worstVel, RelativeError(back.velocity, s.velocity));
    }
    ASTRO_CHECK(hyperbolic > 100);  // the sample really covers both branches
    ASTRO_CHECK_NEAR(worstPos, 0.0, 1e-10);
    ASTRO_CHECK_NEAR(worstVel, 0.0, 1e-10);
}

ASTRO_TEST("Orbit/degenerate geometries round-trip (circular, equatorial, retrograde, polar)") {
    const double r = 7.0e6;
    const double vc = std::sqrt(kMuEarth / r);
    const StateVector cases[] = {
        {{r, 0.0, 0.0}, {0.0, vc, 0.0}},                                         // circular equatorial prograde
        {{r, 0.0, 0.0}, {0.0, -vc, 0.0}},                                        // circular equatorial retrograde
        {{0.0, r, 0.0}, {0.0, 0.0, vc}},                                         // circular polar
        {{r, 0.0, 0.0}, {0.0, vc * 0.8, vc * 0.6}},                              // circular inclined
        {{r, 0.0, 0.0}, {0.0, vc * 1.2, 0.0}},                                   // elliptic equatorial
        {{-r, 0.0, 0.0}, {0.0, -vc * 1.25, 0.0}},                                // elliptic equatorial retrograde
        {{r, 0.0, 0.0}, {0.0, vc * 1.6, 0.0}},                                   // hyperbolic equatorial
        {{r * 0.6, r * 0.8, 0.0}, {-vc * 0.8 * 1.1, vc * 0.6 * 1.1, 0.0}},       // rotated equatorial
        {{r, 0.0, 0.0}, {0.0, std::sqrt(2.0) * vc, 0.0}},                        // exactly parabolic speed
    };
    double worst = 0.0;
    for (const StateVector& s : cases) {
        const Orbit orbit = Orbit::FromStateVector(s, kMuEarth, 0.0);
        const StateVector back = orbit.StateAt(0.0);
        worst = std::max({worst, RelativeError(back.position, s.position), RelativeError(back.velocity, s.velocity)});
    }
    ASTRO_CHECK_NEAR(worst, 0.0, 1e-8);
}

ASTRO_TEST("Orbit/element propagation agrees with universal-variable propagation") {
    Rng rng(7);
    double worst = 0.0;
    for (int i = 0; i < 500; ++i) {
        const StateVector s = RandomState(rng, 0.5, 1.8);
        const Orbit orbit = Orbit::FromStateVector(s, kMuEarth, 0.0);
        for (double dt : {60.0, 3600.0, 86400.0, -5000.0}) {
            const StateVector a = orbit.StateAt(dt);
            const StateVector b = PropagateUniversal(s, dt, kMuEarth);
            worst = std::max(worst, RelativeError(a.position, b.position));
        }
    }
    ASTRO_CHECK_NEAR(worst, 0.0, 1e-8);
}

ASTRO_TEST("Orbit/ISS-like 420 km orbit has a ~92.8 minute period") {
    const double r = kEarthRadius + 420e3;
    const Orbit orbit = Orbit::FromStateVector({r, 0.0, 0.0}, {0.0, CircularSpeed(r, kMuEarth), 0.0}, kMuEarth, 0.0);
    ASTRO_CHECK_NEAR(orbit.Period() / 60.0, 92.82, 0.05);
    ASTRO_CHECK_NEAR(orbit.eccentricity, 0.0, 1e-12);
    ASTRO_CHECK_NEAR(orbit.PeriapsisRadius(), r, 1e-3);
}

ASTRO_TEST("Orbit/repeated pack-unpack for 30 days does not drift (rails switching)") {
    // Simulates a vessel being converted state -> orbit -> state every 1000 s,
    // the worst case for switching between physics and on-rails modes.
    const double r = kEarthRadius + 420e3;
    const StateVector start{{r, 0.0, 0.0}, {0.0, CircularSpeed(r, kMuEarth) * 0.8, CircularSpeed(r, kMuEarth) * 0.6005}};
    const Orbit reference = Orbit::FromStateVector(start, kMuEarth, 0.0);

    StateVector s = start;
    const double step = 1000.0;
    const double duration = 30.0 * kSecondsPerDay;
    double t = 0.0;
    while (t < duration) {
        const Orbit packed = Orbit::FromStateVector(s, kMuEarth, t);
        s = packed.StateAt(t + step);
        t += step;
    }
    const StateVector expected = reference.StateAt(t);
    const Orbit finalOrbit = Orbit::FromStateVector(s, kMuEarth, t);

    ASTRO_CHECK_NEAR(Distance(s.position, expected.position), 0.0, 1.0);  // < 1 m after 30 days
    ASTRO_CHECK_NEAR(finalOrbit.PeriapsisRadius(), reference.PeriapsisRadius(), 1.0);
    ASTRO_CHECK_REL(SpecificEnergy(s, kMuEarth), SpecificEnergy(start, kMuEarth), 1e-12);
    ASTRO_CHECK_REL(Cross(s.position, s.velocity).Length(), Cross(start.position, start.velocity).Length(), 1e-12);
}

ASTRO_TEST("Orbit/repeated pack-unpack on eccentric and hyperbolic orbits stays exact") {
    const double r = kEarthRadius + 300e3;
    for (double factor : {1.38, 1.6}) {  // e ~ 0.9 elliptic, then hyperbolic
        const StateVector start{{r, 0.0, 0.0}, {0.0, CircularSpeed(r, kMuEarth) * factor, 50.0}};
        const Orbit reference = Orbit::FromStateVector(start, kMuEarth, 0.0);
        const double duration = reference.IsElliptic() ? 3.0 * reference.Period() : 2.0 * kSecondsPerDay;
        StateVector s = start;
        double t = 0.0;
        while (t < duration) {
            s = Orbit::FromStateVector(s, kMuEarth, t).StateAt(t + 997.0);
            t += 997.0;
        }
        ASTRO_CHECK_NEAR(Distance(s.position, reference.StateAt(t).position), 0.0, 1.0);
    }
}

ASTRO_TEST("Orbit/Hohmann LEO 300 km -> GEO needs ~3.9 km/s and ~5.3 h") {
    const double r1 = kEarthRadius + 300e3;
    const double r2 = 42164e3;
    const HohmannTransfer h = Hohmann(r1, r2, kMuEarth);
    ASTRO_CHECK_NEAR(h.totalDeltaV, 3895.0, 10.0);
    ASTRO_CHECK_NEAR(h.transferTime / 3600.0, 5.27, 0.05);

    // Fly it: burn at periapsis, coast half an orbit, and arrive at GEO radius.
    const double v1 = CircularSpeed(r1, kMuEarth) + h.deltaV1;
    const Orbit transfer = Orbit::FromStateVector({r1, 0.0, 0.0}, {0.0, v1, 0.0}, kMuEarth, 0.0);
    const StateVector arrival = transfer.StateAt(h.transferTime);
    ASTRO_CHECK_NEAR(arrival.position.Length(), r2, 1.0);
    ASTRO_CHECK_NEAR(arrival.velocity.Length() + h.deltaV2, CircularSpeed(r2, kMuEarth), 1e-6);
}

ASTRO_TEST("Orbit/apsides, anomalies and timing") {
    const double rp = kEarthRadius + 200e3;
    const double v = VisVivaSpeed(rp, 0.5 * (rp + 40000e3), kMuEarth);
    const Orbit orbit = Orbit::FromStateVector({0.0, rp, 0.0}, {-v, 0.0, 0.0}, kMuEarth, 100.0);
    ASTRO_CHECK_NEAR(orbit.PeriapsisRadius(), rp, 1e-3);
    ASTRO_CHECK_NEAR(orbit.ApoapsisRadius(), 40000e3, 1e-2);
    ASTRO_CHECK_NEAR(orbit.TrueAnomalyAt(100.0), 0.0, 1e-12);
    ASTRO_CHECK_NEAR(orbit.TimeOfPeriapsis(), 100.0, 1e-6);

    const auto apoTime = orbit.NextTimeAtTrueAnomaly(kPi, 100.0);
    ASTRO_CHECK(apoTime.has_value());
    ASTRO_CHECK_NEAR(*apoTime - 100.0, 0.5 * orbit.Period(), 1e-6);
    ASTRO_CHECK_NEAR(orbit.PositionAt(*apoTime).Length(), 40000e3, 1e-2);

    // StateAtTrueAnomaly agrees with time-based propagation.
    const double t = 100.0 + 0.3 * orbit.Period();
    const StateVector byTime = orbit.StateAt(t);
    const StateVector byAnomaly = orbit.StateAtTrueAnomaly(orbit.TrueAnomalyAt(t));
    ASTRO_CHECK_NEAR(RelativeError(byAnomaly.position, byTime.position), 0.0, 1e-12);
    ASTRO_CHECK_NEAR(RelativeError(byAnomaly.velocity, byTime.velocity), 0.0, 1e-12);

    // Normal points along angular momentum.
    ASTRO_CHECK_NEAR(Dot(orbit.Normal(), Vec3d(0.0, 0.0, 1.0)), 1.0, 1e-12);
}

ASTRO_TEST("Orbit/hyperbolic anomaly timing") {
    const double rp = kEarthRadius + 200e3;
    const Orbit orbit = Orbit::FromStateVector({rp, 0.0, 0.0}, {0.0, 1.5 * CircularSpeed(rp, kMuEarth), 0.0}, kMuEarth, 0.0);
    ASTRO_CHECK(orbit.IsHyperbolic());
    ASTRO_CHECK(!orbit.NextTimeAtTrueAnomaly(orbit.MaxTrueAnomaly() + 0.01, 0.0).has_value());
    ASTRO_CHECK(!orbit.NextTimeAtTrueAnomaly(-0.5, 0.0).has_value());  // already passed
    const auto t = orbit.NextTimeAtTrueAnomaly(1.0, 0.0);
    ASTRO_CHECK(t.has_value() && *t > 0.0);
    ASTRO_CHECK_NEAR(orbit.TrueAnomalyAt(*t), 1.0, 1e-10);
}
