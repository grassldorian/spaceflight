// VesselCore: editing operations the hangar performs on a craft. All functions
// keep the craft's invariants (root at index 0, parents before children) and
// re-derive positions with ResolveAttachments.
#pragma once

#include "Vessel/Craft.h"
#include "Vessel/VesselApi.h"

#include "Astro/Vec3d.h"

#include <string>
#include <vector>

namespace vessel {

// An attach node nothing is connected to, in craft space.
struct FreeNode {
    int part = -1;
    std::string node;
    astro::Vec3d position;
    astro::Vec3d direction;
    double size = 1.0;
};

// Stack nodes (anything but "srf") with nothing attached.
VESSELCORE_API std::vector<FreeNode> FindFreeNodes(const Craft& craft, const PartCatalog& catalog);

// Rotation (relative to the parent) that turns a child's node to face against the parent's node.
VESSELCORE_API astro::Quatd StackAttachRotation(const astro::Vec3d& parentNodeDirection, const astro::Vec3d& childNodeDirection);

// Rotation (relative to the parent) that points the child's surface node into the
// parent along -normal, keeps the child's +z as close to the parent's +z as
// possible, then rolls it about the normal.
VESSELCORE_API astro::Quatd SurfaceAttachRotation(const astro::Vec3d& normal, const astro::Vec3d& childSurfaceDirection, double roll);

// Adds `sub` with its part 0 stack-attached to parentNode of parentPart using the
// sub root's node subNode. Returns the index of the attached root, or -1.
VESSELCORE_API int AttachStack(Craft& craft, const PartCatalog& catalog, int parentPart, const std::string& parentNode,
                               const Craft& sub, const std::string& subNode, std::string* error);

// Adds `sub` on the surface of parentPart at a craft-space point with outward
// normal. symmetry > 1 adds that many copies spaced evenly about the parent's
// axis, sharing a symmetry group. Returns the indices of the attached roots.
VESSELCORE_API std::vector<int> AttachSurface(Craft& craft, const PartCatalog& catalog, int parentPart, const astro::Vec3d& point,
                                              const astro::Vec3d& normal, const Craft& sub, int symmetry, double roll,
                                              std::string* error);

// Removes a part with everything attached below it, plus its symmetric
// counterparts. Returns the clicked part's subtree as its own craft (root = that
// part, craft-space positions kept). Removing the root empties the craft.
VESSELCORE_API Craft Detach(Craft& craft, int part);

// Makes another part the root by reversing the stack links on the path to it.
// Fails if that path crosses a surface attachment.
VESSELCORE_API bool Reroot(Craft& craft, const PartCatalog& catalog, int newRoot, std::string* error);

// Assigns stages from the decoupler structure: the outermost engines fire first;
// each decoupler fires together with the engines it exposes.
VESSELCORE_API void AutoStage(Craft& craft, const PartCatalog& catalog);

// Human-readable problems with a design, given surface gravity and pressure for the TWR check.
VESSELCORE_API std::vector<std::string> DesignWarnings(const Craft& craft, const PartCatalog& catalog, double surfaceGravity,
                                                       double surfacePressure);

}  // namespace vessel
