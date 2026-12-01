// AstroCore: maneuver planning helpers. They return maneuver nodes for the
// player to inspect, adjust and fly (or for the node autopilot to fly):
//  - circularize at any point (apoapsis, periapsis, lunar periapsis on arrival);
//  - a transfer from a low parking orbit to a moon, timed for the next window,
//    aimed at a chosen periapsis altitude;
//  - a mid-course correction that re-aims an existing encounter.
#pragma once

#include "Astro/AstroApi.h"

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
    double windowSearchSpan = 30.0 * 86400.0;  // s; how far ahead to look for a transfer window
    double maxCorrection = 300.0;              // m/s; largest mid-course correction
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

// Delta-v for a burn at `nodeUt` that changes the trajectory's encounter with
// `target` to the given periapsis altitude, using as little delta-v as it can
// (Newton steps along the gradient). Works for a trajectory that misses the
// target's SOI too, by first aiming at the target.
ASTROCORE_API TransferPlan PlanCorrection(BodyId body, const Orbit& orbit, double nodeUt, BodyId target,
                                          double targetPeriapsisAltitude, const PlannerSettings& settings = {});

// Estimated time (s) to deliver deltaV with the given thrust (N), exhaust
// velocity (m/s) and start mass (kg).
ASTROCORE_API double EstimateBurnTime(double deltaV, double thrust, double exhaustVelocity, double startMass);

}  // namespace astro
