#include "TestFramework.h"

#include "Astro/Atmosphere.h"
#include "Astro/Constants.h"
#include "Astro/SolarSystem.h"
#include "Vessel/Aerothermal.h"
#include "Vessel/Craft.h"
#include "Vessel/VesselModel.h"

#include <cmath>
#include <cstdio>

using namespace vessel;

namespace {

// Capsule parts with the same figures as Data/Parts/core_parts.json.
PartCatalog CapsuleCatalog() {
    PartCatalog catalog;

    PartDefinition pod;
    pod.id = "pod";
    pod.name = "Pod";
    pod.dryMass = 3000.0;
    pod.profile = {{-1.0, 1.85}, {-0.85, 1.85}, {0.9, 0.75}, {1.1, 0.35}, {1.2, 0.0}};
    pod.nodes = {{"bottom", {0.0, 0.0, -1.0}, {0.0, 0.0, -1.0}, 3.7}, {"top", {0.0, 0.0, 1.1}, {0.0, 0.0, 1.0}, 0.7}};
    pod.command = CommandModule{60000.0};
    pod.maxTemperature = 1600.0;
    pod.crashTolerance = 14.0;
    catalog.Add(pod);

    PartDefinition shield;
    shield.id = "shield";
    shield.name = "Heat shield";
    shield.dryMass = 600.0;
    shield.profile = {{-0.2, 1.85}, {0.2, 1.85}};
    shield.nodes = {{"top", {0.0, 0.0, 0.2}, {0.0, 0.0, 1.0}, 3.7}, {"bottom", {0.0, 0.0, -0.2}, {0.0, 0.0, -1.0}, 3.7}};
    TankModule ablator;
    ablator.capacity[static_cast<int>(Resource::Ablator)] = 400.0;
    shield.tank = ablator;
    shield.heatShield = HeatShieldModule{};
    shield.maxTemperature = 3300.0;
    shield.skinMassPerArea = 25.0;
    shield.emissivity = 0.9;
    catalog.Add(shield);

    PartDefinition chute;
    chute.id = "chute";
    chute.name = "Parachute";
    chute.dryMass = 150.0;
    chute.profile = {{0.0, 0.35}, {0.35, 0.3}, {0.5, 0.1}};
    chute.nodes = {{"bottom", {0.0, 0.0, 0.0}, {0.0, 0.0, -1.0}, 0.7}};
    ParachuteModule module;
    module.diameter = 35.0;
    module.deployAltitude = 3000.0;
    module.maxDeploySpeed = 300.0;
    module.deployTime = 5.0;
    chute.parachute = module;
    catalog.Add(chute);

    PartDefinition tank;
    tank.id = "tank";
    tank.name = "Tank";
    tank.dryMass = 4500.0;
    tank.profile = {{-5.0, 1.85}, {5.0, 1.85}};
    tank.nodes = {{"top", {0.0, 0.0, 5.0}, {0.0, 0.0, 1.0}, 3.7}, {"bottom", {0.0, 0.0, -5.0}, {0.0, 0.0, -1.0}, 3.7}};
    catalog.Add(tank);

    PartDefinition cone;
    cone.id = "cone";
    cone.name = "Cone";
    cone.dryMass = 100.0;
    cone.profile = {{-1.5, 1.0}, {1.5, 0.0}};
    cone.nodes = {{"bottom", {0.0, 0.0, -1.5}, {0.0, 0.0, -1.0}, 2.0}};
    catalog.Add(cone);
    return catalog;
}

Craft Capsule(const PartCatalog& catalog, bool bShield) {
    Craft craft;
    craft.name = "Capsule";
    CraftPart pod;
    pod.definition = "pod";
    craft.parts.push_back(pod);
    CraftPart chute;
    chute.definition = "chute";
    chute.parent = 0;
    chute.parentNode = "top";
    chute.node = "bottom";
    chute.stage = 0;
    craft.parts.push_back(chute);
    if (bShield) {
        CraftPart shield;
        shield.definition = "shield";
        shield.parent = 0;
        shield.parentNode = "bottom";
        shield.node = "top";
        craft.parts.push_back(shield);
    }
    for (size_t i = 0; i < craft.parts.size(); ++i) {
        craft.parts[i].id = static_cast<int>(i);
    }
    std::string error;
    ResolveAttachments(craft, catalog, &error);
    FillTanks(craft, catalog);
    return craft;
}

struct ReentryResult {
    bool podDestroyed = false;
    double destroyedAltitude = 0.0;
    double peakG = 0.0;
    double peakPodTemperature = 0.0;
    double peakShieldTemperature = 0.0;
    double ablatorUsed = 0.0;
    double finalSpeed = 0.0;
    double peakDynamicPressure = 0.0;
};

// Planar point-mass reentry over a non-rotating Earth, bottom (heat shield) first.
ReentryResult Reentry(const PartCatalog& catalog, bool bShield, double speed, double flightPathDeg) {
    VesselModel model(catalog, Capsule(catalog, bShield));
    const std::vector<DragCube> cubes = ComputeVesselDragCubes(model);
    const astro::BodyInfo& earth = astro::GetBody(astro::BodyId::Earth);
    double r = earth.meanRadius + 120e3 * astro::kAirScale;
    double x = 0.0;  // downrange angle not needed; track radial and horizontal speed
    const double gamma = flightPathDeg * astro::kDegToRad;
    double vr = speed * std::sin(gamma);
    double vt = speed * std::cos(gamma);
    ReentryResult out;
    const double dt = 0.05;
    for (int step = 0; step < 200000 && r > earth.meanRadius; ++step) {
        const double altitude = r - earth.meanRadius;
        const astro::AtmosphereSample air = astro::SampleAtmosphere(earth, altitude);
        const double v = std::sqrt(vr * vr + vt * vt);
        AeroEnvironment env;
        env.airVelocity = {0.0, 0.0, -v};  // moving bottom first
        env.density = air.density;
        env.speedOfSound = air.speedOfSound;
        env.ambientTemperature = air.temperature;
        env.altitude = altitude;
        const AeroResult aero = UpdateAerothermal(model, cubes, env, dt);
        double drag = 0.0;
        for (const AppliedForce& f : aero.forces) {
            drag += f.force.z;  // the motion is along -z, so drag points along +z
        }
        const double mass = model.ComputeMassProperties().mass;
        const double a = drag / mass;
        out.peakG = std::max(out.peakG, a / astro::kG0);
        out.peakDynamicPressure = std::max(out.peakDynamicPressure, aero.dynamicPressure);
        out.ablatorUsed += aero.ablatorUsed;
        const CraftPart& podPart = model.GetCraft().parts[0];
        out.peakPodTemperature = std::max(out.peakPodTemperature, podPart.skinTemperature);
        if (bShield) {
            out.peakShieldTemperature = std::max(out.peakShieldTemperature, model.GetCraft().parts[2].skinTemperature);
        }
        for (const int destroyed : aero.destroyed) {
            if (destroyed == 0 && !out.podDestroyed) {
                out.podDestroyed = true;
                out.destroyedAltitude = altitude;
            }
        }
        if (out.podDestroyed) {
            break;
        }
        if (altitude < 12000.0 && model.NextStage() >= 0) {
            model.ActivateNextStage();  // arm the parachute
        }
        // Integrate (gravity + drag along -velocity), polar coordinates.
        const double g = earth.mu / (r * r);
        const double ar = -g + vt * vt / r - a * vr / std::max(v, 1e-9);
        const double at = -vr * vt / r - a * vt / std::max(v, 1e-9);
        vr += ar * dt;
        vt += at * dt;
        r += vr * dt;
        x += vt / r * dt;
        out.finalSpeed = std::sqrt(vr * vr + vt * vt);
    }
    return out;
}

}  // namespace

ASTRO_TEST("Aero/drag cube of a cylinder and a cone") {
    const PartCatalog catalog = CapsuleCatalog();
    const DragCube tank = ComputeDragCube(*catalog.Find("tank"));
    ASTRO_CHECK_NEAR(tank.area[kPosX], 2.0 * 1.85 * 10.0, 1e-9);
    ASTRO_CHECK_NEAR(tank.area[kPosZ], astro::kPi * 1.85 * 1.85, 1e-9);
    ASTRO_CHECK_NEAR(tank.cd[kPosZ], 1.0, 1e-12);
    ASTRO_CHECK_NEAR(tank.cd[kNegZ], 1.0, 1e-12);
    ASTRO_CHECK_NEAR(tank.axialFriction, 0.003 * 2.0 * astro::kPi * 1.85 * 10.0, 1e-9);  // side skin only

    // Cone, base radius 1, height 3: Newtonian Cd = sin^2 of the surface angle = 1/10.
    const DragCube cone = ComputeDragCube(*catalog.Find("cone"));
    ASTRO_CHECK_NEAR(cone.area[kPosZ], astro::kPi, 1e-9);
    ASTRO_CHECK_NEAR(cone.cd[kPosZ], 0.1, 1e-9);
    ASTRO_CHECK_NEAR(cone.cd[kNegZ], 1.0, 1e-9);  // flat base

    // Nose first is far slipperier than base first.
    ASTRO_CHECK(DragArea(cone, {0.0, 0.0, 1.0}) < 0.2 * DragArea(cone, {0.0, 0.0, -1.0}));
}

ASTRO_TEST("Aero/stacked parts cover each other's end faces") {
    const PartCatalog catalog = CapsuleCatalog();
    Craft craft;
    CraftPart a;
    a.definition = "tank";
    craft.parts.push_back(a);
    CraftPart b;
    b.definition = "tank";
    b.parent = 0;
    b.parentNode = "bottom";
    b.node = "top";
    craft.parts.push_back(b);
    std::string error;
    ResolveAttachments(craft, catalog, &error);
    const VesselModel model(catalog, craft);
    const std::vector<DragCube> cubes = ComputeVesselDragCubes(model);
    ASTRO_CHECK_NEAR(cubes[0].area[kNegZ], 0.0, 1e-9);  // upper tank's bottom
    ASTRO_CHECK_NEAR(cubes[1].area[kPosZ], 0.0, 1e-9);  // lower tank's top
    ASTRO_CHECK_NEAR(cubes[0].area[kPosZ], astro::kPi * 1.85 * 1.85, 1e-9);
    ASTRO_CHECK_NEAR(cubes[1].area[kNegZ], astro::kPi * 1.85 * 1.85, 1e-9);
}

ASTRO_TEST("Aero/Mach factor and circle overlap") {
    ASTRO_CHECK_NEAR(MachDragFactor(0.5), 1.0, 1e-12);
    ASTRO_CHECK_NEAR(MachDragFactor(1.1), 1.6, 1e-9);
    ASTRO_CHECK(MachDragFactor(25.0) > 1.19 && MachDragFactor(25.0) < 1.25);
    ASTRO_CHECK_NEAR(CircleOverlap(1.0, 1.0, 0.0), astro::kPi, 1e-12);
    ASTRO_CHECK_NEAR(CircleOverlap(1.0, 1.0, 2.5), 0.0, 1e-12);
    ASTRO_CHECK_NEAR(CircleOverlap(1.0, 1.0, 1.0), 2.0 * astro::kPi / 3.0 - std::sqrt(3.0) / 2.0, 1e-12);
    ASTRO_CHECK_NEAR(CircleOverlap(2.0, 0.5, 1.0), astro::kPi * 0.25, 1e-12);  // small one inside
}

ASTRO_TEST("Aero/drag force is q * CdA * Mach factor against the motion") {
    const PartCatalog catalog = CapsuleCatalog();
    VesselModel model(catalog, Capsule(catalog, true));
    const std::vector<DragCube> cubes = ComputeVesselDragCubes(model);
    AeroEnvironment env;
    env.airVelocity = {0.0, 0.0, -200.0};
    env.density = 1.0;
    env.speedOfSound = 340.0;
    env.ambientTemperature = 288.0;
    env.altitude = 10000.0;
    const AeroResult aero = UpdateAerothermal(model, cubes, env, 0.02);
    astro::Vec3d total;
    for (const AppliedForce& f : aero.forces) {
        total += f.force;
    }
    double cdA = 0.0;
    for (int i = 0; i < model.PartCount(); ++i) {
        cdA += DragArea(cubes[i], model.GetCraft().parts[i].rotation.Conjugate().Rotate({0.0, 0.0, -1.0}));
    }
    ASTRO_CHECK_NEAR(aero.dynamicPressure, 0.5 * 200.0 * 200.0, 1e-9);
    ASTRO_CHECK_NEAR(total.z, aero.dynamicPressure * cdA * MachDragFactor(200.0 / 340.0), 1e-6);
    ASTRO_CHECK_NEAR(total.x, 0.0, 1e-9);
    // Blunt end first: the heat shield's flat face dominates (Cd ~ 1 on 10.75 m^2).
    ASTRO_CHECK(cdA > 10.0 && cdA < 12.5);
}

ASTRO_TEST("Aero/LEO reentry: the heat shield saves the capsule, without it the capsule burns up") {
    const PartCatalog catalog = CapsuleCatalog();
    const ReentryResult shielded = Reentry(catalog, true, 3415.0, -2.2);
    std::printf("LEO with shield: peak %.1f g, q %.1f kPa, pod %.0f K, shield %.0f K, ablator %.1f kg, final %.1f m/s\n", shielded.peakG,
                shielded.peakDynamicPressure / 1000.0, shielded.peakPodTemperature, shielded.peakShieldTemperature, shielded.ablatorUsed,
                shielded.finalSpeed);
    ASTRO_CHECK(!shielded.podDestroyed);
    ASTRO_CHECK(shielded.ablatorUsed > 1.0 && shielded.ablatorUsed < 400.0);
    ASTRO_CHECK(shielded.peakG > 3.0 && shielded.peakG < 12.0);
    ASTRO_CHECK(shielded.finalSpeed < 12.0);  // under the parachute at sea level

    const ReentryResult bare = Reentry(catalog, false, 3415.0, -2.2);
    std::printf("LEO without shield: destroyed %d at %.1f km, pod peak %.0f K\n", bare.podDestroyed ? 1 : 0, bare.destroyedAltitude / 1000.0,
                bare.peakPodTemperature);
    ASTRO_CHECK(bare.podDestroyed);
    ASTRO_CHECK(bare.destroyedAltitude > 26e3 && bare.destroyedAltitude < 60e3);
}

ASTRO_TEST("Aero/lunar return at 4.9 km/s: survives with the shield, burns up without") {
    const PartCatalog catalog = CapsuleCatalog();
    const ReentryResult shielded = Reentry(catalog, true, 4840.0, -10.5);
    std::printf("Lunar return with shield: peak %.1f g, pod %.0f K, shield %.0f K, ablator %.1f kg, final %.1f m/s\n", shielded.peakG,
                shielded.peakPodTemperature, shielded.peakShieldTemperature, shielded.ablatorUsed, shielded.finalSpeed);
    ASTRO_CHECK(!shielded.podDestroyed);
    ASTRO_CHECK(shielded.ablatorUsed > shielded.ablatorUsed * 0.0 + 5.0);
    ASTRO_CHECK(shielded.peakShieldTemperature < 3300.0);

    const ReentryResult bare = Reentry(catalog, false, 4840.0, -10.5);
    std::printf("Lunar return without shield: destroyed %d at %.1f km\n", bare.podDestroyed ? 1 : 0, bare.destroyedAltitude / 1000.0);
    ASTRO_CHECK(bare.podDestroyed);
}

ASTRO_TEST("Aero/parts removed from the middle split the craft") {
    const PartCatalog catalog = CapsuleCatalog();
    VesselModel model(catalog, Capsule(catalog, true));
    ASTRO_CHECK(model.PartCount() == 3);
    // Removing the pod (root) frees the chute and the shield as two pieces.
    const std::vector<Craft> pieces = model.RemovePart(0);
    ASTRO_CHECK(model.PartCount() == 0);
    ASTRO_CHECK(pieces.size() == 2);
    VesselModel second(catalog, Capsule(catalog, true));
    const std::vector<Craft> none = second.RemovePart(1);  // the chute has no children
    ASTRO_CHECK(none.empty());
    ASTRO_CHECK(second.PartCount() == 2);
    ASTRO_CHECK(second.GetCraft().parts[1].definition == "shield" && second.GetCraft().parts[1].parent == 0);
}

ASTRO_TEST("Aero/a capsule tilted off its heat shield is pushed back") {
    const PartCatalog catalog = CapsuleCatalog();
    VesselModel model(catalog, Capsule(catalog, true));
    const std::vector<DragCube> cubes = ComputeVesselDragCubes(model);
    const astro::Vec3d com = model.ComputeMassProperties().centerOfMass;
    for (const double degrees : {5.0, 20.0, 45.0}) {
        const double a = degrees * astro::kDegToRad;
        AeroEnvironment env;
        env.airVelocity = astro::Vec3d(std::sin(a), 0.0, -std::cos(a)) * 2000.0;  // bottom first, tilted
        env.density = 0.01;
        env.speedOfSound = 300.0;
        env.ambientTemperature = 250.0;
        env.altitude = 40000.0;
        const AeroResult aero = UpdateAerothermal(model, cubes, env, 0.02);
        astro::Vec3d torque;
        astro::Vec3d total;
        for (const AppliedForce& f : aero.forces) {
            torque += astro::Cross(f.point - com, f.force);
            total += f.force;
        }
        // Turning the -z axis towards the motion is a rotation about -y.
        ASTRO_CHECK(torque.y < 0.0);
        // Still mostly drag, with some lift sideways.
        ASTRO_CHECK(astro::Dot(total, env.airVelocity) < 0.0);
    }
}

ASTRO_TEST("Aero/a Mars entry behind a 9 m aeroshell slows to parachute speed") {
    // The MarsLander's entry stack: 9 m shield, then 8 t of lander under the pod.
    PartCatalog catalog = CapsuleCatalog();
    PartDefinition wide;
    wide.id = "shield9";
    wide.name = "9 m shield";
    wide.dryMass = 1800.0;
    wide.profile = {{-0.25, 4.5}, {0.25, 4.5}};
    wide.nodes = {{"top", {0.0, 0.0, 0.25}, {0.0, 0.0, 1.0}, 3.7}, {"bottom", {0.0, 0.0, -0.25}, {0.0, 0.0, -1.0}, 3.7}};
    TankModule ablator;
    ablator.capacity[static_cast<int>(Resource::Ablator)] = 700.0;
    wide.tank = ablator;
    wide.heatShield = HeatShieldModule{};
    wide.maxTemperature = 3300.0;
    wide.skinMassPerArea = 25.0;
    catalog.Add(wide);
    PartDefinition lander;
    lander.id = "lander";
    lander.name = "Lander";
    lander.dryMass = 8300.0;  // tank, propellant, engine, legs, decoupler, parachute
    lander.profile = {{-1.5, 1.5}, {1.5, 1.5}};
    lander.nodes = {{"top", {0.0, 0.0, 1.5}, {0.0, 0.0, 1.0}, 3.0}, {"bottom", {0.0, 0.0, -1.5}, {0.0, 0.0, -1.0}, 3.0}};
    catalog.Add(lander);
    Craft craft;
    craft.name = "MarsEntry";
    CraftPart pod;
    pod.definition = "pod";
    craft.parts.push_back(pod);
    CraftPart body;
    body.definition = "lander";
    body.parent = 0;
    body.parentNode = "bottom";
    body.node = "top";
    craft.parts.push_back(body);
    CraftPart shield;
    shield.definition = "shield9";
    shield.parent = 1;
    shield.parentNode = "bottom";
    shield.node = "top";
    craft.parts.push_back(shield);
    for (size_t i = 0; i < craft.parts.size(); ++i) {
        craft.parts[i].id = static_cast<int>(i);
    }
    std::string error;
    ResolveAttachments(craft, catalog, &error);
    FillTanks(craft, catalog);
    VesselModel model(catalog, craft);
    const std::vector<DragCube> cubes = ComputeVesselDragCubes(model);
    const astro::BodyInfo& mars = astro::GetBody(astro::BodyId::Mars);
    const double ground = -3700.0;  // northern plains
    double r = mars.meanRadius + 125e3 * astro::kAirScale;
    const double gamma = -19.0 * astro::kDegToRad;
    const double speed = 2500.0;
    double vr = speed * std::sin(gamma), vt = speed * std::cos(gamma);
    double speedAt12 = 0.0, speedAt8 = 0.0, peakG = 0.0, peakShield = 0.0;
    const double dt = 0.05;
    for (int step = 0; step < 400000 && r > mars.meanRadius + ground; ++step) {
        const double altitude = r - mars.meanRadius;
        const astro::AtmosphereSample air = astro::SampleAtmosphere(mars, altitude);
        const double v = std::sqrt(vr * vr + vt * vt);
        AeroEnvironment env;
        env.airVelocity = {0.0, 0.0, -v};
        env.density = air.density;
        env.speedOfSound = air.speedOfSound > 0.0 ? air.speedOfSound : 240.0;
        env.ambientTemperature = air.temperature;
        env.altitude = altitude - ground;
        env.suttonGraves = astro::SuttonGravesConstant(mars);
        const AeroResult aero = UpdateAerothermal(model, cubes, env, dt);
        double drag = 0.0;
        for (const AppliedForce& f : aero.forces) {
            drag += f.force.z;
        }
        const double a = drag / model.ComputeMassProperties().mass;
        peakG = std::max(peakG, a / astro::kG0);
        peakShield = std::max(peakShield, model.GetCraft().parts[2].skinTemperature);
        const double height = altitude - ground;
        if (speedAt12 == 0.0 && height < 12000.0) speedAt12 = v;
        if (speedAt8 == 0.0 && height < 8000.0) speedAt8 = v;
        const double g = mars.mu / (r * r);
        const double ar = -g + vt * vt / r - a * vr / std::max(v, 1e-9);
        const double at = -vr * vt / r - a * vt / std::max(v, 1e-9);
        vr += ar * dt;
        vt += at * dt;
        r += vr * dt;
    }
    std::printf("Mars entry: %.0f m/s at 12 km above the ground, %.0f m/s at 8 km, %.0f m/s at the ground; peak %.1f g, shield %.0f K\n", speedAt12,
                speedAt8, std::sqrt(vr * vr + vt * vt), peakG, peakShield);
    ASTRO_CHECK(speedAt8 < 600.0);   // inside the supersonic parachute's envelope by then
    ASTRO_CHECK(peakG > 1.2 && peakG < 20.0);
}
