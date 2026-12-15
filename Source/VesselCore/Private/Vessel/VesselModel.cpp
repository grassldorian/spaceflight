#include "Vessel/VesselModel.h"

#include "Astro/Constants.h"
#include "Astro/Rocketry.h"

#include <algorithm>
#include <cmath>

namespace vessel {

void SymmetricEigen(const astro::Mat3d& m, astro::Vec3d& values, astro::Mat3d& vectors) {
    double a[3][3];
    double v[3][3] = {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            a[r][c] = 0.5 * (m.m[r][c] + m.m[c][r]);
        }
    }
    const int pairs[3][2] = {{0, 1}, {0, 2}, {1, 2}};
    for (int sweep = 0; sweep < 64; ++sweep) {
        const double off = a[0][1] * a[0][1] + a[0][2] * a[0][2] + a[1][2] * a[1][2];
        const double diag = a[0][0] * a[0][0] + a[1][1] * a[1][1] + a[2][2] * a[2][2];
        if (off <= 1e-30 * (diag > 0.0 ? diag : 1.0)) {
            break;
        }
        for (const auto& pq : pairs) {
            const int p = pq[0], q = pq[1];
            const double apq = a[p][q];
            if (std::fabs(apq) < 1e-300) {
                continue;
            }
            const double theta = (a[q][q] - a[p][p]) / (2.0 * apq);
            const double t = (theta >= 0.0 ? 1.0 : -1.0) / (std::fabs(theta) + std::sqrt(theta * theta + 1.0));
            const double c = 1.0 / std::sqrt(t * t + 1.0);
            const double s = t * c;
            a[p][p] -= t * apq;
            a[q][q] += t * apq;
            a[p][q] = a[q][p] = 0.0;
            for (int r = 0; r < 3; ++r) {
                if (r != p && r != q) {
                    const double arp = a[r][p], arq = a[r][q];
                    a[r][p] = a[p][r] = c * arp - s * arq;
                    a[r][q] = a[q][r] = s * arp + c * arq;
                }
                const double vrp = v[r][p], vrq = v[r][q];
                v[r][p] = c * vrp - s * vrq;
                v[r][q] = s * vrp + c * vrq;
            }
        }
    }
    values = {a[0][0], a[1][1], a[2][2]};
    astro::Vec3d c0{v[0][0], v[1][0], v[2][0]};
    astro::Vec3d c1{v[0][1], v[1][1], v[2][1]};
    astro::Vec3d c2{v[0][2], v[1][2], v[2][2]};
    if (astro::Dot(astro::Cross(c0, c1), c2) < 0.0) {
        c2 = -c2;  // keep a right-handed basis (a proper rotation)
    }
    vectors = astro::Mat3d::FromColumns(c0, c1, c2);
}

VesselModel::VesselModel(const PartCatalog& catalog, Craft craft) : catalog_(&catalog), craft_(std::move(craft)) {
    RebuildDefinitions();
}

void VesselModel::RebuildDefinitions() {
    definitions_.clear();
    definitions_.reserve(craft_.parts.size());
    std::vector<std::shared_ptr<const PartDefinition>> owned;
    for (const CraftPart& part : craft_.parts) {
        const PartDefinition* base = catalog_->Find(part.definition);
        if (base && base->procedural) {
            owned.push_back(std::make_shared<const PartDefinition>(EffectiveDefinition(*base, part)));
            definitions_.push_back(owned.back().get());
        } else {
            definitions_.push_back(base);
        }
    }
    ownedDefinitions_ = std::move(owned);
    UpdateShrouds(craft_, definitions_);
}

void VesselModel::SetLegs(bool down) {
    for (size_t i = 0; i < craft_.parts.size(); ++i) {
        const PartDefinition& part = *definitions_[i];
        if ((part.leg && part.leg->travel > 0.0) || (part.airframe && !part.airframe->wheels.empty())) {
            craft_.parts[i].legDown = down;
        }
    }
}

void VesselModel::MoveLegs(double dt) {
    for (size_t i = 0; i < craft_.parts.size(); ++i) {
        const PartDefinition& definition = *definitions_[i];
        if (definition.leg || definition.airframe) {
            CraftPart& part = craft_.parts[i];
            const double step = dt / std::max(definition.leg ? definition.leg->moveTime : definition.airframe->gearTime, 0.1);
            part.legDeploy = std::clamp(part.legDeploy + (part.legDown ? step : -step), 0.0, 1.0);
        }
    }
}

std::vector<std::vector<int>> VesselModel::Neighbours() const {
    std::vector<std::vector<int>> neighbours(craft_.parts.size());
    for (size_t i = 0; i < craft_.parts.size(); ++i) {
        const int parent = craft_.parts[i].parent;
        if (parent >= 0) {
            neighbours[i].push_back(parent);
            neighbours[parent].push_back(static_cast<int>(i));
        }
    }
    return neighbours;
}

MassProperties VesselModel::ComputeMassProperties() const {
    MassProperties props;
    struct PartMass {
        double mass;
        astro::Vec3d com;
        double radius, height;
        astro::Quatd rotation;
        astro::Vec3d box;  // m; zero: a cylinder
    };
    std::vector<PartMass> masses;
    masses.reserve(craft_.parts.size());
    astro::Vec3d moment;
    for (size_t i = 0; i < craft_.parts.size(); ++i) {
        const CraftPart& part = craft_.parts[i];
        const PartDefinition& def = *definitions_[i];
        if (def.airframe && !def.airframe->masses.empty()) {
            // A plane's weights, each in its place.
            auto add = [&](const MassLump& lump, double mass) {
                const astro::Vec3d com = part.position + part.rotation.Rotate(lump.position);
                masses.push_back({mass, com, 0.0, 0.0, part.rotation, lump.size});
                props.mass += mass;
                moment += com * mass;
            };
            for (const MassLump& lump : def.airframe->masses) {
                add(lump, lump.mass);
            }
            add(def.airframe->fuel, TotalMass(part.resources));
            continue;
        }
        const double mass = def.dryMass + TotalMass(part.resources);
        const astro::Vec3d com = part.position + part.rotation.Rotate(ProfileCentroid(def.profile));
        masses.push_back({mass, com, def.MaxRadius(), def.Height(), part.rotation, {}});
        props.mass += mass;
        moment += com * mass;
    }
    if (props.mass <= 0.0) {
        return props;
    }
    props.centerOfMass = moment / props.mass;

    astro::Mat3d inertia;
    for (int r = 0; r < 3; ++r) {
        inertia.m[r][r] = 0.0;
    }
    for (const PartMass& pm : masses) {
        // Each part as a solid cylinder about its own axis, rotated into craft axes.
        const double lateral = pm.mass * (3.0 * pm.radius * pm.radius + pm.height * pm.height) / 12.0;
        const double axial = 0.5 * pm.mass * pm.radius * pm.radius;
        astro::Mat3d local;
        local.m[0][0] = lateral;
        local.m[1][1] = lateral;
        local.m[2][2] = axial;
        if (pm.box.LengthSquared() > 0.0) {
            const astro::Vec3d s{pm.box.x * pm.box.x, pm.box.y * pm.box.y, pm.box.z * pm.box.z};
            local.m[0][0] = pm.mass * (s.y + s.z) / 12.0;
            local.m[1][1] = pm.mass * (s.x + s.z) / 12.0;
            local.m[2][2] = pm.mass * (s.x + s.y) / 12.0;
        }
        const astro::Mat3d rot = pm.rotation.ToMatrix();
        const astro::Mat3d rotated = rot * local * rot.Transposed();
        // Parallel-axis term: m (|d|^2 I - d d^T).
        const astro::Vec3d d = pm.com - props.centerOfMass;
        const double d2 = d.LengthSquared();
        const double dv[3] = {d.x, d.y, d.z};
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                inertia.m[r][c] += rotated.m[r][c] + pm.mass * ((r == c ? d2 : 0.0) - dv[r] * dv[c]);
            }
        }
    }
    props.inertia = inertia;
    SymmetricEigen(inertia, props.principalMoments, props.principalAxes);
    return props;
}

double VesselModel::MinZ() const {
    double z = 1e300;
    for (size_t i = 0; i < craft_.parts.size(); ++i) {
        const CraftPart& part = craft_.parts[i];
        const PartDefinition& def = *definitions_[i];
        z = std::min({z, (part.position + part.rotation.Rotate({0.0, 0.0, def.MinZ()})).z,
                      (part.position + part.rotation.Rotate({0.0, 0.0, def.MaxZ()})).z});
    }
    return z;
}

double VesselModel::MaxZ() const {
    double z = -1e300;
    for (size_t i = 0; i < craft_.parts.size(); ++i) {
        const CraftPart& part = craft_.parts[i];
        const PartDefinition& def = *definitions_[i];
        z = std::max({z, (part.position + part.rotation.Rotate({0.0, 0.0, def.MinZ()})).z,
                      (part.position + part.rotation.Rotate({0.0, 0.0, def.MaxZ()})).z});
    }
    return z;
}

int VesselModel::NextStage() const {
    int next = -1;
    for (const CraftPart& part : craft_.parts) {
        if (part.stage >= 0 && !part.activated && (next < 0 || part.stage < next)) {
            next = part.stage;
        }
    }
    return next;
}

StageEvents VesselModel::ActivateNextStage() {
    StageEvents events;
    events.stage = NextStage();
    if (events.stage < 0) {
        return events;
    }
    for (size_t i = 0; i < craft_.parts.size(); ++i) {
        CraftPart& part = craft_.parts[i];
        if (part.stage != events.stage || part.activated) {
            continue;
        }
        part.activated = true;
        if (definitions_[i]->engine) {
            events.ignited.push_back(static_cast<int>(i));
        }
        if (definitions_[i]->decoupler) {
            events.decoupled.push_back(static_cast<int>(i));
        }
    }
    return events;
}

std::vector<Craft> VesselModel::Decouple(int decouplerPart) {
    std::vector<Craft> pieces;
    if (decouplerPart < 0 || decouplerPart >= PartCount() || !definitions_[decouplerPart]->decoupler) {
        return pieces;
    }
    const std::string& node = definitions_[decouplerPart]->decoupler->detachNode;

    // Roots of the subtrees that come away.
    std::vector<int> farRoots;
    if (craft_.parts[decouplerPart].parent >= 0 && craft_.parts[decouplerPart].node == node) {
        farRoots.push_back(decouplerPart);
    }
    for (size_t i = 0; i < craft_.parts.size(); ++i) {
        if (craft_.parts[i].parent == decouplerPart && craft_.parts[i].parentNode == node) {
            farRoots.push_back(static_cast<int>(i));
        }
    }
    if (farRoots.empty()) {
        return pieces;
    }

    std::vector<std::vector<int>> children(craft_.parts.size());
    for (size_t i = 1; i < craft_.parts.size(); ++i) {
        children[craft_.parts[i].parent].push_back(static_cast<int>(i));
    }

    std::vector<bool> removed(craft_.parts.size(), false);
    for (const int farRoot : farRoots) {
        // Collect the subtree breadth-first so parents precede children.
        std::vector<int> order{farRoot};
        for (size_t k = 0; k < order.size(); ++k) {
            for (const int child : children[order[k]]) {
                order.push_back(child);
            }
        }
        std::vector<int> newIndex(craft_.parts.size(), -1);
        Craft piece;
        piece.name = craft_.name + " debris";
        for (const int old : order) {
            newIndex[old] = static_cast<int>(piece.parts.size());
            CraftPart part = craft_.parts[old];
            if (old == farRoot) {
                part.parent = -1;
                part.parentNode.clear();
                part.node.clear();
            } else {
                part.parent = newIndex[part.parent];
            }
            piece.parts.push_back(part);
            removed[old] = true;
        }
        pieces.push_back(std::move(piece));
    }

    // Compact the remaining parts (order is preserved, so parents still precede children).
    std::vector<int> remap(craft_.parts.size(), -1);
    std::vector<CraftPart> kept;
    for (size_t i = 0; i < craft_.parts.size(); ++i) {
        if (!removed[i]) {
            remap[i] = static_cast<int>(kept.size());
            kept.push_back(craft_.parts[i]);
        }
    }
    for (CraftPart& part : kept) {
        part.parent = part.parent >= 0 ? remap[part.parent] : -1;
    }
    craft_.parts = std::move(kept);
    RebuildDefinitions();
    return pieces;
}

std::vector<Craft> VesselModel::RemovePart(int partIndex) {
    std::vector<Craft> pieces;
    if (partIndex < 0 || partIndex >= PartCount()) {
        return pieces;
    }
    std::vector<std::vector<int>> children(craft_.parts.size());
    for (size_t i = 1; i < craft_.parts.size(); ++i) {
        children[craft_.parts[i].parent].push_back(static_cast<int>(i));
    }
    std::vector<bool> removed(craft_.parts.size(), false);
    removed[partIndex] = true;
    for (const int farRoot : children[partIndex]) {
        std::vector<int> order{farRoot};
        for (size_t k = 0; k < order.size(); ++k) {
            for (const int child : children[order[k]]) {
                order.push_back(child);
            }
        }
        std::vector<int> newIndex(craft_.parts.size(), -1);
        Craft piece;
        piece.name = craft_.name + " debris";
        for (const int old : order) {
            newIndex[old] = static_cast<int>(piece.parts.size());
            CraftPart part = craft_.parts[old];
            if (old == farRoot) {
                part.parent = -1;
                part.parentNode.clear();
                part.node.clear();
            } else {
                part.parent = newIndex[part.parent];
            }
            piece.parts.push_back(part);
            removed[old] = true;
        }
        pieces.push_back(std::move(piece));
    }

    std::vector<int> remap(craft_.parts.size(), -1);
    std::vector<CraftPart> kept;
    for (size_t i = 0; i < craft_.parts.size(); ++i) {
        if (!removed[i]) {
            remap[i] = static_cast<int>(kept.size());
            kept.push_back(craft_.parts[i]);
        }
    }
    for (CraftPart& part : kept) {
        part.parent = part.parent >= 0 ? remap[part.parent] : -1;
    }
    craft_.parts = std::move(kept);
    RebuildDefinitions();
    return pieces;
}

std::vector<int> VesselModel::FuelSources(int enginePart, Resource resource) const {
    std::vector<int> sources;
    auto holds = [&](int part) {
        const PartDefinition& def = *definitions_[part];
        return def.tank && def.tank->capacity[static_cast<int>(resource)] > 0.0;
    };
    if (GetResource(resource).flow == FlowMode::NoFlow) {
        if (holds(enginePart)) {
            sources.push_back(enginePart);
        }
        return sources;
    }
    // Breadth-first through connected parts; decouplers block crossfeed.
    const std::vector<std::vector<int>> neighbours = Neighbours();
    std::vector<bool> visited(craft_.parts.size(), false);
    std::vector<int> queue{enginePart};
    visited[enginePart] = true;
    for (size_t k = 0; k < queue.size(); ++k) {
        const int part = queue[k];
        if (holds(part)) {
            sources.push_back(part);
        }
        for (const int next : neighbours[part]) {
            if (!visited[next] && !definitions_[next]->decoupler) {
                visited[next] = true;
                queue.push_back(next);
            }
        }
    }
    return sources;
}

namespace {

// 0..1 of full thrust: the throttle maps to [minThrottle, 1] above zero.
double EffectiveThrottle(const EngineModule& engine, double throttle) {
    if (!engine.throttleable) {
        return 1.0;
    }
    return throttle > 0.0 ? engine.minThrottle + (1.0 - engine.minThrottle) * std::min(1.0, throttle) : 0.0;
}

}  // namespace

EngineOutput VesselModel::UpdateEngines(double dt, double throttle, double ambientPressure, const astro::Vec3d& gimbalCommand, const EngineStart& start) {
    EngineOutput out;
    const astro::Vec3d com = ComputeMassProperties().centerOfMass;
    const double commandMagnitude = std::min(1.0, gimbalCommand.Length());

    for (size_t i = 0; i < craft_.parts.size(); ++i) {
        CraftPart& part = craft_.parts[i];
        const PartDefinition& def = *definitions_[i];
        part.gimbal = {};
        if (!def.engine || !part.activated || part.flamedOut) {
            continue;
        }
        const EngineModule& engine = *def.engine;
        ++out.activeEngines;
        const double effective = EffectiveThrottle(engine, throttle) * start.Of(engine);
        if (effective <= 0.0 || engine.ispVacuum <= 0.0) {
            continue;
        }

        const double maxMassFlow = engine.thrustVacuum / (engine.ispVacuum * astro::kG0);
        const double massFlow = maxMassFlow * effective;

        // Find out how much of each propellant is reachable, then burn the limiting fraction.
        double scale = 1.0;
        std::vector<std::vector<int>> sources(engine.propellants.size());
        std::vector<double> available(engine.propellants.size(), 0.0);
        for (size_t k = 0; k < engine.propellants.size(); ++k) {
            const auto [resource, fraction] = engine.propellants[k];
            sources[k] = FuelSources(static_cast<int>(i), resource);
            for (const int s : sources[k]) {
                available[k] += craft_.parts[s].resources[static_cast<int>(resource)];
            }
            const double needed = massFlow * dt * fraction;
            if (needed > 0.0) {
                scale = std::min(scale, available[k] / needed);
            }
        }
        scale = std::max(0.0, scale);
        for (size_t k = 0; k < engine.propellants.size(); ++k) {
            const auto [resource, fraction] = engine.propellants[k];
            const double burn = massFlow * dt * fraction * scale;
            if (burn <= 0.0 || available[k] <= 0.0) {
                continue;
            }
            // Draw from every source in proportion to what it holds.
            for (const int s : sources[k]) {
                double& amount = craft_.parts[s].resources[static_cast<int>(resource)];
                amount = std::max(0.0, amount - burn * (amount / available[k]));
            }
        }
        if (scale < 1.0) {
            part.flamedOut = true;
        }
        if (scale <= 0.0) {
            continue;
        }

        const double isp = astro::IspAtPressure(engine.ispVacuum, engine.ispSeaLevel, ambientPressure);
        const double thrust = massFlow * scale * isp * astro::kG0;
        astro::Vec3d direction = part.rotation.Rotate(engine.thrustDirection).Normalized();
        const astro::Vec3d point = part.position + part.rotation.Rotate(engine.thrustPoint);
        const astro::Vec3d lever = point - com;

        if (engine.gimbalDeg > 0.0 && commandMagnitude > 1e-6) {
            // Deflect towards the direction whose torque best matches the command.
            astro::Vec3d deflect = astro::Cross(gimbalCommand, lever);
            deflect = deflect - direction * astro::Dot(deflect, direction);
            if (deflect.LengthSquared() > 1e-18) {
                const double angle = engine.gimbalDeg * astro::kDegToRad * commandMagnitude;
                part.gimbal = astro::Cross(direction, deflect.Normalized()) * angle;
                direction = (direction * std::cos(angle) + deflect.Normalized() * std::sin(angle)).Normalized();
            }
        }

        const astro::Vec3d force = direction * thrust;
        out.force += force;
        out.torque += astro::Cross(lever, force);
        out.massFlow += massFlow * scale;
        ++out.burningEngines;
    }
    return out;
}

double VesselModel::AvailableThrust(double ambientPressure, double throttle) const {
    double thrust = 0.0;
    for (size_t i = 0; i < craft_.parts.size(); ++i) {
        const CraftPart& part = craft_.parts[i];
        const PartDefinition& def = *definitions_[i];
        if (def.engine && part.activated && !part.flamedOut && def.engine->ispVacuum > 0.0) {
            thrust += def.engine->thrustVacuum * EffectiveThrottle(*def.engine, throttle) *
                      astro::IspAtPressure(def.engine->ispVacuum, def.engine->ispSeaLevel, ambientPressure) / def.engine->ispVacuum;
        }
    }
    return thrust;
}

double VesselModel::ReactionTorque() const {
    double torque = 0.0;
    for (const PartDefinition* def : definitions_) {
        if (def->command) {
            torque += def->command->reactionTorque;
        }
    }
    return torque;
}

double VesselModel::ResourceTotal(Resource resource) const {
    double total = 0.0;
    for (const CraftPart& part : craft_.parts) {
        total += part.resources[static_cast<int>(resource)];
    }
    return total;
}

std::vector<StageInfo> VesselModel::AnalyzeStages(double ambientPressure) const {
    std::vector<StageInfo> stages;
    VesselModel sim = *this;
    int currentStage = -1;
    for (const CraftPart& part : sim.craft_.parts) {
        if (part.activated) {
            currentStage = std::max(currentStage, part.stage);
        }
    }

    for (int guard = 0; guard < 64; ++guard) {
        // Burn whatever is lit until it runs dry.
        StageInfo info;
        info.stage = currentStage;
        info.startMass = sim.ComputeMassProperties().mass;
        info.thrust = sim.AvailableThrust(ambientPressure);
        double mass = info.startMass;
        double nominalFlow = 0.0;  // flow of a full step; the last step of a burn is partial
        constexpr double kStep = 0.5;
        for (int step = 0; step < 100000; ++step) {
            const EngineOutput out = sim.UpdateEngines(kStep, 1.0, ambientPressure, {});
            if (out.burningEngines == 0 || out.massFlow <= 0.0) {
                break;
            }
            nominalFlow = std::max(nominalFlow, out.massFlow);
            const double newMass = sim.ComputeMassProperties().mass;
            if (newMass < mass) {
                const double exhaustVelocity = out.force.Length() / out.massFlow;
                info.deltaV += exhaustVelocity * std::log(mass / newMass);
                info.burnTime += (mass - newMass) / nominalFlow;
            }
            mass = newMass;
        }
        info.endMass = mass;
        if (info.deltaV > 0.0 || info.stage >= 0) {
            stages.push_back(info);
        }

        if (sim.NextStage() < 0) {
            break;
        }
        currentStage = sim.ActivateNextStage().stage;
        // Fire this stage's decouplers. Indices change after each split, so re-scan
        // by stage instead of using the indices ActivateNextStage reported.
        for (bool fired = true; fired;) {
            fired = false;
            for (int i = 0; i < sim.PartCount(); ++i) {
                const CraftPart& part = sim.craft_.parts[i];
                if (sim.definitions_[i]->decoupler && part.activated && part.stage == currentStage) {
                    const std::vector<Craft> pieces = sim.Decouple(i);
                    if (!pieces.empty()) {
                        fired = true;
                        break;
                    }
                }
            }
        }
    }
    // Drop the "nothing lit yet" entry before the first stage on the pad.
    stages.erase(std::remove_if(stages.begin(), stages.end(),
                                [](const StageInfo& s) { return s.stage < 0 && s.deltaV <= 0.0; }),
                 stages.end());
    return stages;
}

}  // namespace vessel
