// VesselCore: aerodynamic drag, parachutes and reentry heating.
//
// Drag uses six-face drag cubes per part (KSP-style), derived from each part's
// profile: side faces from the silhouette, end faces from the up- and
// down-facing surfaces with a Newtonian drag coefficient (Cd ~ sin^2 of the
// surface's angle to the flow, so cones are slippery and flat ends are not).
// End faces covered by a stacked neighbour don't count. Drag = q * Cd*A * Mach
// factor, acting at each part's centre, so a vessel's shape decides whether it
// flies stably.
//
// Heating: each part has a thin skin and an interior. The skin takes convective
// heat (Sutton-Graves stagnation flux k*sqrt(rho/rn)*v^3) on the part's frontal
// area that isn't hidden behind parts further upstream, radiates (emissivity *
// sigma * T^4) and leaks heat inwards; neighbours conduct. Heat shields ablate
// above a threshold, carrying heat away with the Ablator resource. A part whose
// skin or interior passes its limit is destroyed.
#pragma once

#include "Vessel/VesselApi.h"
#include "Vessel/VesselModel.h"

#include "Astro/Vec3d.h"

#include <vector>

namespace vessel {

enum DragFace : int { kPosX = 0, kNegX, kPosY, kNegY, kPosZ, kNegZ };

struct DragCube {
    double area[6] = {};         // projected area of each face's exposed surface, m^2
    double cd[6] = {};           // drag coefficient of each face (before the Mach factor)
    double axialFriction = 0.0;  // Cd*A (m^2) of skin friction for motion along the part axis
};

// A part on its own (nothing attached).
VESSELCORE_API DragCube ComputeDragCube(const PartDefinition& definition);
// Every part of a vessel, with end faces covered by stacked neighbours removed.
VESSELCORE_API std::vector<DragCube> ComputeVesselDragCubes(const VesselModel& model);
// Cd*A (m^2) of a cube for motion along a unit direction in part space.
VESSELCORE_API double DragArea(const DragCube& cube, const astro::Vec3d& motionDirection);
// Projected area (m^2) facing a unit direction of motion in part space.
VESSELCORE_API double FrontalArea(const DragCube& cube, const astro::Vec3d& motionDirection);
// Wave-drag multiplier against Mach number (1 subsonic, peaks just above Mach 1).
VESSELCORE_API double MachDragFactor(double mach);
// Wetted surface of a profile solid (side and both ends), m^2.
VESSELCORE_API double ProfileSurfaceArea(const std::vector<ProfilePoint>& profile);
// Area where two circles (radii r1, r2, centres d apart) overlap, m^2.
VESSELCORE_API double CircleOverlap(double r1, double r2, double d);

// The speed that decides heating, m/s. Orbits are slower here than in the real Solar System, and
// their entries would hardly warm a shield: from 1 km/s on, air heats as if it were up to twice as fast.
VESSELCORE_API double HeatingSpeed(double airSpeed);

struct AeroEnvironment {
    astro::Vec3d airVelocity;           // vessel velocity relative to the air, craft space, m/s
    double density = 0.0;               // kg/m^3 (0 in vacuum)
    double speedOfSound = 340.0;        // m/s
    double ambientTemperature = 0.0;    // K; the skin radiates to at least 250 K
    double altitude = 0.0;              // m above the surface (parachute deployment)
    double suttonGraves = 1.7415e-4;    // heating constant of the atmosphere's gas (SI)
};

struct AppliedForce {
    int part = -1;
    astro::Vec3d force;  // N, craft space
    astro::Vec3d point;  // craft space
};

struct AeroResult {
    std::vector<AppliedForce> forces;  // drag on each part and parachute pulls
    double dynamicPressure = 0.0;      // Pa
    double mach = 0.0;
    double peakHeatFlux = 0.0;         // W/m^2 into the most exposed skin
    double ablatorUsed = 0.0;          // kg this step
    int hottestPart = -1;
    double hottestFraction = 0.0;      // its temperature / its limit
    std::vector<int> destroyed;        // part indices over their temperature limit
    std::vector<int> chutesTorn;       // parachutes that tore off this step
};

// One step of drag, parachutes and heating. Updates part temperatures, ablator
// and parachute state in the model; destroyed parts are only reported (remove
// them with VesselModel::RemovePart).
VESSELCORE_API AeroResult UpdateAerothermal(VesselModel& model, const std::vector<DragCube>& cubes, const AeroEnvironment& environment,
                                            double dt);

}  // namespace vessel
