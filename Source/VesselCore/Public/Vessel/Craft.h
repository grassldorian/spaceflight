// VesselCore: a craft is an assembled design (what the hangar saves) plus the
// per-part runtime state that has to survive staging and splitting.
//
// Craft space: right-handed metres with +z up the rocket. Parts form a tree:
// part 0 is the root (parent -1); every other part hangs off a parent either by
// stack nodes (parentNode + node) or on the parent's surface (surfaceAttached,
// placed by attachOffset). Positions and rotations are derived from those
// relations by ResolveAttachments.
#pragma once

#include "Vessel/PartDefinition.h"
#include "Vessel/Resources.h"
#include "Vessel/VesselApi.h"

#include "Astro/Vec3d.h"

#include <string>
#include <vector>

namespace vessel {

struct CraftPart {
    std::string definition;   // PartDefinition::id
    int parent = -1;          // index into Craft::parts; -1 for the root
    std::string parentNode;   // stack: node on the parent this part attaches to
    std::string node;         // node on this part used for the attachment ("srf" for surface)
    astro::Vec3d position;    // part origin in craft space, m (derived)
    astro::Quatd rotation;    // part orientation in craft space (derived)
    int stage = -1;           // activation stage for engines/decouplers (0 fires first); -1 = none
    ResourceAmounts resources{};  // kg currently held

    // Attachment relative to the parent
    bool surfaceAttached = false;  // on the parent's surface instead of a stack node
    astro::Vec3d attachOffset;     // surface: attach point on the parent, parent space
    astro::Quatd attachRotation;   // orientation relative to the parent
    int symmetryGroup = -1;        // parts placed together by radial symmetry share this

    // Procedural parts: sizes in metres (0 = the part's default)
    double diameter = 0.0;
    double length = 0.0;
    double topDiameter = 0.0;

    // Runtime state
    bool activated = false;   // stage has fired for this part (parachutes: armed)
    bool flamedOut = false;   // engine ran out of propellant
    double skinTemperature = 0.0;  // K (0 = not yet set: starts at ambient)
    double temperature = 0.0;      // K, interior
    double chuteDeploy = 0.0;      // parachute: 0 packed .. 1 fully open
    bool chuteCut = false;         // parachute torn off or cut
    bool legDown = true;           // leg: where it is going
    double legDeploy = 1.0;        // leg: 0 drawn in .. 1 out
    astro::Vec3d gimbal;           // engine: how its thrust is turned now (rotation vector, craft space, rad)

    // Interstage round the engine standing on this part (UpdateShrouds); it stays with
    // this part when the engine's stage leaves.
    double shroudLength = 0.0;     // m from shroudNode (0 = none)
    double shroudRadius = 0.0;     // m at shroudNode
    double shroudTopRadius = 0.0;  // m at the far end
    std::string shroudNode;

    int id = -1;              // stable identifier, kept when the vessel splits (indices change)
};

struct Craft {
    std::string name;
    std::vector<CraftPart> parts;
};

// The definition a part actually uses: the catalog entry, or for procedural
// parts a copy whose profile, nodes, mass and capacity follow the part's sizes.
VESSELCORE_API PartDefinition EffectiveDefinition(const PartDefinition& base, const CraftPart& part);

// Places every non-root part from its attachment:
//  stack:   R_child = R_parent * attachRotation,
//           child origin = parent origin + R_parent * parentNode - R_child * childNode;
//  surface: child origin = parent origin + R_parent * attachOffset - R_child * childSrfNode.
// Fails on unknown parts or nodes.
VESSELCORE_API bool ResolveAttachments(Craft& craft, const PartCatalog& catalog, std::string* error);

// Fills every tank to capacity.
VESSELCORE_API void FillTanks(Craft& craft, const PartCatalog& catalog);

// Gives every part that carries a liquid engine (one stacked on it by the engine's "bottom" node)
// an interstage as long as the engine and as wide as the parts at its ends. Heat shields get none,
// nor decouplers above one: the engine comes out on that side. A shroud whose engine has left
// stays; one whose place was taken by something else goes.
//   definitions: what each part actually uses (EffectiveDefinition)
VESSELCORE_API void UpdateShrouds(Craft& craft, const std::vector<const PartDefinition*>& definitions);
// The same from scratch, for a design (left-over shrouds go).
VESSELCORE_API void RebuildShrouds(Craft& craft, const PartCatalog& catalog);

// Draws in the legs of a craft that doesn't stand on them (a lander on top of its rocket).
VESSELCORE_API void StowLegs(Craft& craft, const PartCatalog& catalog);

// Checks that the tree is well formed (one root at index 0, parents before
// children, every definition known).
VESSELCORE_API bool ValidateCraft(const Craft& craft, const PartCatalog& catalog, std::string* error);

}  // namespace vessel
