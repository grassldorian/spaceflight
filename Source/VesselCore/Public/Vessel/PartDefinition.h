// VesselCore: part definitions (the catalog entries the vehicle editor offers).
//
// Part space: right-handed, metres, +z along the part's axis ("up" on a rocket
// standing on the pad). Shapes are surfaces of revolution about z, described by
// a profile of (z, radius) points; that gives visuals, collision, volume, centre
// of mass and inertia from one description.
#pragma once

#include "Vessel/Airframe.h"
#include "Vessel/Resources.h"
#include "Vessel/VesselApi.h"

#include "Astro/Vec3d.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vessel {

struct ProfilePoint {
    double z = 0.0;       // m
    double radius = 0.0;  // m
};

struct AttachNode {
    std::string id;              // "top", "bottom", ...
    astro::Vec3d position;       // part space, m
    astro::Vec3d direction;      // outward unit vector
    double size = 1.0;           // nominal diameter, m (for editor snapping)
};

struct EngineModule {
    double thrustVacuum = 0.0;   // N at full throttle in vacuum
    double ispVacuum = 0.0;      // s
    double ispSeaLevel = 0.0;    // s (at 101325 Pa)
    std::vector<std::pair<Resource, double>> propellants;  // mass fractions, summing to 1
    double minThrottle = 0.0;    // 0..1; throttle maps to [min, 1] when above zero
    bool throttleable = true;    // false: full thrust from ignition to burnout (solids)
    double gimbalDeg = 0.0;      // thrust vectoring range
    astro::Vec3d thrustPoint;    // where thrust acts, part space
    astro::Vec3d thrustDirection{0.0, 0.0, 1.0};  // direction of the force on the vessel, part space

    // Only for what is seen
    double nozzleRadius = 0.0;       // m, at the exit (0: the profile's lower end)
    int nozzleRing = 0;              // clusters: how many nozzles stand round a middle one, the first at +x
    double nozzleRingRadius = 0.0;   // m
    double nozzleTemperature = 0.0;  // K its hottest part glows at (0: cooled, stays dark)
    double gimbalZ = 0.0;            // m, part space: where the nozzles swing about

    double NozzleRadius(double profileRadius) const { return nozzleRadius > 0.0 ? nozzleRadius : profileRadius; }
    // Around the whole cluster.
    double ClusterRadius(double profileRadius) const { return NozzleRadius(profileRadius) + (nozzleRing > 0 ? nozzleRingRadius : 0.0); }
    // Where each nozzle's axis is (z = 0), the middle one first.
    VESSELCORE_API std::vector<astro::Vec3d> NozzleAxes() const;
};

struct TankModule {
    ResourceAmounts capacity{};  // kg
};

struct DecouplerModule {
    std::string detachNode = "top";  // the connection at this node breaks when fired
    double ejectionImpulse = 0.0;    // N*s pushing the two halves apart
};

struct CommandModule {
    double reactionTorque = 0.0;  // N*m available about each axis (reaction wheels)
};

// Ablative heat shield: the Ablator resource it holds boils away above
// ablationStart, carrying heat off the skin.
struct HeatShieldModule {
    double ablationStart = 1200.0;       // K, skin temperature where ablation begins
    double heatOfAblation = 2.5e7;       // J per kg of ablator
    double ablationConductance = 2000.0; // W per m^2 per K above ablationStart
};

// Parachute: armed by staging, opens over deployTime once below deployAltitude
// and slower than maxDeploySpeed; tears off above maxDynamicPressure.
struct ParachuteModule {
    double diameter = 30.0;            // m, fully open canopy
    double dragCoefficient = 0.75;
    double deployAltitude = 3000.0;    // m above the surface
    double maxDeploySpeed = 320.0;     // m/s air speed
    double deployTime = 4.0;           // s to open fully
    double maxDynamicPressure = 25000.0;  // Pa
};

// Landing leg: a sprung contact point instead of a rigid one.
struct LegModule {
    double stiffness = 60000.0;  // N/m per leg
    double damping = 12000.0;    // N s/m per leg
    double travel = 0.0;         // m the foot is drawn in by when stowed
    double moveTime = 2.5;       // s from in to out
};

// Parts whose shape is set per craft part (diameter, length) in the hangar.
enum class ProceduralKind : int {
    Tank,      // cylinder; capacity from volume and propellant mixture
    Adapter,   // frustum from the bottom diameter to the top diameter
    NoseCone,  // tangent ogive
};

struct ProceduralShape {
    ProceduralKind kind = ProceduralKind::Tank;
    double minDiameter = 0.5, maxDiameter = 10.0;   // m
    double minLength = 0.5, maxLength = 60.0;       // m
    double defaultDiameter = 3.7, defaultLength = 10.0, defaultTopDiameter = 2.5;  // m
    ResourceAmounts mixture{};       // tank: relative propellant masses, e.g. LOX 2.56 : RP1 1
    double fillFraction = 0.95;      // tank: usable fraction of the volume
    double dryMassPerVolume = 0.0;   // tank: kg per m^3 of volume
    double dryMassPerArea = 0.0;     // adapter / nose cone: kg per m^2 of skin
};

struct PartDefinition {
    std::string id;
    std::string name;
    std::string category;
    std::string description;
    double dryMass = 0.0;  // kg
    std::vector<ProfilePoint> profile;
    float color[3] = {0.8f, 0.8f, 0.8f};
    // Surface finish: paint, foam, metal, ablator or tiles (the material it gets;
    // color tints it). Empty picks one from the category.
    std::string finish;
    std::vector<AttachNode> nodes;

    std::optional<EngineModule> engine;
    std::optional<TankModule> tank;
    std::optional<DecouplerModule> decoupler;
    std::optional<CommandModule> command;
    std::optional<ProceduralShape> procedural;
    std::optional<HeatShieldModule> heatShield;
    std::optional<ParachuteModule> parachute;
    std::optional<LegModule> leg;
    std::optional<AirframeModule> airframe;

    // Heat and damage
    double maxTemperature = 1800.0;  // K; the part is destroyed above this (skin or interior)
    double crashTolerance = 8.0;     // m/s; impact speed the part survives
    double skinMassPerArea = 8.0;    // kg/m^2 of skin that heats first
    double emissivity = 0.8;
    double specificHeat = 900.0;     // J/(kg K)

    const AttachNode* FindNode(std::string_view nodeId) const {
        for (const AttachNode& node : nodes) {
            if (node.id == nodeId) {
                return &node;
            }
        }
        return nullptr;
    }

    double MinZ() const { return profile.empty() ? 0.0 : profile.front().z; }
    double MaxZ() const { return profile.empty() ? 0.0 : profile.back().z; }
    double Height() const { return MaxZ() - MinZ(); }
    double MaxRadius() const {
        double r = 0.0;
        for (const ProfilePoint& p : profile) {
            r = p.radius > r ? p.radius : r;
        }
        return r;
    }
};

// Volume (m^3) and volume centroid (part space) of a part's profile solid.
VESSELCORE_API double ProfileVolume(const std::vector<ProfilePoint>& profile);
VESSELCORE_API astro::Vec3d ProfileCentroid(const std::vector<ProfilePoint>& profile);

class PartCatalog {
public:
    void Add(PartDefinition part) { parts_.push_back(std::move(part)); }
    // Adds it, or puts it in the place of the part with its id.
    void Set(PartDefinition part) {
        for (PartDefinition& old : parts_) {
            if (old.id == part.id) {
                old = std::move(part);
                return;
            }
        }
        Add(std::move(part));
    }
    const PartDefinition* Find(std::string_view id) const {
        for (const PartDefinition& part : parts_) {
            if (part.id == id) {
                return &part;
            }
        }
        return nullptr;
    }
    const std::vector<PartDefinition>& Parts() const { return parts_; }

private:
    std::vector<PartDefinition> parts_;
};

}  // namespace vessel
