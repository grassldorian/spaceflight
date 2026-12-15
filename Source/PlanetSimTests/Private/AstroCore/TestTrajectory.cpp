#include "TestFramework.h"
#include "TestUtil.h"

#include "Astro/Constants.h"
#include "Astro/Maneuvers.h"
#include "Astro/SolarSystem.h"
#include "Astro/Soi.h"
#include "Astro/Time.h"
#include "Astro/Trajectory.h"

#include <cmath>

using namespace astro;

namespace {

const double kStart = 849441600.0 * kTimeScale;  // 2026-12-01 12:00 UTC, roughly (seconds since J2000)

double EarthMu() { return GetBody(BodyId::Earth).mu; }
double EarthRadius() { return GetBody(BodyId::Earth).meanRadius; }

Orbit CircularEquatorial(double altitude, double t) {
    const double r = EarthRadius() + altitude;
    return Orbit::FromStateVector({r, 0.0, 0.0}, {0.0, CircularSpeed(r, EarthMu()), 0.0}, EarthMu(), t);
}

}  // namespace

ASTRO_TEST("Trajectory/maneuver axes of a circular orbit and the round trip") {
    const StateVector state{{7000e3, 0.0, 0.0}, {0.0, 7500.0, 0.0}};
    const ManeuverAxes axes = ManeuverFrame(state);
    ASTRO_CHECK_NEAR(Distance(axes.prograde, {0.0, 1.0, 0.0}), 0.0, 1e-12);
    ASTRO_CHECK_NEAR(Distance(axes.normal, {0.0, 0.0, 1.0}), 0.0, 1e-12);
    ASTRO_CHECK_NEAR(Distance(axes.radial, {1.0, 0.0, 0.0}), 0.0, 1e-12);

    astrotest::Rng rng(42);
    for (int i = 0; i < 50; ++i) {
        const StateVector s{rng.UnitVector() * rng.Uniform(6.5e6, 4e8), rng.UnitVector() * rng.Uniform(100.0, 11000.0)};
        const Vec3d node{rng.Uniform(-500.0, 500.0), rng.Uniform(-500.0, 500.0), rng.Uniform(-500.0, 500.0)};
        const Vec3d back = InertialToNode(s, NodeToInertial(s, node));
        ASTRO_CHECK_NEAR(Distance(back, node), 0.0, 1e-9);
        ASTRO_CHECK_NEAR(NodeToInertial(s, node).Length(), node.Length(), 1e-9);
    }
}

ASTRO_TEST("Trajectory/a low circular orbit is one patch with no events") {
    const Orbit orbit = CircularEquatorial(200e3, kStart);
    const std::vector<TrajectoryPatch> patches = PredictTrajectory(BodyId::Earth, orbit, kStart, {});
    ASTRO_CHECK(patches.size() == 1);
    if (patches.size() == 1) {
        ASTRO_CHECK(patches[0].end == PatchEnd::Horizon);
        ASTRO_CHECK(patches[0].body == BodyId::Earth);
        ASTRO_CHECK_NEAR(patches[0].endTime - patches[0].startTime, 3.0 * orbit.Period(), 1e-6);
    }
}

ASTRO_TEST("Trajectory/a prograde node raises the apoapsis by vis-viva") {
    const Orbit orbit = CircularEquatorial(200e3, kStart);
    const double nodeTime = kStart + 600.0;
    const std::vector<TrajectoryPatch> patches = PredictTrajectory(BodyId::Earth, orbit, kStart, {{nodeTime, {100.0, 0.0, 0.0}}});
    ASTRO_CHECK(patches.size() == 2);
    if (patches.size() == 2) {
        ASTRO_CHECK(patches[0].end == PatchEnd::Maneuver);
        ASTRO_CHECK(patches[0].maneuverIndex == 0);
        ASTRO_CHECK_NEAR(patches[0].endTime, nodeTime, 1e-9);
        const double r = EarthRadius() + 200e3;
        const double v = CircularSpeed(r, EarthMu()) + 100.0;
        const double a = 1.0 / (2.0 / r - v * v / EarthMu());
        ASTRO_CHECK_NEAR(patches[1].orbit.ApoapsisRadius(), 2.0 * a - r, 1.0);
        ASTRO_CHECK_NEAR(patches[1].orbit.PeriapsisRadius(), r, 1.0);
    }
    // Nodes in the past are ignored.
    ASTRO_CHECK(PredictTrajectory(BodyId::Earth, orbit, kStart, {{kStart - 10.0, {100.0, 0.0, 0.0}}}).size() == 1);
}

ASTRO_TEST("Trajectory/a suborbital arc ends at the surface") {
    const double r = EarthRadius() + 100e3;
    const Orbit orbit = Orbit::FromStateVector({r, 0.0, 0.0}, {300.0, 2000.0, 0.0}, EarthMu(), kStart);
    const std::vector<TrajectoryPatch> patches = PredictTrajectory(BodyId::Earth, orbit, kStart, {});
    ASTRO_CHECK(patches.size() == 1);
    if (!patches.empty()) {
        ASTRO_CHECK(patches.back().end == PatchEnd::Impact);
        ASTRO_CHECK_NEAR(orbit.PositionAt(patches.back().endTime).Length(), EarthRadius(), 1.0);
        ASTRO_CHECK(patches.back().endTime > kStart + 100.0);
    }
}

ASTRO_TEST("Trajectory/an escape trajectory continues around the Sun") {
    const double r = EarthRadius() + 300e3;
    // Escape away from the Moon's current direction so it can't interfere.
    const Vec3d away = -BodyStateRelativeToParent(BodyId::Moon, kStart).position.Normalized();
    const Vec3d side = Cross(Vec3d{0.0, 0.0, 1.0}, away).Normalized();
    const Orbit orbit = Orbit::FromStateVector(away * r, side * (1.3 * EscapeSpeed(r, EarthMu())), EarthMu(), kStart);
    const std::vector<TrajectoryPatch> patches = PredictTrajectory(BodyId::Earth, orbit, kStart, {});
    ASTRO_CHECK(patches.size() >= 2);
    if (patches.size() >= 2) {
        ASTRO_CHECK(patches[0].end == PatchEnd::SoiExit);
        ASTRO_CHECK(patches[0].nextBody == BodyId::Sun);
        ASTRO_CHECK(patches[1].body == BodyId::Sun);
        const double t = patches[0].endTime;
        ASTRO_CHECK_NEAR(patches[0].orbit.PositionAt(t).Length(), BodySoiRadius(BodyId::Earth), 1.0);
        // Same point in space on both sides of the boundary.
        const Vec3d heliocentric = BodyStateRelativeToParent(BodyId::Earth, t).position + patches[0].orbit.PositionAt(t);
        ASTRO_CHECK_NEAR(Distance(heliocentric, patches[1].orbit.PositionAt(t)), 0.0, 1.0);
    }
}

ASTRO_TEST("Trajectory/a transfer aimed at the Moon enters its SOI") {
    // Hohmann-style transfer aimed 4000 km ahead of the Moon's arrival position.
    const double rp = EarthRadius() + 300e3;
    double transferTime = 4.5 * kSecondsPerDay;
    Vec3d moonAtArrival;
    double a = 0.0;
    for (int i = 0; i < 6; ++i) {
        moonAtArrival = BodyStateRelativeToParent(BodyId::Moon, kStart + transferTime).position;
        a = 0.5 * (rp + moonAtArrival.Length());
        transferTime = kPi * std::sqrt(a * a * a / EarthMu());
    }
    const Vec3d moonNormal = BodyOrbit(BodyId::Moon, kStart).Normal();
    const Vec3d apogee = Quatd::FromAxisAngle(moonNormal, 4.0e6 / moonAtArrival.Length()).Rotate(moonAtArrival.Normalized());
    const Vec3d velocityDirection = Cross(moonNormal, -apogee).Normalized();
    const Orbit transfer = Orbit::FromStateVector(-apogee * rp, velocityDirection * VisVivaSpeed(rp, a, EarthMu()), EarthMu(), kStart);

    const std::vector<TrajectoryPatch> patches = PredictTrajectory(BodyId::Earth, transfer, kStart, {});
    ASTRO_CHECK(patches.size() >= 2);
    if (patches.size() >= 2) {
        ASTRO_CHECK(patches[0].end == PatchEnd::SoiEntry);
        ASTRO_CHECK(patches[1].body == BodyId::Moon);
        const double t = patches[0].endTime;
        ASTRO_CHECK_NEAR(patches[1].orbit.PositionAt(t).Length(), BodySoiRadius(BodyId::Moon), 1.0);
        ASTRO_CHECK(t > kStart + 0.5 * transferTime && t < kStart + 1.2 * transferTime);
        // The entry search on the Moon's ephemeris agrees with the trajectory.
        const std::optional<double> entry = FindBodySoiEntryTime(transfer, BodyId::Moon, kStart, kStart + 2.0 * transferTime);
        ASTRO_CHECK(entry.has_value());
        if (entry) {
            ASTRO_CHECK_NEAR(*entry, t, 1e-3);
        }
        const std::optional<Encounter> encounter = FindEncounter(patches, BodyId::Moon);
        ASTRO_CHECK(encounter.has_value());
        if (encounter) {
            ASTRO_CHECK(encounter->patchIndex == 1);
            ASTRO_CHECK(encounter->periapsisTime > t);
            ASTRO_CHECK_NEAR(encounter->periapsisRadius, patches[1].orbit.PeriapsisRadius(), 1e-6);
        }
        // The state on the trajectory is continuous through the boundary.
        const std::optional<TrajectoryState> before = StateOnTrajectory(patches, t - 1e-3);
        const std::optional<TrajectoryState> after = StateOnTrajectory(patches, t + 1e-3);
        ASTRO_CHECK(before && after && before->body == BodyId::Earth && after->body == BodyId::Moon);
    }
    // A low orbit never comes near the Moon, so the search exits early.
    ASTRO_CHECK(!FindBodySoiEntryTime(CircularEquatorial(200e3, kStart), BodyId::Moon, kStart, kStart + 30.0 * kSecondsPerDay).has_value());
}

ASTRO_TEST("Trajectory/closest approach matches a fine brute-force scan") {
    const double rp = EarthRadius() + 300e3;
    const double a = 0.5 * (rp + 380000e3 * kUniverseScale);
    const Orbit transfer = Orbit::FromStateVector({rp, 0.0, 0.0}, {0.0, VisVivaSpeed(rp, a, EarthMu()), 0.0}, EarthMu(), kStart);
    const double end = kStart + 10.0 * kSecondsPerDay;
    const Approach approach = FindClosestApproach(transfer, BodyId::Moon, kStart, end);
    double best = 1e300;
    for (double t = kStart; t <= end; t += 5.0) {
        best = std::min(best, Distance(transfer.PositionAt(t), BodyStateRelativeToParent(BodyId::Moon, t).position));
    }
    ASTRO_CHECK(approach.distance <= best + 1.0);
    ASTRO_CHECK_NEAR(approach.distance, best, 200.0);  // the 5 s scan itself is that coarse
}

ASTRO_TEST("Trajectory/apsis times") {
    const double rp = EarthRadius() + 300e3;
    const double a = 0.5 * (rp + 20000e3);
    const Orbit orbit = Orbit::FromStateVector({rp, 0.0, 0.0}, {0.0, VisVivaSpeed(rp, a, EarthMu()), 0.0}, EarthMu(), kStart);
    const std::optional<double> apo = NextApoapsisTime(orbit, kStart);
    const std::optional<double> peri = NextPeriapsisTime(orbit, kStart + 1.0);
    ASTRO_CHECK(apo && peri);
    if (apo && peri) {
        ASTRO_CHECK_NEAR(*apo - kStart, 0.5 * orbit.Period(), 1e-3);
        ASTRO_CHECK_NEAR(*peri - kStart, orbit.Period(), 1e-3);
        ASTRO_CHECK_NEAR(orbit.PositionAt(*apo).Length(), orbit.ApoapsisRadius(), 1e-3);
    }
}
