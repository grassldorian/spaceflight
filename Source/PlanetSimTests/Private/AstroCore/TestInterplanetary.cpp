#include "TestFramework.h"

#include "Astro/Constants.h"
#include "Astro/Maneuvers.h"
#include "Astro/Planner.h"
#include "Astro/SolarSystem.h"
#include "Astro/Trajectory.h"

#include <cmath>
#include <cstdio>

using namespace astro;

namespace {

const double kStart = 849441600.0 * kTimeScale;  // about 2026-12-01 12:00 UTC
const double kDay = kSecondsPerDay;
const double kParking = 110e3;       // m, parking orbit
const double kMarsPeriapsis = 40e3;  // m, asked for

Orbit EarthParkingOrbit(double altitude, double t) {
    const Vec3d pole = BodySpinAxis(BodyId::Earth);
    const Vec3d equatorAxis = Cross(pole, Vec3d{1.0, 0.0, 0.0}).Normalized();
    const double i = 28.6 * kDegToRad;
    const Vec3d normal = (pole * std::cos(i) + equatorAxis * std::sin(i)).Normalized();
    const Vec3d radial = Cross(normal, Vec3d{0.0, 0.0, 1.0}).Normalized();
    const Vec3d along = Cross(normal, radial);
    const double mu = GetBody(BodyId::Earth).mu;
    const double r = GetBody(BodyId::Earth).meanRadius + altitude;
    return Orbit::FromStateVector(radial * r, along * CircularSpeed(r, mu), mu, t);
}

// A parking orbit whose plane contains the window's departure direction, as a
// launch timed for the window would give (prograde, as close to the ecliptic as it can).
Orbit AlignedParkingOrbit(double altitude, const TransferWindow& window, double t) {
    const Vec3d s = window.departureExcess.Normalized();
    const Vec3d normal = (Vec3d{0.0, 0.0, 1.0} - s * s.z).Normalized();
    const Vec3d radial = Cross(s, normal);  // a quarter turn before the asymptote
    const Vec3d along = Cross(normal, radial);
    const double mu = GetBody(BodyId::Earth).mu;
    const double r = GetBody(BodyId::Earth).meanRadius + altitude;
    return Orbit::FromStateVector(radial * r, along * CircularSpeed(r, mu), mu, t);
}

}  // namespace

ASTRO_TEST("Interplanetary/Lambert reproduces a known orbit") {
    // Two points on an elliptic heliocentric orbit and the time between them.
    const double mu = GetBody(BodyId::Sun).mu;
    const Orbit orbit = Orbit::FromElements(1.2 * kAU, 0.2, 0.05, 0.3, 0.7, 0.1, kStart, mu);
    for (double tof : {40.0 * kDay, 150.0 * kDay, 260.0 * kDay}) {
        const StateVector a = orbit.StateAt(kStart);
        const StateVector b = orbit.StateAt(kStart + tof);
        const LambertSolution lambert = SolveLambert(a.position, b.position, tof, mu);
        ASTRO_CHECK(lambert.ok);
        ASTRO_CHECK_NEAR((lambert.v1 - a.velocity).Length(), 0.0, 0.05);
        ASTRO_CHECK_NEAR((lambert.v2 - b.velocity).Length(), 0.0, 0.05);
    }
}

ASTRO_TEST("Interplanetary/the 2026 Mars window is open in December") {
    // Mars reaches opposition in February 2027; the cheapest departures are a few
    // months earlier, around the game's start date.
    const double parking = GetBody(BodyId::Earth).meanRadius + kParking;
    const TransferWindow window = FindTransferWindow(BodyId::Earth, BodyId::Mars, kStart, 400.0 * kDay, parking);
    ASTRO_CHECK(window.ok);
    std::printf("  departure %+.0f days, flight %.0f days, v-infinity %.2f km/s out, %.2f km/s in, ejection %.2f km/s\n",
                (window.departure - kStart) / kDay, (window.arrival - window.departure) / kDay, window.departureExcess.Length() / 1000.0,
                window.arrivalExcess.Length() / 1000.0, window.ejectionDeltaV / 1000.0);
    ASTRO_CHECK(window.departure - kStart < 90.0 * kDay);
    ASTRO_CHECK((window.arrival - window.departure) / kDay > 150.0 && (window.arrival - window.departure) / kDay < 330.0);
    // Real Mars missions need about 3.6 km/s from low Earth orbit.
    ASTRO_CHECK(window.ejectionDeltaV > 3400.0 * kTimeScale && window.ejectionDeltaV < 4300.0 * kTimeScale);
    ASTRO_CHECK(window.arrivalExcess.Length() > 2000.0 * kTimeScale && window.arrivalExcess.Length() < 5000.0 * kTimeScale);
}

ASTRO_TEST("Interplanetary/a planned Mars transfer from low orbit reaches Mars") {
    const double radius = GetBody(BodyId::Earth).meanRadius + kParking;
    const TransferWindow window = FindTransferWindow(BodyId::Earth, BodyId::Mars, kStart, 800.0 * kDay, radius);
    const Orbit parking = AlignedParkingOrbit(kParking, window, kStart);
    const TransferPlan plan = PlanInterplanetaryTransfer(BodyId::Earth, parking, kStart, BodyId::Mars, kMarsPeriapsis);
    std::printf("  aligned: %s\n", plan.message.c_str());
    ASTRO_CHECK(plan.ok);
    ASTRO_CHECK(plan.node.ut > kStart);
    ASTRO_CHECK(plan.node.deltaV.Length() > 3400.0 * kTimeScale && plan.node.deltaV.Length() < 4600.0 * kTimeScale);
    ASTRO_CHECK(plan.encounter.body == BodyId::Mars);
    // Close to the asked-for periapsis; a correction on the way finishes the aim.
    ASTRO_CHECK(std::fabs(plan.encounter.periapsisAltitude - kMarsPeriapsis) < 0.05 * BodySoiRadius(BodyId::Mars));
    // From a parking orbit tilted away from the departure direction it still works, at a price.
    const TransferPlan tilted = PlanInterplanetaryTransfer(BodyId::Earth, EarthParkingOrbit(kParking, kStart), kStart, BodyId::Mars, kMarsPeriapsis);
    std::printf("  tilted: %s\n", tilted.message.c_str());
    ASTRO_CHECK(tilted.ok);
    // The prediction from the burn passes through the Sun's SOI into Mars's.
    StateVector state = parking.StateAt(plan.node.ut);
    state.velocity += NodeToInertial(state, plan.node.deltaV);
    const std::vector<TrajectoryPatch> patches = PredictTrajectory(BodyId::Earth, Orbit::FromStateVector(state, parking.mu, plan.node.ut),
                                                                   plan.node.ut, {}, AimingSettings(BodyId::Earth, BodyId::Mars, plan.node.ut));
    ASTRO_CHECK(patches.size() >= 3);
    ASTRO_CHECK(patches[0].end == PatchEnd::SoiExit && patches[1].body == BodyId::Sun && patches[1].end == PatchEnd::SoiEntry);
}

ASTRO_TEST("Interplanetary/a mid-course correction re-aims at Mars from the Sun's SOI") {
    const double radius = GetBody(BodyId::Earth).meanRadius + kParking;
    const Orbit parking = AlignedParkingOrbit(kParking, FindTransferWindow(BodyId::Earth, BodyId::Mars, kStart, 800.0 * kDay, radius), kStart);
    const TransferPlan plan = PlanInterplanetaryTransfer(BodyId::Earth, parking, kStart, BodyId::Mars, kMarsPeriapsis);
    ASTRO_CHECK(plan.ok);
    // Fly the burn 0.3% short, then correct halfway there.
    StateVector state = parking.StateAt(plan.node.ut);
    state.velocity += NodeToInertial(state, plan.node.deltaV * 0.997);
    const std::vector<TrajectoryPatch> patches = PredictTrajectory(BodyId::Earth, Orbit::FromStateVector(state, parking.mu, plan.node.ut),
                                                                   plan.node.ut, {}, AimingSettings(BodyId::Earth, BodyId::Mars, plan.node.ut));
    ASTRO_CHECK(patches.size() >= 2 && patches[1].body == BodyId::Sun);
    const double midway = 0.5 * (patches[1].startTime + plan.encounter.entryTime);
    const TransferPlan correction = PlanCorrection(BodyId::Sun, patches[1].orbit, midway, BodyId::Mars, kMarsPeriapsis);
    std::printf("  %s\n", correction.message.c_str());
    ASTRO_CHECK(correction.ok);
    ASTRO_CHECK(correction.node.deltaV.Length() < 60.0);
    ASTRO_CHECK_NEAR(correction.encounter.periapsisAltitude, kMarsPeriapsis, 20e3);
}


ASTRO_TEST("Interplanetary/a final correction sets the entry periapsis on the approach") {
    // Approaching Mars at 1.3 km/s from 100,000 km, aimed 400 km too wide.
    const double mu = GetBody(BodyId::Mars).mu;
    const double radius = GetBody(BodyId::Mars).meanRadius;
    const Vec3d position(1.0e8, 0.0, 0.0);
    const double vInf = 1300.0;
    const double aim = radius + 4.0e5;  // impact parameter-ish offset
    const Vec3d velocity(-std::sqrt(vInf * vInf + 2.0 * mu / position.Length()), vInf * aim / position.Length(), 0.0);
    const Orbit approach = Orbit::FromStateVector(position, velocity, mu, kStart);
    const TransferPlan plan = PlanPeriapsisChange(BodyId::Mars, approach, kStart + 600.0, 25e3);
    std::printf("  %s (from %.0f km)\n", plan.message.c_str(), (approach.PeriapsisRadius() - radius) / 1000.0);
    ASTRO_CHECK(plan.ok);
    ASTRO_CHECK_NEAR(plan.encounter.periapsisAltitude, 25e3, 500.0);
    ASTRO_CHECK(plan.node.deltaV.Length() < 50.0);
}
