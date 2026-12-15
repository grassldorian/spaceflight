#include "TestFramework.h"

#include "Astro/Constants.h"
#include "Astro/Maneuvers.h"
#include "Astro/Planner.h"
#include "Astro/Rocketry.h"
#include "Astro/SolarSystem.h"
#include "Astro/Time.h"
#include "Astro/Trajectory.h"

#include <cmath>

using namespace astro;

namespace {

const double kStart = 849441600.0 * kTimeScale;  // about 2026-12-01 12:00 UTC

double EarthMu() { return GetBody(BodyId::Earth).mu; }
double EarthRadius() { return GetBody(BodyId::Earth).meanRadius; }

// Circular orbit inclined to Earth's equator, like one launched from 28.6 degrees north.
Orbit ParkingOrbit(double altitude, double inclinationDeg, double t) {
    const Vec3d pole = BodySpinAxis(BodyId::Earth);
    const Vec3d equatorAxis = Cross(pole, Vec3d{1.0, 0.0, 0.0}).Normalized();
    const double i = inclinationDeg * kDegToRad;
    const Vec3d normal = (pole * std::cos(i) + equatorAxis * std::sin(i)).Normalized();
    const Vec3d radial = Cross(normal, Vec3d{0.0, 0.0, 1.0}).Normalized();
    const Vec3d along = Cross(normal, radial);
    const double r = EarthRadius() + altitude;
    return Orbit::FromStateVector(radial * r, along * CircularSpeed(r, EarthMu()), EarthMu(), t);
}

Orbit Apply(const Orbit& orbit, const ManeuverNode& node) {
    StateVector state = orbit.StateAt(node.ut);
    state.velocity += NodeToInertial(state, node.deltaV);
    return Orbit::FromStateVector(state, orbit.mu, node.ut);
}

}  // namespace

ASTRO_TEST("Planner/circularize at apoapsis") {
    const double rp = EarthRadius() + 110e3;
    const double ra = 2000e3;
    const double a = 0.5 * (rp + ra);
    const Orbit orbit = Orbit::FromStateVector({rp, 0.0, 0.0}, {0.0, VisVivaSpeed(rp, a, EarthMu()), 0.0}, EarthMu(), kStart);
    const double apoapsis = *NextApoapsisTime(orbit, kStart);
    const ManeuverNode node = PlanCircularize(orbit, apoapsis);
    ASTRO_CHECK_NEAR(node.deltaV.x, CircularSpeed(ra, EarthMu()) - VisVivaSpeed(ra, a, EarthMu()), 1e-6);
    ASTRO_CHECK_NEAR(node.deltaV.y, 0.0, 1e-6);
    ASTRO_CHECK_NEAR(node.deltaV.z, 0.0, 1e-6);
    const Orbit after = Apply(orbit, node);
    ASTRO_CHECK(after.eccentricity < 1e-9);
    ASTRO_CHECK_NEAR(after.semiMajorAxis, ra, 1e-3);
}

ASTRO_TEST("Planner/circularize away from an apsis removes the radial speed") {
    const Orbit orbit = Orbit::FromStateVector({1400e3, 0.0, 0.0}, {360.0, 3530.0, 130.0}, EarthMu(), kStart);
    const ManeuverNode node = PlanCircularize(orbit, kStart + 1234.0);
    const Orbit after = Apply(orbit, node);
    ASTRO_CHECK(after.eccentricity < 1e-9);
    ASTRO_CHECK_NEAR(after.semiMajorAxis, orbit.PositionAt(kStart + 1234.0).Length(), 1e-3);
    ASTRO_CHECK(Dot(after.Normal(), orbit.Normal()) > 0.99);  // same direction of travel
}

ASTRO_TEST("Planner/burn time matches the rocket equation") {
    const double thrust = 1.0e6;
    const double isp = 348.0;
    const double mass = 100e3;
    ASTRO_CHECK_REL(EstimateBurnTime(3000.0, thrust, isp * kG0, mass), BurnTime(3000.0, thrust, isp, mass), 1e-12);
    ASTRO_CHECK(EstimateBurnTime(0.0, thrust, isp * kG0, mass) == 0.0);
    ASTRO_CHECK(std::isinf(EstimateBurnTime(10.0, 0.0, isp * kG0, mass)));
}

ASTRO_TEST("Planner/transfer from an inclined parking orbit to the Moon, then capture") {
    const Orbit parking = ParkingOrbit(110e3, 28.6, kStart);
    const double targetAltitude = 40e3;
    const TransferPlan plan = PlanTransfer(BodyId::Earth, parking, kStart, BodyId::Moon, targetAltitude);
    ASTRO_CHECK(plan.ok);
    if (!plan.ok) {
        return;
    }
    ASTRO_CHECK(plan.node.ut >= kStart + 300.0);
    ASTRO_CHECK(plan.node.ut <= kStart + 30.0 * kSecondsPerDay);
    ASTRO_CHECK(plan.node.deltaV.x > 3000.0 * kTimeScale && plan.node.deltaV.x < 3250.0 * kTimeScale);
    ASTRO_CHECK_NEAR(plan.encounter.periapsisAltitude, targetAltitude, 10e3);

    // The plan is what the trajectory predictor shows with the node applied.
    const std::vector<TrajectoryPatch> patches = PredictTrajectory(BodyId::Earth, parking, kStart, {plan.node});
    const std::optional<Encounter> encounter = FindEncounter(patches, BodyId::Moon);
    ASTRO_CHECK(encounter.has_value());
    if (!encounter) {
        return;
    }
    ASTRO_CHECK_NEAR(encounter->periapsisAltitude, plan.encounter.periapsisAltitude, 1.0);
    const double transferDays = (encounter->periapsisTime - plan.node.ut) / kSecondsPerDay;
    ASTRO_CHECK(transferDays > 2.5 && transferDays < 6.0);

    // Capture: circularize at the lunar periapsis.
    const TrajectoryPatch& arrival = patches[encounter->patchIndex];
    const ManeuverNode capture = PlanCircularize(arrival.orbit, encounter->periapsisTime);
    ASTRO_CHECK(capture.deltaV.x < -500.0 * kTimeScale && capture.deltaV.x > -1100.0 * kTimeScale);  // retrograde
    const Orbit lunar = Apply(arrival.orbit, capture);
    ASTRO_CHECK(lunar.eccentricity < 1e-6);
    ASTRO_CHECK_NEAR(lunar.semiMajorAxis - GetBody(BodyId::Moon).meanRadius, targetAltitude, 10e3);
}

ASTRO_TEST("Planner/mid-course correction re-aims a perturbed transfer") {
    const Orbit parking = ParkingOrbit(110e3, 28.6, kStart);
    const double targetAltitude = 40e3;
    const TransferPlan plan = PlanTransfer(BodyId::Earth, parking, kStart, BodyId::Moon, targetAltitude);
    ASTRO_CHECK(plan.ok);
    if (!plan.ok) {
        return;
    }
    // A finite burn that delivered 3 m/s too much and drifted 0.2 degrees.
    ManeuverNode flown = plan.node;
    flown.deltaV.x += 3.0;
    flown.deltaV.z += flown.deltaV.x * 0.0035;
    const Orbit transfer = Apply(parking, flown);
    const std::optional<Encounter> perturbed =
        FindEncounter(PredictTrajectory(BodyId::Earth, transfer, flown.ut, {}), BodyId::Moon);
    const bool farOff = !perturbed || std::fabs(perturbed->periapsisAltitude - targetAltitude) > 40e3;
    ASTRO_CHECK(farOff);

    const double correctionTime = flown.ut + 2.0 * 3600.0 * kTimeScale;
    const TransferPlan correction = PlanCorrection(BodyId::Earth, transfer, correctionTime, BodyId::Moon, targetAltitude);
    ASTRO_CHECK(correction.ok);
    ASTRO_CHECK(correction.node.deltaV.Length() < 60.0);
    ASTRO_CHECK_NEAR(correction.encounter.periapsisAltitude, targetAltitude, 5e3);
}

ASTRO_TEST("Planner/transfer planning refuses bad starting orbits") {
    const Orbit parking = ParkingOrbit(110e3, 28.6, kStart);
    ASTRO_CHECK(!PlanTransfer(BodyId::Earth, parking, kStart, BodyId::Mars, 100e3).ok);
    const Orbit escape = Orbit::FromStateVector({1400e3, 0.0, 0.0}, {0.0, 5400.0, 0.0}, EarthMu(), kStart);
    ASTRO_CHECK(!PlanTransfer(BodyId::Earth, escape, kStart, BodyId::Moon, 40e3).ok);
}

ASTRO_TEST("Planner/transfer from the orbit the 110 km cheat gives over the launch site") {
    const double t = SecondsSinceJ2000FromCalendar({2026, 12, 1, 12, 0, 2.0});
    const BodyInfo& earth = GetBody(BodyId::Earth);
    const Vec3d site = LatLonAltToBodyFixed(28.5729 * kDegToRad, -80.649 * kDegToRad, 0.0, earth.meanRadius);
    const Vec3d up = (BodyFixedToEcliptic(BodyId::Earth, t) * site).Normalized();
    const Vec3d east = Cross(BodySpinAxis(BodyId::Earth), up).Normalized();
    const double r = earth.meanRadius + 110e3;
    const Orbit parking = Orbit::FromStateVector(up * r, east * CircularSpeed(r, earth.mu), earth.mu, t);
    const TransferPlan plan = PlanTransfer(BodyId::Earth, parking, t, BodyId::Moon, 40e3);
    ASTRO_CHECK(plan.ok);
    ASTRO_CHECK_NEAR(plan.encounter.periapsisAltitude, 40e3, 10e3);

    // A craft still on the pad is not in a parking orbit.
    const Vec3d padVelocity = Cross(BodyAngularVelocity(BodyId::Earth), up * earth.meanRadius);
    const Orbit pad = Orbit::FromStateVector(up * (earth.meanRadius + 20.0), padVelocity, earth.mu, t);
    ASTRO_CHECK(!PlanTransfer(BodyId::Earth, pad, t, BodyId::Moon, 40e3).ok);
}
