#include "Vessel/Aerothermal.h"

#include "Astro/Constants.h"

#include <algorithm>
#include <cmath>

namespace vessel {

namespace {

constexpr double kSideCd = 1.1;           // crossflow over a cylinder
constexpr double kSkinFriction = 0.003;   // turbulent skin-friction coefficient
constexpr double kStefanBoltzmann = 5.670374419e-8;
constexpr double kMinSinkTemperature = 250.0;   // sunlight and planet glow keep parts at least this warm
constexpr double kSkinToInterior = 15.0;        // W/(m^2 K)
constexpr double kJointConductance = 200.0;     // W/K between attached parts
constexpr double kShieldedHeating = 0.04;       // share of the flux that reaches parts in another's wake
constexpr double kThermalStep = 0.05;           // s, largest thermal sub-step
constexpr double kHotSkinPerFrontal = 1.2;      // hot skin area per m^2 of frontal area

const astro::Vec3d kFaceNormals[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};

// Radius at one end of a stack node: top for nodes pointing +z, bottom for -z.
double EndRadius(const PartDefinition& def, const AttachNode& node, int& outFace) {
    if (node.direction.z > 0.5) {
        outFace = kPosZ;
        return def.profile.back().radius;
    }
    if (node.direction.z < -0.5) {
        outFace = kNegZ;
        return def.profile.front().radius;
    }
    outFace = -1;
    return 0.0;
}

void CoverFace(DragCube& cube, int face, double covered) {
    if (face < 0 || covered <= 0.0) {
        return;
    }
    double cdA = cube.area[face] * cube.cd[face];
    // End caps are flat (Cd 1), so covering one removes area and Cd*A alike.
    cube.area[face] = std::max(0.0, cube.area[face] - covered);
    cdA = std::max(0.0, cdA - covered);
    cube.cd[face] = cube.area[face] > 1e-9 ? cdA / cube.area[face] : 0.0;
}

}  // namespace

DragCube ComputeDragCube(const PartDefinition& def) {
    DragCube cube;
    const std::vector<ProfilePoint>& p = def.profile;
    if (p.size() < 2) {
        return cube;
    }
    double side = 0.0;
    double topArea = 0.0, topCdA = 0.0;
    double bottomArea = 0.0, bottomCdA = 0.0;
    double wetted = 0.0;
    for (size_t i = 1; i < p.size(); ++i) {
        const double dz = p[i].z - p[i - 1].z;
        const double dr = p[i].radius - p[i - 1].radius;
        side += (p[i].radius + p[i - 1].radius) * dz;
        const double slant = std::sqrt(dz * dz + dr * dr);
        wetted += astro::kPi * (p[i].radius + p[i - 1].radius) * slant;
        if (slant <= 0.0) {
            continue;
        }
        const double sin2 = (dr * dr) / (slant * slant);
        const double annulus = astro::kPi * std::fabs(p[i - 1].radius * p[i - 1].radius - p[i].radius * p[i].radius);
        if (dr < 0.0) {
            // Narrows going up: this surface faces +z.
            topArea += annulus;
            topCdA += annulus * sin2;
        } else if (dr > 0.0) {
            bottomArea += annulus;
            bottomCdA += annulus * sin2;
        }
    }
    const double topCap = astro::kPi * p.back().radius * p.back().radius;
    const double bottomCap = astro::kPi * p.front().radius * p.front().radius;
    topArea += topCap;
    topCdA += topCap;
    bottomArea += bottomCap;
    bottomCdA += bottomCap;

    for (int face = kPosX; face <= kNegY; ++face) {
        cube.area[face] = side;
        cube.cd[face] = kSideCd;
    }
    cube.area[kPosZ] = topArea;
    cube.cd[kPosZ] = topArea > 0.0 ? topCdA / topArea : 0.0;
    cube.area[kNegZ] = bottomArea;
    cube.cd[kNegZ] = bottomArea > 0.0 ? bottomCdA / bottomArea : 0.0;
    cube.axialFriction = kSkinFriction * wetted;
    return cube;
}

std::vector<DragCube> ComputeVesselDragCubes(const VesselModel& model) {
    std::vector<DragCube> cubes;
    cubes.reserve(model.PartCount());
    for (int i = 0; i < model.PartCount(); ++i) {
        cubes.push_back(ComputeDragCube(model.Definition(i)));
    }
    const std::vector<CraftPart>& parts = model.GetCraft().parts;
    for (int i = 0; i < model.PartCount(); ++i) {
        const CraftPart& part = parts[i];
        if (part.parent < 0 || part.surfaceAttached) {
            continue;
        }
        const PartDefinition& child = model.Definition(i);
        const PartDefinition& parent = model.Definition(part.parent);
        const AttachNode* childNode = child.FindNode(part.node);
        const AttachNode* parentNode = parent.FindNode(part.parentNode);
        if (!childNode || !parentNode) {
            continue;
        }
        int childFace = -1, parentFace = -1;
        const double childRadius = EndRadius(child, *childNode, childFace);
        const double parentRadius = EndRadius(parent, *parentNode, parentFace);
        const double radius = std::min(childRadius, parentRadius);
        const double covered = astro::kPi * radius * radius;
        CoverFace(cubes[i], childFace, covered);
        CoverFace(cubes[part.parent], parentFace, covered);
    }
    return cubes;
}

double DragArea(const DragCube& cube, const astro::Vec3d& motion) {
    double cdA = cube.axialFriction * std::fabs(motion.z);
    for (int face = 0; face < 6; ++face) {
        cdA += cube.area[face] * cube.cd[face] * std::max(0.0, astro::Dot(kFaceNormals[face], motion));
    }
    return cdA;
}

double FrontalArea(const DragCube& cube, const astro::Vec3d& motion) {
    double area = 0.0;
    for (int face = 0; face < 6; ++face) {
        area += cube.area[face] * std::max(0.0, astro::Dot(kFaceNormals[face], motion));
    }
    return area;
}

double MachDragFactor(double mach) {
    if (mach < 0.8) {
        return 1.0;
    }
    if (mach < 1.1) {
        const double t = (mach - 0.8) / 0.3;
        return 1.0 + 0.6 * t * t * (3.0 - 2.0 * t);
    }
    return 1.2 + 0.4 * std::exp(-(mach - 1.1) / 1.2);
}

double HeatingSpeed(double airSpeed) {
    const double t = std::clamp((airSpeed - 900.0) / 1500.0, 0.0, 1.0);
    return airSpeed * (1.0 + t * t * (3.0 - 2.0 * t));
}

double ProfileSurfaceArea(const std::vector<ProfilePoint>& p) {
    if (p.size() < 2) {
        return 0.0;
    }
    double area = astro::kPi * (p.front().radius * p.front().radius + p.back().radius * p.back().radius);
    for (size_t i = 1; i < p.size(); ++i) {
        const double dz = p[i].z - p[i - 1].z;
        const double dr = p[i].radius - p[i - 1].radius;
        area += astro::kPi * (p[i].radius + p[i - 1].radius) * std::sqrt(dz * dz + dr * dr);
    }
    return area;
}

double CircleOverlap(double r1, double r2, double d) {
    if (r1 <= 0.0 || r2 <= 0.0 || d >= r1 + r2) {
        return 0.0;
    }
    if (d <= std::fabs(r1 - r2)) {
        const double r = std::min(r1, r2);
        return astro::kPi * r * r;
    }
    const double a = std::acos(std::clamp((d * d + r1 * r1 - r2 * r2) / (2.0 * d * r1), -1.0, 1.0));
    const double b = std::acos(std::clamp((d * d + r2 * r2 - r1 * r1) / (2.0 * d * r2), -1.0, 1.0));
    const double k = (-d + r1 + r2) * (d + r1 - r2) * (d - r1 + r2) * (d + r1 + r2);
    return r1 * r1 * a + r2 * r2 * b - 0.5 * std::sqrt(std::max(0.0, k));
}

AeroResult UpdateAerothermal(VesselModel& model, const std::vector<DragCube>& cubes, const AeroEnvironment& env, double dt) {
    AeroResult result;
    const int count = model.PartCount();
    if (count == 0 || static_cast<int>(cubes.size()) != count || dt <= 0.0) {
        return result;
    }
    std::vector<CraftPart>& parts = model.MutableCraft().parts;
    const double speed = env.airVelocity.Length();
    const bool bMoving = speed > 1e-3 && env.density > 0.0;
    const astro::Vec3d motion = bMoving ? env.airVelocity / speed : astro::Vec3d(0.0, 0.0, 1.0);
    const double q = 0.5 * env.density * speed * speed;
    result.dynamicPressure = q;
    result.mach = env.speedOfSound > 0.0 ? speed / env.speedOfSound : 0.0;
    const double machFactor = MachDragFactor(result.mach);

    // Per-part geometry along the flow.
    struct PartFlow {
        astro::Vec3d centre;
        double frontal = 0.0;   // m^2 facing the motion
        double cdFrontal = 0.0; // Cd of that area
        double radius = 0.0;    // radius of a disc with the frontal area
        double along = 0.0;     // position along the motion (larger = further upstream)
        double exposed = 1.0;   // share of the frontal area not hidden behind upstream parts
        double wakeRadius = 0.0; // radius of the part that hides it most (sets the wake flux)
    };
    std::vector<PartFlow> flow(count);
    for (int i = 0; i < count; ++i) {
        const CraftPart& part = parts[i];
        const PartDefinition& def = model.Definition(i);
        const astro::Vec3d local = part.rotation.Conjugate().Rotate(motion);
        PartFlow& f = flow[i];
        f.centre = part.position + part.rotation.Rotate(ProfileCentroid(def.profile));
        f.frontal = FrontalArea(cubes[i], local);
        f.cdFrontal = f.frontal > 1e-9 ? DragArea(cubes[i], local) / f.frontal : 0.0;
        f.radius = std::sqrt(f.frontal / astro::kPi);
        f.along = astro::Dot(f.centre, motion);

        if (bMoving && !def.airframe) {  // (Airplane works out what the air does to a plane)
            // Pressure pushes each exposed face along its inward normal (Newtonian
            // flow), so a tilted body also gets a side force: blunt bodies fly
            // stably blunt end first and generate some lift. Skin friction acts
            // against the motion.
            astro::Vec3d force;
            for (int face = 0; face < 6; ++face) {
                const double exposure = astro::Dot(kFaceNormals[face], local);
                if (exposure > 0.0) {
                    force -= kFaceNormals[face] * (q * cubes[i].area[face] * cubes[i].cd[face] * exposure * machFactor);
                }
            }
            force -= local * (q * cubes[i].axialFriction * std::fabs(local.z) * machFactor);
            if (force.LengthSquared() > 0.0) {
                result.forces.push_back({i, part.rotation.Rotate(force), f.centre});
            }
        }
    }
    // Wake shielding: a part hidden behind one further upstream takes little heat.
    for (int i = 0; i < count; ++i) {
        double hidden = 0.0;
        const double ownArea = astro::kPi * flow[i].radius * flow[i].radius;
        if (ownArea <= 1e-9) {
            continue;
        }
        for (int j = 0; j < count; ++j) {
            if (j == i || flow[j].along <= flow[i].along + 1e-3) {
                continue;
            }
            const astro::Vec3d offset = flow[i].centre - flow[j].centre;
            const double lateral = (offset - motion * astro::Dot(offset, motion)).Length();
            const double overlap = CircleOverlap(flow[i].radius, flow[j].radius, lateral) / ownArea;
            if (overlap > hidden) {
                hidden = overlap;
                flow[i].wakeRadius = std::max(model.Definition(j).MaxRadius(), flow[j].radius);
            }
        }
        flow[i].exposed = 1.0 - std::min(1.0, hidden);
    }

    // Parachutes.
    for (int i = 0; i < count; ++i) {
        CraftPart& part = parts[i];
        const PartDefinition& def = model.Definition(i);
        if (!def.parachute || !part.activated || part.chuteCut) {
            continue;
        }
        const ParachuteModule& chute = *def.parachute;
        if (part.chuteDeploy <= 0.0) {
            if (bMoving && env.altitude < chute.deployAltitude && speed < chute.maxDeploySpeed) {
                part.chuteDeploy = 1e-3;
            }
            continue;
        }
        part.chuteDeploy = std::min(1.0, part.chuteDeploy + dt / std::max(chute.deployTime, 1e-3));
        if (q * part.chuteDeploy > chute.maxDynamicPressure) {
            part.chuteCut = true;
            part.chuteDeploy = 0.0;
            result.chutesTorn.push_back(i);
            continue;
        }
        if (bMoving) {
            const double area = astro::kPi * 0.25 * chute.diameter * chute.diameter * part.chuteDeploy * part.chuteDeploy;
            const astro::Vec3d top = part.position + part.rotation.Rotate({0.0, 0.0, def.MaxZ()});
            result.forces.push_back({i, motion * (-q * area * chute.dragCoefficient), top});
        }
    }

    // Heating.
    const double sink = std::max(env.ambientTemperature, kMinSinkTemperature);
    const double sink4 = sink * sink * sink * sink;
    struct PartHeat {
        double input = 0.0;      // W into the skin
        double skinArea = 0.0;   // hot skin: the side facing the flow (all of it at rest)
        double skinCapacity = 1.0;
        double interiorCapacity = 1.0;
    };
    std::vector<PartHeat> heat(count);
    for (int i = 0; i < count; ++i) {
        CraftPart& part = parts[i];
        const PartDefinition& def = model.Definition(i);
        if (part.skinTemperature <= 0.0) {
            part.skinTemperature = std::max(sink, 288.0);
        }
        if (part.temperature <= 0.0) {
            part.temperature = part.skinTemperature;
        }
        PartHeat& h = heat[i];
        // Like KSP's exposed/unexposed skin split: in an airflow only the skin facing it
        // heats up and radiates at that temperature; the lee side stays cool.
        const double wetted = std::max(ProfileSurfaceArea(def.profile), 0.01);
        h.skinArea = (bMoving && flow[i].frontal > 0.0) ? std::clamp(flow[i].frontal * kHotSkinPerFrontal, 0.25 * wetted, wetted) : wetted;
        const double skinMass = std::max(def.skinMassPerArea * h.skinArea, 1.0);
        const double mass = def.dryMass + TotalMass(part.resources);
        h.skinCapacity = skinMass * def.specificHeat;
        h.interiorCapacity = std::max(mass - skinMass, skinMass) * def.specificHeat;
        if (bMoving && env.suttonGraves > 0.0) {
            const double hot = HeatingSpeed(speed);
            auto stagnationFlux = [&](double noseRadius) {
                return env.suttonGraves * std::sqrt(env.density / std::max(noseRadius, 0.25)) * hot * hot * hot;
            };
            const double shape = 0.4 + 0.6 * std::min(1.0, flow[i].cdFrontal);
            // The open part takes its own stagnation flux; the part in a wake takes a
            // share of the flux on the body that makes the wake.
            const double flux = stagnationFlux(def.MaxRadius()) * flow[i].exposed +
                                stagnationFlux(std::max(flow[i].wakeRadius, def.MaxRadius())) * kShieldedHeating * (1.0 - flow[i].exposed);
            h.input = flux * flow[i].frontal * shape;
            if (flow[i].frontal > 0.0) {
                result.peakHeatFlux = std::max(result.peakHeatFlux, flux * shape);
            }
        }
    }
    const int steps = std::max(1, static_cast<int>(std::ceil(dt / kThermalStep)));
    const double h = dt / steps;
    std::vector<double> interiorFlow(count);
    for (int step = 0; step < steps; ++step) {
        std::fill(interiorFlow.begin(), interiorFlow.end(), 0.0);
        for (int i = 0; i < count; ++i) {
            const int parent = parts[i].parent;
            if (parent >= 0) {
                const double flowW = kJointConductance * (parts[parent].temperature - parts[i].temperature);
                interiorFlow[i] += flowW;
                interiorFlow[parent] -= flowW;
            }
        }
        for (int i = 0; i < count; ++i) {
            CraftPart& part = parts[i];
            const PartDefinition& def = model.Definition(i);
            const PartHeat& ph = heat[i];
            const double ts = part.skinTemperature;
            const double radiated = def.emissivity * kStefanBoltzmann * ph.skinArea * (ts * ts * ts * ts - sink4);
            const double inward = kSkinToInterior * ph.skinArea * (ts - part.temperature);
            double ablated = 0.0;
            double& ablator = part.resources[static_cast<int>(Resource::Ablator)];
            if (def.heatShield && ablator > 0.0 && ts > def.heatShield->ablationStart) {
                ablated = def.heatShield->ablationConductance * ph.skinArea * (ts - def.heatShield->ablationStart);
                double mass = ablated * h / def.heatShield->heatOfAblation;
                if (mass > ablator) {
                    ablated *= ablator / mass;
                    mass = ablator;
                }
                ablator -= mass;
                result.ablatorUsed += mass;
            }
            part.skinTemperature = std::max(3.0, ts + (ph.input - radiated - inward - ablated) * h / ph.skinCapacity);
            part.temperature = std::max(3.0, part.temperature + (inward + interiorFlow[i]) * h / ph.interiorCapacity);
        }
    }
    for (int i = 0; i < count; ++i) {
        const CraftPart& part = parts[i];
        const double limit = model.Definition(i).maxTemperature;
        const double fraction = std::max(part.skinTemperature, part.temperature) / limit;
        if (fraction > result.hottestFraction) {
            result.hottestFraction = fraction;
            result.hottestPart = i;
        }
        if (fraction > 1.0) {
            result.destroyed.push_back(i);
        }
    }
    return result;
}

}  // namespace vessel
