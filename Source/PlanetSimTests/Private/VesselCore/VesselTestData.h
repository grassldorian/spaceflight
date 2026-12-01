// Shared parts and crafts for the VesselCore tests.
#pragma once

#include "Vessel/Craft.h"
#include "Vessel/PartDefinition.h"

namespace vesseltest {

using namespace vessel;

inline constexpr double kLoxFraction = 2.56 / 3.56;  // O/F 2.56 kerolox
inline constexpr double kRp1Fraction = 1.0 / 3.56;

inline std::vector<ProfilePoint> Cylinder(double radius, double height) {
    return {{-0.5 * height, radius}, {0.5 * height, radius}};
}

inline std::vector<AttachNode> StackNodes(double height, double size) {
    return {{"top", {0.0, 0.0, 0.5 * height}, {0.0, 0.0, 1.0}, size}, {"bottom", {0.0, 0.0, -0.5 * height}, {0.0, 0.0, -1.0}, size}};
}

inline PartCatalog TestCatalog() {
    PartCatalog catalog;

    PartDefinition pod;
    pod.id = "pod";
    pod.name = "Pod";
    pod.dryMass = 2000.0;
    pod.profile = {{-1.0, 1.85}, {1.0, 0.6}};
    pod.nodes = {{"bottom", {0.0, 0.0, -1.0}, {0.0, 0.0, -1.0}, 3.7}};
    pod.command = CommandModule{20000.0};
    catalog.Add(pod);

    auto tank = [&](const char* id, double height, double propellant, double dry) {
        PartDefinition t;
        t.id = id;
        t.name = id;
        t.dryMass = dry;
        t.profile = Cylinder(1.85, height);
        t.nodes = StackNodes(height, 3.7);
        TankModule m;
        m.capacity[static_cast<int>(Resource::LOX)] = propellant * kLoxFraction;
        m.capacity[static_cast<int>(Resource::RP1)] = propellant * kRp1Fraction;
        t.tank = m;
        return t;
    };
    catalog.Add(tank("tank_upper", 12.0, 30000.0, 2500.0));
    catalog.Add(tank("tank_lower", 40.0, 220000.0, 14000.0));

    auto engine = [&](const char* id, double thrust, double ispVac, double ispSl, double dry) {
        PartDefinition e;
        e.id = id;
        e.name = id;
        e.dryMass = dry;
        e.profile = {{-1.5, 1.2}, {1.5, 0.8}};
        e.nodes = StackNodes(3.0, 3.7);
        EngineModule m;
        m.thrustVacuum = thrust;
        m.ispVacuum = ispVac;
        m.ispSeaLevel = ispSl;
        m.propellants = {{Resource::LOX, kLoxFraction}, {Resource::RP1, kRp1Fraction}};
        m.minThrottle = 0.4;
        m.gimbalDeg = 5.0;
        m.thrustPoint = {0.0, 0.0, -1.5};
        e.engine = m;
        return e;
    };
    catalog.Add(engine("engine_vac", 980000.0, 348.0, 210.0, 550.0));
    catalog.Add(engine("engine_cluster", 8280000.0, 311.0, 282.0, 4500.0));

    PartDefinition decoupler;
    decoupler.id = "decoupler";
    decoupler.name = "Decoupler";
    decoupler.dryMass = 400.0;
    decoupler.profile = Cylinder(1.85, 0.4);
    decoupler.nodes = StackNodes(0.4, 3.7);
    decoupler.decoupler = DecouplerModule{"top", 20000.0};
    catalog.Add(decoupler);

    PartDefinition solid;
    solid.id = "solid";
    solid.name = "Solid booster";
    solid.dryMass = 300.0;
    solid.profile = Cylinder(0.3, 3.0);
    solid.nodes = StackNodes(3.0, 0.6);
    solid.nodes.push_back({"srf", {-0.3, 0.0, 0.0}, {-1.0, 0.0, 0.0}, 0.6});
    TankModule solidTank;
    solidTank.capacity[static_cast<int>(Resource::SolidFuel)] = 1000.0;
    solid.tank = solidTank;
    EngineModule solidMotor;
    solidMotor.thrustVacuum = 50000.0;
    solidMotor.ispVacuum = 250.0;
    solidMotor.ispSeaLevel = 220.0;
    solidMotor.propellants = {{Resource::SolidFuel, 1.0}};
    solidMotor.throttleable = false;
    solidMotor.thrustPoint = {0.0, 0.0, -1.5};
    solid.engine = solidMotor;
    catalog.Add(solid);

    PartDefinition radial;
    radial.id = "radial_decoupler";
    radial.name = "Radial decoupler";
    radial.dryMass = 50.0;
    radial.profile = Cylinder(0.15, 0.8);
    radial.nodes = {{"srf", {-0.15, 0.0, 0.0}, {-1.0, 0.0, 0.0}, 0.3}};
    radial.decoupler = DecouplerModule{"srf", 2000.0};
    catalog.Add(radial);

    PartDefinition procTank;
    procTank.id = "proc_tank";
    procTank.name = "Procedural tank";
    procTank.profile = Cylinder(1.0, 2.0);
    procTank.nodes = StackNodes(2.0, 2.0);
    ProceduralShape shape;
    shape.kind = ProceduralKind::Tank;
    shape.defaultDiameter = 2.0;
    shape.defaultLength = 4.0;
    shape.mixture[static_cast<int>(Resource::LOX)] = 2.56;
    shape.mixture[static_cast<int>(Resource::RP1)] = 1.0;
    shape.fillFraction = 1.0;
    shape.dryMassPerVolume = 50.0;
    procTank.procedural = shape;
    procTank.tank = TankModule{};
    catalog.Add(procTank);

    PartDefinition nose;
    nose.id = "proc_nose";
    nose.name = "Procedural nose cone";
    nose.profile = Cylinder(1.0, 2.0);
    ProceduralShape noseShape;
    noseShape.kind = ProceduralKind::NoseCone;
    noseShape.defaultDiameter = 3.7;
    noseShape.defaultLength = 6.0;
    noseShape.dryMassPerArea = 10.0;
    nose.procedural = noseShape;
    catalog.Add(nose);
    return catalog;
}

// pod -> upper tank -> upper engine -> decoupler -> lower tank -> lower engine
inline Craft TwoStageCraft(const PartCatalog& catalog) {
    Craft craft;
    craft.name = "Two Stage";
    craft.parts.push_back({"pod"});
    auto add = [&](const char* def, int parent, const char* parentNode, const char* node, int stage) {
        CraftPart part;
        part.definition = def;
        part.parent = parent;
        part.parentNode = parentNode;
        part.node = node;
        part.stage = stage;
        craft.parts.push_back(part);
    };
    add("tank_upper", 0, "bottom", "top", -1);
    add("engine_vac", 1, "bottom", "top", 1);
    add("decoupler", 2, "bottom", "top", 1);
    add("tank_lower", 3, "bottom", "top", -1);
    add("engine_cluster", 4, "bottom", "top", 0);
    for (size_t i = 0; i < craft.parts.size(); ++i) {
        craft.parts[i].id = static_cast<int>(i);
    }
    std::string error;
    ResolveAttachments(craft, catalog, &error);
    FillTanks(craft, catalog);
    return craft;
}

inline Craft SinglePart(const char* definition) {
    Craft craft;
    CraftPart part;
    part.definition = definition;
    craft.parts.push_back(part);
    return craft;
}

}  // namespace vesseltest
