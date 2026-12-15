#include "TestFramework.h"

#include "Astro/Constants.h"
#include "Astro/Maneuvers.h"
#include "Astro/Planner.h"
#include "Astro/ReferenceFrame.h"
#include "Astro/SolarSystem.h"
#include "Astro/Time.h"
#include "Astro/Trajectory.h"

#include <cmath>
#include <cstdio>

using namespace astro;

namespace {
// Two-body plus constant thrust along a fixed inertial direction, RK4.
StateVector FiniteBurn(StateVector s, double mu, double t0, double duration, const Vec3d& dir, double thrust, double m0, double mdot) {
    const int n = 4000;
    const double h = duration / n;
    auto accel = [&](const Vec3d& r, double t) {
        const double m = m0 - mdot * (t - t0);
        return GravityAcceleration(mu, r) + dir * (thrust / m);
    };
    double t = t0;
    for (int i = 0; i < n; ++i) {
        const Vec3d r = s.position, v = s.velocity;
        const Vec3d k1v = accel(r, t), k1r = v;
        const Vec3d k2v = accel(r + k1r * (h / 2), t + h / 2), k2r = v + k1v * (h / 2);
        const Vec3d k3v = accel(r + k2r * (h / 2), t + h / 2), k3r = v + k2v * (h / 2);
        const Vec3d k4v = accel(r + k3r * h, t + h), k4r = v + k3v * h;
        s.position = r + (k1r + k2r * 2.0 + k3r * 2.0 + k4r) * (h / 6);
        s.velocity = v + (k1v + k2v * 2.0 + k3v * 2.0 + k4v) * (h / 6);
        t += h;
    }
    return s;
}
}

ASTRO_TEST("Planner/a finite transfer burn, then corrections from many misses") {
    const double t = SecondsSinceJ2000FromCalendar({2026, 12, 1, 12, 0, 2.0});
    const BodyInfo& earth = GetBody(BodyId::Earth);
    const Vec3d site = LatLonAltToBodyFixed(28.5729 * kDegToRad, -80.649 * kDegToRad, 0.0, earth.meanRadius);
    const Vec3d up = (BodyFixedToEcliptic(BodyId::Earth, t) * site).Normalized();
    const Vec3d east = Cross(BodySpinAxis(BodyId::Earth), up).Normalized();
    const double r = earth.meanRadius + 110e3;
    const Orbit parking = Orbit::FromStateVector(up * r, east * CircularSpeed(r, earth.mu), earth.mu, t);
    const TransferPlan plan = PlanTransfer(BodyId::Earth, parking, t, BodyId::Moon, 40e3);
    ASTRO_CHECK(plan.ok);
    const StateVector before = parking.StateAt(plan.node.ut);
    const Vec3d burn = NodeToInertial(before, plan.node.deltaV);
    const double thrust = 980e3, isp = 348.0, m0 = 103400.0;
    const double ve = isp * kG0, mdot = thrust / ve;
    const double m1 = m0 * std::exp(-burn.Length() / ve);
    const double duration = (m0 - m1) / mdot;
    const double start = plan.node.ut - 0.5 * duration;
    const StateVector s0 = parking.StateAt(start);
    const StateVector s1 = FiniteBurn(s0, earth.mu, start, duration, burn.Normalized(), thrust, m0, mdot);
    const Orbit after = Orbit::FromStateVector(s1, earth.mu, start + duration);
    // The finite burn still meets the Moon, though far from the planned periapsis.
    ASTRO_CHECK(FindEncounter(PredictTrajectory(BodyId::Earth, after, start + duration, {}), BodyId::Moon).has_value());

    // Corrections four minutes later reach 40 km from that, and from deliberate misses.
    const double kicks[][3] = {{0, 0, 0}, {-9, 0, 0}, {9, 0, 0}, {-18, 0, 0}, {0, 0, 13}, {0, 0, -13}, {0, 18, 0}, {-27, 4, 9}, {7, -11, 0}};
    for (const auto& k : kicks) {
        StateVector kicked = after.StateAt(start + duration);
        kicked.velocity += NodeToInertial(kicked, {k[0], k[1], k[2]});
        const Orbit o = Orbit::FromStateVector(kicked, earth.mu, start + duration);
        const TransferPlan correction = PlanCorrection(BodyId::Earth, o, start + duration + 240.0, BodyId::Moon, 40e3);
        std::printf("  kick %.0f %.0f %.0f: %s\n", k[0], k[1], k[2], correction.message.c_str());
        ASTRO_CHECK(correction.ok);
        ASTRO_CHECK_NEAR(correction.encounter.periapsisAltitude, 40e3, 2e3);
        ASTRO_CHECK(correction.node.deltaV.Length() < 100.0);
    }
}
