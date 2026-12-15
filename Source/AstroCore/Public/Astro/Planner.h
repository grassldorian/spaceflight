// AstroCore: maneuver planning helpers. They return maneuver nodes for the
// player to inspect, adjust and fly (or for the node autopilot to fly):
//  - circularize at any point (apoapsis, periapsis, lunar periapsis on arrival);
//  - a transfer from a low parking orbit to a moon, timed for the next window,
//    aimed at a chosen periapsis altitude;
//  - a transfer from a parking orbit to another planet (a Lambert solution for
//    the best window, then an ejection burn aimed at the planet);
//  - a mid-course correction that re-aims an existing encounter (a moon of the
//    current body, or a planet when cruising around the Sun or leaving Earth).
#pragma once

#include "Astro/AstroApi.h"

#include "Astro/Constants.h"
#include "Astro/Orbit.h"
#include "Astro/SolarSystem.h"
#include "Astro/Trajectory.h"

#include <string>

namespace astro {

// Node at `ut` that makes the orbit circular there: radial speed removed and the
// horizontal speed set to the circular speed, keeping the direction of travel.
ASTROCORE_API ManeuverNode PlanCircularize(const Orbit& orbit, double ut);

struct PlannerSettings {
    double minLeadTime = 300.0;                // s from now before a planned burn
    double windowSearchSpan = 30.0 * kSecondsPerDay;  // s; how far ahead to look for a transfer window
    double maxCorrection = 300.0;              // m/s; largest mid-course correction
    double planetSearchSpan = 800.0 * kSecondsPerDay; // s; how far ahead to look for a window to another planet
};

struct TransferPlan {
    bool ok = false;
    ManeuverNode node;
    Encounter encounter;      // valid when ok
    std::string message;      // why planning failed, or a summary
};

// Transfer from a near-circular orbit around `body` to `target` (a child of
// `body`), arriving with the given periapsis altitude above the target. The burn
// is prograde; its time is the first window in which the target will sit near
// the transfer's apoapsis line (the target's orbit plane may differ from the
// parking orbit's, so a window can be days away).
ASTROCORE_API TransferPlan PlanTransfer(BodyId body, const Orbit& orbit, double now, BodyId target,
                                        double targetPeriapsisAltitude, const PlannerSettings& settings = {});

// Lambert's problem: the conic from r1 to r2 in time tof around a body of
// gravitational parameter mu, the short or long way round so the motion is
// prograde about +z (the ecliptic pole). Universal variables, no extra revolutions.
struct LambertSolution {
    bool ok = false;
    Vec3d v1;  // velocity leaving r1
    Vec3d v2;  // velocity arriving at r2
};
ASTROCORE_API LambertSolution SolveLambert(const Vec3d& r1, const Vec3d& r2, double tof, double mu);

// The cheapest transfer window from planet `from` to planet `to` (both orbiting
// the same body) starting at or after `earliest`: minimum ejection delta-v from a
// circular parking orbit of radius parkingRadius, plus half the arrival speed.
struct TransferWindow {
    bool ok = false;
    double departure = 0.0;  // UT leaving `from`
    double arrival = 0.0;    // UT reaching `to`
    Vec3d departureExcess;   // hyperbolic excess velocity leaving `from` (universe axes), m/s
    Vec3d arrivalExcess;     // relative to `to` on arrival, m/s
    double ejectionDeltaV = 0.0;
};
ASTROCORE_API TransferWindow FindTransferWindow(BodyId from, BodyId to, double earliest, double searchSpan, double parkingRadius);

// Transfer from a near-circular parking orbit around planet `body` to another
// planet `target`: the ejection burn for the best window, aimed so the trajectory
// enters the target's SOI with the given periapsis altitude.
ASTROCORE_API TransferPlan PlanInterplanetaryTransfer(BodyId body, const Orbit& orbit, double now, BodyId target,
                                                      double targetPeriapsisAltitude, const PlannerSettings& settings = {});

// How far and how many patches to predict when aiming at a target from `body`:
// a moon within weeks, another planet within most of its year.
ASTROCORE_API TrajectorySettings AimingSettings(BodyId body, BodyId target, double now);

// Delta-v for a burn at `nodeUt` that changes the trajectory's encounter with
// `target` to the given periapsis altitude, using as little delta-v as it can
// (Newton steps along the gradient). Works for a trajectory that misses the
// target's SOI too, by first aiming at the target.
ASTROCORE_API TransferPlan PlanCorrection(BodyId body, const Orbit& orbit, double nodeUt, BodyId target,
                                          double targetPeriapsisAltitude, const PlannerSettings& settings = {});

// Smallest burn at nodeUt that puts the current orbit's periapsis at the given
// altitude (final approach inside the target's SOI, aiming an atmospheric entry).
ASTROCORE_API TransferPlan PlanPeriapsisChange(BodyId body, const Orbit& orbit, double nodeUt, double targetPeriapsisAltitude);

// Estimated time (s) to deliver deltaV with the given thrust (N), exhaust
// velocity (m/s) and start mass (kg).
ASTROCORE_API double EstimateBurnTime(double deltaV, double thrust, double exhaustVelocity, double startMass);

}  // namespace astro
