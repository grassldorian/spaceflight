// AstroCore: maneuver nodes and patched-conic trajectory prediction.
//
// A trajectory is a chain of conics ("patches"). Each patch is a Kepler orbit
// around one body and ends at the next event: a planned maneuver, leaving the
// body's sphere of influence (SOI), entering a moon's SOI, or hitting the
// surface. The map view draws these patches, and the planner (Planner.h) uses
// them to aim transfers.
#pragma once

#include "Astro/AstroApi.h"

#include "Astro/Constants.h"
#include "Astro/Orbit.h"
#include "Astro/SolarSystem.h"
#include "Astro/Vec3d.h"

#include <optional>
#include <vector>

namespace astro {

// A planned impulsive burn. deltaV is in the orbit's local maneuver axes at `ut`:
// x prograde (along the velocity), y normal (along r x v), z radial out.
struct ManeuverNode {
    double ut = 0.0;
    Vec3d deltaV;
};

struct ManeuverAxes {
    Vec3d prograde;
    Vec3d normal;
    Vec3d radial;  // prograde x normal: away from the body for a circular orbit
};

ASTROCORE_API ManeuverAxes ManeuverFrame(const StateVector& state);
// Node axes <-> inertial (body-centred) axes at a given state.
ASTROCORE_API Vec3d NodeToInertial(const StateVector& state, const Vec3d& nodeDeltaV);
ASTROCORE_API Vec3d InertialToNode(const StateVector& state, const Vec3d& inertialDeltaV);

// Bodies whose parent is `parent` (the Sun's children are the planets).
ASTROCORE_API std::vector<BodyId> ChildBodies(BodyId parent);

enum class PatchEnd : int {
    Horizon = 0,  // prediction stopped (no event within the look-ahead)
    Maneuver,     // a maneuver node starts the next patch
    SoiExit,      // leaves the body's SOI into its parent's
    SoiEntry,     // enters a child body's SOI
    Impact,       // reaches the body's surface (mean radius)
};

struct TrajectoryPatch {
    BodyId body = BodyId::Earth;
    Orbit orbit;
    double startTime = 0.0;
    double endTime = 0.0;
    PatchEnd end = PatchEnd::Horizon;
    BodyId nextBody = BodyId::Earth;  // body of the next patch (SOI changes)
    int maneuverIndex = -1;           // Maneuver: index into the nodes passed in
};

struct TrajectorySettings {
    double horizon = 60.0 * kSecondsPerDay;  // s; never predict further than this
    double lookaheadOrbits = 3.0;     // closed orbits: search this many revolutions for events
    int maxPatches = 10;
};

// Predicts the trajectory from an orbit around `body` at `startTime`. Nodes
// before startTime are ignored; the rest are applied in time order.
ASTROCORE_API std::vector<TrajectoryPatch> PredictTrajectory(BodyId body, const Orbit& orbit, double startTime,
                                                             const std::vector<ManeuverNode>& nodes,
                                                             const TrajectorySettings& settings = {});

// State on a predicted trajectory at time t (relative to that patch's body).
// Empty if t is outside the prediction.
struct TrajectoryState {
    BodyId body = BodyId::Earth;
    StateVector state;
    int patchIndex = -1;
};
ASTROCORE_API std::optional<TrajectoryState> StateOnTrajectory(const std::vector<TrajectoryPatch>& patches, double t);

// The first time a trajectory enters a target body's SOI, and its periapsis there.
struct Encounter {
    BodyId body = BodyId::Moon;
    int patchIndex = -1;
    double entryTime = 0.0;
    double periapsisTime = 0.0;
    double periapsisRadius = 0.0;    // m from the body's centre
    double periapsisAltitude = 0.0;  // m above mean radius (negative: impact)
};
ASTROCORE_API std::optional<Encounter> FindEncounter(const std::vector<TrajectoryPatch>& patches, BodyId target);

// Closest approach between a vessel orbit and a body that orbits the same parent,
// searched over [startTime, endTime].
struct Approach {
    double time = 0.0;
    double distance = 0.0;  // m between the vessel and the body's centre
};
ASTROCORE_API Approach FindClosestApproach(const Orbit& vessel, BodyId body, double startTime, double endTime);

// Next time at or after `afterTime` at the periapsis (or apoapsis). Hyperbolic
// orbits have no apoapsis, and no periapsis once it has passed.
ASTROCORE_API std::optional<double> NextPeriapsisTime(const Orbit& orbit, double afterTime);
ASTROCORE_API std::optional<double> NextApoapsisTime(const Orbit& orbit, double afterTime);

}  // namespace astro
