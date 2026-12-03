#include "Vessel/Craft.h"

#include "Astro/Constants.h"

#include <algorithm>
#include <cmath>

namespace vessel {

namespace {

void SetError(std::string* error, const std::string& message) {
    if (error) {
        *error = message;
    }
}

std::vector<AttachNode> StackNodes(double halfLength, double topSize, double bottomSize) {
    return {{"top", {0.0, 0.0, halfLength}, {0.0, 0.0, 1.0}, topSize},
            {"bottom", {0.0, 0.0, -halfLength}, {0.0, 0.0, -1.0}, bottomSize}};
}

double FrustumArea(double r1, double r2, double height) {
    return astro::kPi * (r1 + r2) * std::sqrt(height * height + (r1 - r2) * (r1 - r2));
}

}  // namespace

PartDefinition EffectiveDefinition(const PartDefinition& base, const CraftPart& part) {
    if (!base.procedural) {
        return base;
    }
    const ProceduralShape& shape = *base.procedural;
    PartDefinition def = base;
    const double diameter = std::clamp(part.diameter > 0.0 ? part.diameter : shape.defaultDiameter, shape.minDiameter, shape.maxDiameter);
    const double length = std::clamp(part.length > 0.0 ? part.length : shape.defaultLength, shape.minLength, shape.maxLength);
    const double top = std::clamp(part.topDiameter > 0.0 ? part.topDiameter : shape.defaultTopDiameter, shape.minDiameter, shape.maxDiameter);
    const double r = 0.5 * diameter;
    const double h = 0.5 * length;

    // Keep any surface-attach node the catalog entry defines, pushed out to the new radius.
    std::vector<AttachNode> extra;
    for (const AttachNode& node : base.nodes) {
        if (node.id != "top" && node.id != "bottom") {
            AttachNode moved = node;
            const double lateral = std::sqrt(node.position.x * node.position.x + node.position.y * node.position.y);
            if (lateral > 1e-9) {
                moved.position.x *= r / lateral;
                moved.position.y *= r / lateral;
            }
            extra.push_back(moved);
        }
    }

    switch (shape.kind) {
        case ProceduralKind::Tank: {
            def.profile = {{-h, r}, {h, r}};
            def.nodes = StackNodes(h, diameter, diameter);
            const double volume = astro::kPi * r * r * length;
            def.dryMass = volume * shape.dryMassPerVolume;
            // Bulk density of the mixture: total mass over total volume of its parts.
            double massSum = 0.0, volumeSum = 0.0;
            for (int i = 0; i < kResourceCount; ++i) {
                const double m = shape.mixture[i];
                const double density = GetResource(static_cast<Resource>(i)).density;
                if (m > 0.0 && density > 0.0) {
                    massSum += m;
                    volumeSum += m / density;
                }
            }
            TankModule tank;
            if (massSum > 0.0) {
                const double propellant = volume * shape.fillFraction * massSum / volumeSum;
                for (int i = 0; i < kResourceCount; ++i) {
                    tank.capacity[i] = propellant * shape.mixture[i] / massSum;
                }
            }
            def.tank = tank;
            break;
        }
        case ProceduralKind::Adapter: {
            const double rt = 0.5 * top;
            def.profile = {{-h, r}, {h, rt}};
            def.nodes = StackNodes(h, top, diameter);
            def.dryMass = FrustumArea(r, rt, length) * shape.dryMassPerArea;
            break;
        }
        case ProceduralKind::NoseCone: {
            // Tangent ogive: radius rho = (r^2 + L^2) / 2r; at distance x above the base
            // the radius is sqrt(rho^2 - x^2) - (rho - r), reaching 0 at the tip.
            const double rho = (r * r + length * length) / (2.0 * r);
            def.profile.clear();
            constexpr int kSamples = 10;
            double area = 0.0;
            for (int i = 0; i <= kSamples; ++i) {
                const double x = length * i / kSamples;
                const double radius = std::max(0.0, std::sqrt(std::max(0.0, rho * rho - x * x)) - (rho - r));
                def.profile.push_back({-h + x, radius});
                if (i > 0) {
                    area += FrustumArea(def.profile[i - 1].radius, radius, length / kSamples);
                }
            }
            def.nodes = {{"bottom", {0.0, 0.0, -h}, {0.0, 0.0, -1.0}, diameter}};
            def.dryMass = area * shape.dryMassPerArea;
            break;
        }
    }
    def.nodes.insert(def.nodes.end(), extra.begin(), extra.end());
    return def;
}

bool ValidateCraft(const Craft& craft, const PartCatalog& catalog, std::string* error) {
    if (craft.parts.empty()) {
        SetError(error, "craft has no parts");
        return false;
    }
    for (size_t i = 0; i < craft.parts.size(); ++i) {
        const CraftPart& part = craft.parts[i];
        if (!catalog.Find(part.definition)) {
            SetError(error, "unknown part '" + part.definition + "'");
            return false;
        }
        if (i == 0 && part.parent != -1) {
            SetError(error, "part 0 must be the root");
            return false;
        }
        if (i > 0 && (part.parent < 0 || part.parent >= static_cast<int>(i))) {
            SetError(error, "part " + std::to_string(i) + " must have a parent listed before it");
            return false;
        }
    }
    return true;
}

bool ResolveAttachments(Craft& craft, const PartCatalog& catalog, std::string* error) {
    if (!ValidateCraft(craft, catalog, error)) {
        return false;
    }
    std::vector<PartDefinition> defs;
    defs.reserve(craft.parts.size());
    for (const CraftPart& part : craft.parts) {
        defs.push_back(EffectiveDefinition(*catalog.Find(part.definition), part));
    }
    craft.parts[0].rotation = craft.parts[0].attachRotation;
    for (size_t i = 1; i < craft.parts.size(); ++i) {
        CraftPart& part = craft.parts[i];
        const CraftPart& parent = craft.parts[part.parent];
        part.rotation = (parent.rotation * part.attachRotation).Normalized();

        if (part.surfaceAttached) {
            const AttachNode* srf = defs[i].FindNode(part.node);
            const astro::Vec3d srfPosition = srf ? srf->position : astro::Vec3d();
            part.position = parent.position + parent.rotation.Rotate(part.attachOffset) - part.rotation.Rotate(srfPosition);
            continue;
        }
        const AttachNode* parentNode = defs[part.parent].FindNode(part.parentNode);
        const AttachNode* childNode = defs[i].FindNode(part.node);
        if (!parentNode || !childNode) {
            SetError(error, "part " + std::to_string(i) + " (" + part.definition + "): unknown attach node '" +
                                (parentNode ? part.node : part.parentNode) + "'");
            return false;
        }
        part.position = parent.position + parent.rotation.Rotate(parentNode->position) - part.rotation.Rotate(childNode->position);
    }
    return true;
}

namespace {

// The part at a stack node (-1: none) and the node it uses there.
int StackedAt(const Craft& craft, int part, const std::string& node, std::string* otherNode) {
    const CraftPart& self = craft.parts[part];
    if (self.parent >= 0 && !self.surfaceAttached && self.node == node) {
        *otherNode = self.parentNode;
        return self.parent;
    }
    for (size_t i = 0; i < craft.parts.size(); ++i) {
        const CraftPart& other = craft.parts[i];
        if (other.parent == part && !other.surfaceAttached && other.parentNode == node) {
            *otherNode = other.node;
            return static_cast<int>(i);
        }
    }
    return -1;
}

// How wide a part is at the end a node is on.
double EndRadius(const PartDefinition& def, const std::string& node) {
    const AttachNode* at = def.FindNode(node);
    if (!at || def.profile.empty()) {
        return def.MaxRadius();
    }
    const ProfilePoint& end = at->direction.z < 0.0 ? def.profile.front() : def.profile.back();
    return std::max(end.radius, 0.5 * at->size);
}

}  // namespace

void UpdateShrouds(Craft& craft, const std::vector<const PartDefinition*>& definitions) {
    for (size_t i = 0; i < craft.parts.size(); ++i) {
        CraftPart& part = craft.parts[i];
        std::string node;
        const int there = part.shroudLength > 0.0 ? StackedAt(craft, static_cast<int>(i), part.shroudNode, &node) : -1;
        if (there >= 0 && !(definitions[there] && definitions[there]->engine && node == "bottom")) {
            part.shroudLength = 0.0;
        }
    }
    for (size_t i = 0; i < craft.parts.size(); ++i) {
        const PartDefinition* engine = definitions[i];
        if (!engine || !engine->engine || !engine->engine->throttleable) {
            continue;
        }
        std::string belowNode;
        const int below = StackedAt(craft, static_cast<int>(i), "bottom", &belowNode);
        const AttachNode* bottom = engine->FindNode("bottom");
        const AttachNode* top = engine->FindNode("top");
        if (below < 0 || !definitions[below] || !bottom || !top || definitions[below]->heatShield) {
            continue;
        }
        if (definitions[below]->decoupler) {
            std::string unused;
            const int next = StackedAt(craft, below, belowNode == "top" ? "bottom" : "top", &unused);
            if (next >= 0 && definitions[next] && definitions[next]->heatShield) {
                continue;
            }
        }
        std::string aboveNode;
        const int above = StackedAt(craft, static_cast<int>(i), "top", &aboveNode);
        const double room = engine->MaxRadius() + 0.03;
        CraftPart& carrier = craft.parts[below];
        carrier.shroudNode = belowNode;
        carrier.shroudLength = top->position.z - bottom->position.z;
        carrier.shroudRadius = std::max(EndRadius(*definitions[below], belowNode), room);
        carrier.shroudTopRadius = std::max(above >= 0 && definitions[above] ? EndRadius(*definitions[above], aboveNode) : 0.5 * top->size, room);
    }
}

void RebuildShrouds(Craft& craft, const PartCatalog& catalog) {
    std::vector<PartDefinition> owned;
    owned.reserve(craft.parts.size());
    std::vector<const PartDefinition*> definitions;
    for (CraftPart& part : craft.parts) {
        part.shroudLength = 0.0;
        const PartDefinition* base = catalog.Find(part.definition);
        if (base) {
            owned.push_back(EffectiveDefinition(*base, part));
        }
        definitions.push_back(base ? &owned.back() : nullptr);
    }
    UpdateShrouds(craft, definitions);
}

void StowLegs(Craft& craft, const PartCatalog& catalog) {
    double lowest = 1e300, lowestFoot = 1e300;
    for (const CraftPart& part : craft.parts) {
        const PartDefinition* base = catalog.Find(part.definition);
        if (!base) {
            continue;
        }
        const PartDefinition definition = EffectiveDefinition(*base, part);
        for (const double z : {definition.MinZ(), definition.MaxZ()}) {
            const double height = (part.position + part.rotation.Rotate({0.0, 0.0, z})).z;
            (definition.leg ? lowestFoot : lowest) = std::min(definition.leg ? lowestFoot : lowest, height);
        }
    }
    if (lowest > lowestFoot - 0.2) {
        return;  // standing on them, or about to
    }
    for (CraftPart& part : craft.parts) {
        const PartDefinition* base = catalog.Find(part.definition);
        if (base && base->leg && base->leg->travel > 0.0) {
            part.legDown = false;
            part.legDeploy = 0.0;
        }
    }
}

void FillTanks(Craft& craft, const PartCatalog& catalog) {
    for (CraftPart& part : craft.parts) {
        const PartDefinition* base = catalog.Find(part.definition);
        if (!base) {
            continue;
        }
        const PartDefinition def = EffectiveDefinition(*base, part);
        if (def.tank) {
            part.resources = def.tank->capacity;
        }
    }
}

}  // namespace vessel
