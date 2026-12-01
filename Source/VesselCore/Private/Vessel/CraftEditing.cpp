#include "Vessel/CraftEditing.h"

#include "Vessel/VesselModel.h"

#include "Astro/Constants.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vessel {

namespace {

void SetError(std::string* error, const std::string& message) {
    if (error) {
        *error = message;
    }
}

int NextId(const Craft& craft) {
    int next = 0;
    for (const CraftPart& part : craft.parts) {
        next = std::max(next, part.id + 1);
    }
    return next;
}

int NextSymmetryGroup(const Craft& craft) {
    int next = 0;
    for (const CraftPart& part : craft.parts) {
        next = std::max(next, part.symmetryGroup + 1);
    }
    return next;
}

std::vector<std::vector<int>> Children(const Craft& craft) {
    std::vector<std::vector<int>> children(craft.parts.size());
    for (size_t i = 1; i < craft.parts.size(); ++i) {
        children[craft.parts[i].parent].push_back(static_cast<int>(i));
    }
    return children;
}

std::vector<int> Subtree(const Craft& craft, int root) {
    const std::vector<std::vector<int>> children = Children(craft);
    std::vector<int> order{root};
    for (size_t k = 0; k < order.size(); ++k) {
        for (const int child : children[order[k]]) {
            order.push_back(child);
        }
    }
    return order;
}

// Copies `sub` onto the end of `craft`; its root gets parent `parent`. Returns the root's index.
int AppendSub(Craft& craft, const Craft& sub, int parent) {
    const int offset = static_cast<int>(craft.parts.size());
    int id = NextId(craft);
    for (size_t i = 0; i < sub.parts.size(); ++i) {
        CraftPart part = sub.parts[i];
        part.parent = (i == 0) ? parent : part.parent + offset;
        part.id = id++;
        part.activated = false;
        part.flamedOut = false;
        craft.parts.push_back(part);
    }
    return offset;
}

// Removes the given parts (which must be closed under "subtree") and compacts the craft.
void RemoveParts(Craft& craft, const std::vector<bool>& removed) {
    std::vector<int> remap(craft.parts.size(), -1);
    std::vector<CraftPart> kept;
    for (size_t i = 0; i < craft.parts.size(); ++i) {
        if (!removed[i]) {
            remap[i] = static_cast<int>(kept.size());
            kept.push_back(craft.parts[i]);
        }
    }
    for (CraftPart& part : kept) {
        part.parent = part.parent >= 0 ? remap[part.parent] : -1;
    }
    craft.parts = std::move(kept);
}

astro::Quatd ShortestArc(const astro::Vec3d& fromIn, const astro::Vec3d& toIn) {
    const astro::Vec3d from = fromIn.Normalized();
    const astro::Vec3d to = toIn.Normalized();
    const double d = astro::Dot(from, to);
    if (d > 1.0 - 1e-12) {
        return astro::Quatd();
    }
    if (d < -1.0 + 1e-12) {
        astro::Vec3d axis = astro::Cross(astro::Vec3d(1.0, 0.0, 0.0), from);
        if (axis.LengthSquared() < 1e-12) {
            axis = astro::Cross(astro::Vec3d(0.0, 1.0, 0.0), from);
        }
        return astro::Quatd::FromAxisAngle(axis, astro::kPi);
    }
    const astro::Vec3d axis = astro::Cross(from, to);
    return astro::Quatd(1.0 + d, axis.x, axis.y, axis.z).Normalized();
}

}  // namespace

std::vector<FreeNode> FindFreeNodes(const Craft& craft, const PartCatalog& catalog) {
    std::vector<FreeNode> nodes;
    for (size_t i = 0; i < craft.parts.size(); ++i) {
        const CraftPart& part = craft.parts[i];
        const PartDefinition* base = catalog.Find(part.definition);
        if (!base) {
            continue;
        }
        const PartDefinition def = EffectiveDefinition(*base, part);
        for (const AttachNode& node : def.nodes) {
            if (node.id == "srf") {
                continue;
            }
            bool used = !part.surfaceAttached && part.parent >= 0 && part.node == node.id;
            for (size_t j = i + 1; j < craft.parts.size() && !used; ++j) {
                const CraftPart& other = craft.parts[j];
                used = other.parent == static_cast<int>(i) && !other.surfaceAttached && other.parentNode == node.id;
            }
            if (!used) {
                nodes.push_back({static_cast<int>(i), node.id, part.position + part.rotation.Rotate(node.position),
                                 part.rotation.Rotate(node.direction).Normalized(), node.size});
            }
        }
    }
    return nodes;
}

astro::Quatd StackAttachRotation(const astro::Vec3d& parentNodeDirection, const astro::Vec3d& childNodeDirection) {
    return ShortestArc(childNodeDirection, -parentNodeDirection);
}

astro::Quatd SurfaceAttachRotation(const astro::Vec3d& normal, const astro::Vec3d& childSurfaceDirection, double roll) {
    // Child basis: a = surface direction, b = child +z made perpendicular to a.
    const astro::Vec3d a = childSurfaceDirection.Normalized();
    astro::Vec3d b = astro::Vec3d(0.0, 0.0, 1.0) - a * a.z;
    if (b.LengthSquared() < 1e-12) {
        b = astro::Vec3d(1.0, 0.0, 0.0) - a * a.x;
    }
    b = b.Normalized();
    const astro::Vec3d c = astro::Cross(a, b);

    // Target basis: a' = -normal, b' = parent +z made perpendicular to a'.
    const astro::Vec3d a2 = -normal.Normalized();
    astro::Vec3d b2 = astro::Vec3d(0.0, 0.0, 1.0) - a2 * a2.z;
    if (b2.LengthSquared() < 1e-12) {
        b2 = astro::Vec3d(1.0, 0.0, 0.0) - a2 * a2.x;
    }
    b2 = b2.Normalized();
    const astro::Vec3d c2 = astro::Cross(a2, b2);

    const astro::Mat3d from = astro::Mat3d::FromColumns(a, b, c);
    const astro::Mat3d to = astro::Mat3d::FromColumns(a2, b2, c2);
    const astro::Quatd align = astro::Quatd::FromMatrix(to * from.Transposed());
    return (astro::Quatd::FromAxisAngle(normal, roll) * align).Normalized();
}

int AttachStack(Craft& craft, const PartCatalog& catalog, int parentPart, const std::string& parentNode, const Craft& sub,
                const std::string& subNode, std::string* error) {
    if (sub.parts.empty()) {
        SetError(error, "nothing to attach");
        return -1;
    }
    if (craft.parts.empty()) {
        // First part: becomes the root as it is.
        Craft copy = sub;
        copy.parts[0].parent = -1;
        copy.parts[0].parentNode.clear();
        copy.parts[0].node.clear();
        copy.parts[0].surfaceAttached = false;
        copy.parts[0].attachRotation = astro::Quatd();
        copy.parts[0].position = astro::Vec3d();
        const std::string name = craft.name;
        craft = Craft();
        craft.name = name;
        AppendSub(craft, copy, -1);
        return ResolveAttachments(craft, catalog, error) ? 0 : -1;
    }
    if (parentPart < 0 || parentPart >= static_cast<int>(craft.parts.size())) {
        SetError(error, "invalid parent part");
        return -1;
    }
    const PartDefinition* parentBase = catalog.Find(craft.parts[parentPart].definition);
    const PartDefinition* childBase = catalog.Find(sub.parts[0].definition);
    if (!parentBase || !childBase) {
        SetError(error, "unknown part");
        return -1;
    }
    const PartDefinition parentDef = EffectiveDefinition(*parentBase, craft.parts[parentPart]);
    const PartDefinition childDef = EffectiveDefinition(*childBase, sub.parts[0]);
    const AttachNode* pNode = parentDef.FindNode(parentNode);
    const AttachNode* cNode = childDef.FindNode(subNode);
    if (!pNode || !cNode) {
        SetError(error, "unknown attach node");
        return -1;
    }

    Craft copy = sub;
    CraftPart& root = copy.parts[0];
    root.parentNode = parentNode;
    root.node = subNode;
    root.surfaceAttached = false;
    root.attachOffset = astro::Vec3d();
    root.attachRotation = StackAttachRotation(pNode->direction, cNode->direction);
    root.symmetryGroup = -1;
    const int index = AppendSub(craft, copy, parentPart);
    return ResolveAttachments(craft, catalog, error) ? index : -1;
}

std::vector<int> AttachSurface(Craft& craft, const PartCatalog& catalog, int parentPart, const astro::Vec3d& point,
                               const astro::Vec3d& normal, const Craft& sub, int symmetry, double roll, std::string* error) {
    std::vector<int> roots;
    if (sub.parts.empty() || parentPart < 0 || parentPart >= static_cast<int>(craft.parts.size())) {
        SetError(error, "nothing to attach");
        return roots;
    }
    const PartDefinition* childBase = catalog.Find(sub.parts[0].definition);
    if (!childBase) {
        SetError(error, "unknown part");
        return roots;
    }
    const PartDefinition childDef = EffectiveDefinition(*childBase, sub.parts[0]);
    const AttachNode* srf = childDef.FindNode("srf");
    const astro::Vec3d srfDirection = srf ? srf->direction : astro::Vec3d(-1.0, 0.0, 0.0);

    // Work in the parent's own frame so symmetry copies spin about its axis.
    const CraftPart& parent = craft.parts[parentPart];
    const astro::Quatd toParent = parent.rotation.Conjugate();
    const astro::Vec3d localPoint = toParent.Rotate(point - parent.position);
    const astro::Vec3d localNormal = toParent.Rotate(normal).Normalized();

    const int count = std::max(1, symmetry);
    const int group = count > 1 ? NextSymmetryGroup(craft) : -1;
    for (int k = 0; k < count; ++k) {
        const astro::Quatd spin = astro::Quatd::FromAxisAngle({0.0, 0.0, 1.0}, astro::kTwoPi * k / count);
        const astro::Vec3d n = spin.Rotate(localNormal);
        Craft copy = sub;
        CraftPart& root = copy.parts[0];
        root.surfaceAttached = true;
        root.parentNode.clear();
        root.node = srf ? "srf" : "";
        root.attachOffset = spin.Rotate(localPoint);
        root.attachRotation = SurfaceAttachRotation(n, srfDirection, roll);
        root.symmetryGroup = group;
        roots.push_back(AppendSub(craft, copy, parentPart));
    }
    if (!ResolveAttachments(craft, catalog, error)) {
        roots.clear();
    }
    return roots;
}

Craft Detach(Craft& craft, int part) {
    Craft result;
    result.name = craft.name;
    if (part < 0 || part >= static_cast<int>(craft.parts.size())) {
        return result;
    }
    // The clicked part's subtree becomes the result.
    const std::vector<int> order = Subtree(craft, part);
    std::vector<int> newIndex(craft.parts.size(), -1);
    for (const int old : order) {
        newIndex[old] = static_cast<int>(result.parts.size());
        CraftPart copy = craft.parts[old];
        copy.parent = (old == part) ? -1 : newIndex[copy.parent];
        result.parts.push_back(copy);
    }
    CraftPart& root = result.parts[0];
    root.parentNode.clear();
    root.surfaceAttached = false;
    root.symmetryGroup = -1;

    // Remove it, plus every symmetric counterpart and their subtrees.
    std::vector<bool> removed(craft.parts.size(), false);
    const int group = craft.parts[part].symmetryGroup;
    for (size_t i = 0; i < craft.parts.size(); ++i) {
        if (static_cast<int>(i) == part || (group >= 0 && craft.parts[i].symmetryGroup == group)) {
            for (const int index : Subtree(craft, static_cast<int>(i))) {
                removed[index] = true;
            }
        }
    }
    RemoveParts(craft, removed);
    return result;
}

bool Reroot(Craft& craft, const PartCatalog& catalog, int newRoot, std::string* error) {
    if (newRoot <= 0 || newRoot >= static_cast<int>(craft.parts.size())) {
        return newRoot == 0;
    }
    std::vector<int> path;  // newRoot ... oldRoot
    for (int p = newRoot; p >= 0; p = craft.parts[p].parent) {
        path.push_back(p);
    }
    for (size_t k = 0; k + 1 < path.size(); ++k) {
        if (craft.parts[path[k]].surfaceAttached) {
            SetError(error, "can't re-root through a surface attachment");
            return false;
        }
    }
    // Reverse each link on the path: the old parent now hangs off the old child.
    std::vector<CraftPart> parts = craft.parts;
    for (size_t k = path.size() - 1; k > 0; --k) {
        const int child = path[k - 1];
        const int parent = path[k];
        const CraftPart link = craft.parts[child];
        parts[parent].parent = child;
        parts[parent].parentNode = link.node;
        parts[parent].node = link.parentNode;
        parts[parent].surfaceAttached = false;
        parts[parent].attachRotation = link.attachRotation.Conjugate();
    }
    parts[newRoot].parent = -1;
    parts[newRoot].parentNode.clear();
    parts[newRoot].node.clear();
    parts[newRoot].attachRotation = craft.parts[newRoot].rotation;

    // Reorder so parents precede children (breadth-first from the new root).
    std::vector<std::vector<int>> children(parts.size());
    for (size_t i = 0; i < parts.size(); ++i) {
        if (parts[i].parent >= 0) {
            children[parts[i].parent].push_back(static_cast<int>(i));
        }
    }
    std::vector<int> order{newRoot};
    for (size_t k = 0; k < order.size(); ++k) {
        for (const int c : children[order[k]]) {
            order.push_back(c);
        }
    }
    std::vector<int> newIndex(parts.size(), -1);
    for (size_t k = 0; k < order.size(); ++k) {
        newIndex[order[k]] = static_cast<int>(k);
    }
    Craft result;
    result.name = craft.name;
    for (const int old : order) {
        CraftPart part = parts[old];
        part.parent = part.parent >= 0 ? newIndex[part.parent] : -1;
        result.parts.push_back(part);
    }
    craft = std::move(result);
    return ResolveAttachments(craft, catalog, error);
}

void AutoStage(Craft& craft, const PartCatalog& catalog) {
    // depth = decouplers on the path to the root, counting the part itself if it is one.
    std::vector<int> depth(craft.parts.size(), 0);
    std::vector<const PartDefinition*> defs(craft.parts.size(), nullptr);
    int maxDepth = 0;
    for (size_t i = 0; i < craft.parts.size(); ++i) {
        const CraftPart& part = craft.parts[i];
        defs[i] = catalog.Find(part.definition);
        const int parentDepth = part.parent >= 0 ? depth[part.parent] : 0;
        depth[i] = parentDepth + ((defs[i] && defs[i]->decoupler) ? 1 : 0);
        if (defs[i] && (defs[i]->engine || defs[i]->decoupler)) {
            maxDepth = std::max(maxDepth, depth[i]);
        }
    }
    for (size_t i = 0; i < craft.parts.size(); ++i) {
        CraftPart& part = craft.parts[i];
        part.stage = -1;
        if (!defs[i]) {
            continue;
        }
        if (defs[i]->engine) {
            part.stage = maxDepth - depth[i];
        } else if (defs[i]->decoupler) {
            part.stage = maxDepth - depth[i] + 1;
        }
    }
}

std::vector<std::string> DesignWarnings(const Craft& craft, const PartCatalog& catalog, double surfaceGravity, double surfacePressure) {
    std::vector<std::string> warnings;
    if (craft.parts.empty()) {
        warnings.push_back("The craft is empty.");
        return warnings;
    }
    std::string error;
    if (!ValidateCraft(craft, catalog, &error)) {
        warnings.push_back(error);
        return warnings;
    }
    const VesselModel model(catalog, craft);
    char buffer[256];
    if (model.ReactionTorque() <= 0.0) {
        warnings.push_back("No command part: add a capsule or probe core to control the vessel.");
    }
    int engines = 0;
    for (int i = 0; i < model.PartCount(); ++i) {
        const PartDefinition& def = model.Definition(i);
        if (!def.engine) {
            continue;
        }
        ++engines;
        if (craft.parts[i].stage < 0) {
            std::snprintf(buffer, sizeof(buffer), "%s is not in any stage.", def.name.c_str());
            warnings.push_back(buffer);
        }
        for (const auto& [resource, fraction] : def.engine->propellants) {
            if (fraction > 0.0 && model.FuelSources(i, resource).empty()) {
                std::snprintf(buffer, sizeof(buffer), "%s has no %s to burn.", def.name.c_str(), GetResource(resource).name);
                warnings.push_back(buffer);
            }
        }
    }
    if (engines == 0) {
        warnings.push_back("No engines.");
        return warnings;
    }
    const std::vector<StageInfo> stages = model.AnalyzeStages(surfacePressure);
    if (!stages.empty() && stages.front().startMass > 0.0) {
        VesselModel firstStage = model;
        firstStage.ActivateNextStage();
        const double twr = firstStage.AvailableThrust(surfacePressure) / (stages.front().startMass * surfaceGravity);
        if (twr < 1.0) {
            std::snprintf(buffer, sizeof(buffer), "Liftoff thrust-to-weight is %.2f: the rocket won't leave the pad.", twr);
            warnings.push_back(buffer);
        }
    }
    return warnings;
}

}  // namespace vessel
