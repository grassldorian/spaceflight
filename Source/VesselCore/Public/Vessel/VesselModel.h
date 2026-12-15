// VesselCore: the runtime model of one vessel (a connected set of parts).
// Engine-free: the Unreal AVessel feeds it time, throttle, pressure and control
// input, and applies the forces it returns to a single rigid body.
#pragma once

#include "Vessel/Craft.h"
#include "Vessel/PartDefinition.h"
#include "Vessel/VesselApi.h"

#include "Astro/Vec3d.h"

#include <memory>
#include <optional>
#include <vector>

namespace vessel {

struct MassProperties {
    double mass = 0.0;               // kg
    astro::Vec3d centerOfMass;       // craft space, m
    astro::Mat3d inertia;            // kg m^2, about the centre of mass, craft axes
    astro::Vec3d principalMoments;   // kg m^2
    astro::Mat3d principalAxes;      // columns: principal axes in craft space (right-handed)
};

// How far up engines are that have just been lit, as a share of their thrust (and flow).
struct EngineStart {
    double liquid = 1.0;
    double solid = 1.0;  // 0: not lit yet
    double Of(const EngineModule& engine) const { return engine.throttleable ? liquid : solid; }
};

struct EngineOutput {
    astro::Vec3d force;    // N, craft space
    astro::Vec3d torque;   // N m about the centre of mass, craft space
    double massFlow = 0.0; // kg/s of propellant burned
    int activeEngines = 0;
    int burningEngines = 0;
};

struct StageEvents {
    int stage = -1;
    std::vector<int> ignited;    // part indices
    std::vector<int> decoupled;  // decoupler part indices that fired
};

struct StageInfo {
    int stage = -1;
    double startMass = 0.0;      // kg
    double endMass = 0.0;        // kg
    double deltaV = 0.0;         // m/s at the analysis pressure
    double thrust = 0.0;         // N at stage start
    double burnTime = 0.0;       // s
};

// Symmetric 3x3 eigen-decomposition (Jacobi). Columns of `vectors` are unit
// eigenvectors forming a right-handed basis.
VESSELCORE_API void SymmetricEigen(const astro::Mat3d& m, astro::Vec3d& values, astro::Mat3d& vectors);

class VesselModel {
public:
    VESSELCORE_API VesselModel(const PartCatalog& catalog, Craft craft);

    const Craft& GetCraft() const { return craft_; }

    // Landing legs, and planes' wheels: where they go to, and dt seconds of going there.
    VESSELCORE_API void SetLegs(bool down);
    VESSELCORE_API void MoveLegs(double dt);
    Craft& MutableCraft() { return craft_; }
    const PartCatalog& Catalog() const { return *catalog_; }
    int PartCount() const { return static_cast<int>(craft_.parts.size()); }
    const PartDefinition& Definition(int part) const { return *definitions_[part]; }

    VESSELCORE_API MassProperties ComputeMassProperties() const;

    // Bounding extent along craft z (lowest and highest point of any part).
    VESSELCORE_API double MinZ() const;
    VESSELCORE_API double MaxZ() const;

    // --- Staging. Stages fire in increasing order: 0, 1, 2, ...
    // Next stage that hasn't fired yet, or -1.
    VESSELCORE_API int NextStage() const;
    // Fires the next stage: ignites its engines and fires its decouplers. Fired
    // decouplers are only reported here; call Decouple() to split the vessel.
    VESSELCORE_API StageEvents ActivateNextStage();

    // Splits off the parts beyond a decoupler's detach node. Returns each separated
    // piece as a new craft (positions unchanged, its own root at index 0); empty if
    // nothing was attached there. This model keeps the side with the original root.
    VESSELCORE_API std::vector<Craft> Decouple(int decouplerPart);

    // Destroys a part (overheated, crushed). Whatever hung off it comes away: each
    // child subtree is returned as a new craft. Destroying the root leaves this
    // model empty.
    VESSELCORE_API std::vector<Craft> RemovePart(int part);

    // --- Engines and propellant
    // Burns all active engines for dt seconds. throttle 0..1; ambientPressure in Pa;
    // gimbalCommand is the desired torque direction in craft space with magnitude
    // 0..1 (scales the gimbal deflection). Draws propellant through crossfeed.
    // start: engines still coming up to thrust on the pad.
    VESSELCORE_API EngineOutput UpdateEngines(double dt, double throttle, double ambientPressure,
                                              const astro::Vec3d& gimbalCommand, const EngineStart& start = {});
    // Thrust (N) all active engines would give right now at this throttle.
    VESSELCORE_API double AvailableThrust(double ambientPressure, double throttle = 1.0) const;
    // Sum of reaction-wheel torque on board, N m per axis.
    VESSELCORE_API double ReactionTorque() const;

    // Total of one resource on board, kg.
    VESSELCORE_API double ResourceTotal(Resource resource) const;

    // --- Analysis: delta-v of each remaining stage, assuming each stage burns all
    // the propellant its engines can reach before the next stage fires.
    VESSELCORE_API std::vector<StageInfo> AnalyzeStages(double ambientPressure) const;

    // Part indices an engine can draw a resource from (crossfeed rules).
    VESSELCORE_API std::vector<int> FuelSources(int enginePart, Resource resource) const;

private:
    void RebuildDefinitions();
    std::vector<std::vector<int>> Neighbours() const;

    const PartCatalog* catalog_;
    Craft craft_;
    std::vector<const PartDefinition*> definitions_;
    // Shaped copies for procedural parts (immutable, so copies of the model share them).
    std::vector<std::shared_ptr<const PartDefinition>> ownedDefinitions_;
};

}  // namespace vessel
