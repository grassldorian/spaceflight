#include "TestFramework.h"

#include "Astro/Constants.h"
#include "Astro/Rocketry.h"
#include "Vessel/Craft.h"
#include "Vessel/VesselModel.h"

#include <cmath>

using namespace vessel;

#include "VesselTestData.h"

using namespace vesseltest;

ASTRO_TEST("Vessel/attach nodes stack parts end to end") {
    const PartCatalog catalog = TestCatalog();
    const Craft craft = TwoStageCraft(catalog);
    ASTRO_CHECK_NEAR(craft.parts[0].position.z, 0.0, 1e-12);
    ASTRO_CHECK_NEAR(craft.parts[1].position.z, -1.0 - 6.0, 1e-12);           // pod bottom -1, tank half height 6
    ASTRO_CHECK_NEAR(craft.parts[2].position.z, -13.0 - 1.5, 1e-12);          // tank bottom -13
    ASTRO_CHECK_NEAR(craft.parts[3].position.z, -16.0 - 0.2, 1e-12);
    ASTRO_CHECK_NEAR(craft.parts[4].position.z, -16.4 - 20.0, 1e-12);
    ASTRO_CHECK_NEAR(craft.parts[5].position.z, -56.4 - 1.5, 1e-12);
    const VesselModel model(catalog, craft);
    ASTRO_CHECK_NEAR(model.MinZ(), -59.4, 1e-9);
    ASTRO_CHECK_NEAR(model.MaxZ(), 1.0, 1e-9);

    std::string error;
    Craft broken = craft;
    broken.parts[2].parentNode = "nope";
    ASTRO_CHECK(!ResolveAttachments(broken, catalog, &error));
    ASTRO_CHECK(error.find("nope") != std::string::npos);
}

ASTRO_TEST("Vessel/mass properties: total, centre of mass and inertia") {
    const PartCatalog catalog = TestCatalog();
    const VesselModel model(catalog, TwoStageCraft(catalog));
    const MassProperties props = model.ComputeMassProperties();
    const double expectedMass = 2000 + 2500 + 30000 + 550 + 400 + 14000 + 220000 + 4500;
    ASTRO_CHECK_NEAR(props.mass, expectedMass, 1e-6);
    ASTRO_CHECK(props.centerOfMass.z < -30.0 && props.centerOfMass.z > -45.0);  // dominated by the full lower tank
    ASTRO_CHECK_NEAR(props.centerOfMass.x, 0.0, 1e-9);
    // Axially symmetric: the long axis (z) has the smallest moment, the two lateral ones are equal.
    ASTRO_CHECK_NEAR(props.inertia.m[0][1], 0.0, 1e-6);
    ASTRO_CHECK_REL(props.inertia.m[0][0], props.inertia.m[1][1], 1e-12);
    ASTRO_CHECK(props.inertia.m[2][2] < props.inertia.m[0][0] / 50.0);
}

ASTRO_TEST("Vessel/eigen-decomposition recovers principal axes") {
    const astro::Mat3d rotation = astro::Quatd::FromAxisAngle({0.3, -0.4, 0.86}, 0.7).ToMatrix();
    astro::Mat3d diagonal;
    diagonal.m[0][0] = 5.0;
    diagonal.m[1][1] = 2.0;
    diagonal.m[2][2] = 9.0;
    const astro::Mat3d tensor = rotation * diagonal * rotation.Transposed();
    astro::Vec3d values;
    astro::Mat3d vectors;
    SymmetricEigen(tensor, values, vectors);
    double sum = values.x + values.y + values.z;
    ASTRO_CHECK_NEAR(sum, 16.0, 1e-9);
    // V^T T V must be diagonal, and V a proper rotation.
    const astro::Mat3d check = vectors.Transposed() * tensor * vectors;
    ASTRO_CHECK_NEAR(check.m[0][1], 0.0, 1e-9);
    ASTRO_CHECK_NEAR(check.m[0][2], 0.0, 1e-9);
    ASTRO_CHECK_NEAR(check.m[1][2], 0.0, 1e-9);
    ASTRO_CHECK_NEAR(astro::Dot(astro::Cross(vectors.Column(0), vectors.Column(1)), vectors.Column(2)), 1.0, 1e-9);
}

ASTRO_TEST("Vessel/staging ignites engines then decouples the lower stage") {
    const PartCatalog catalog = TestCatalog();
    VesselModel model(catalog, TwoStageCraft(catalog));
    ASTRO_CHECK(model.NextStage() == 0);
    StageEvents first = model.ActivateNextStage();
    ASTRO_CHECK(first.stage == 0 && first.ignited.size() == 1 && first.decoupled.empty());
    ASTRO_CHECK(model.NextStage() == 1);

    StageEvents second = model.ActivateNextStage();
    ASTRO_CHECK(second.stage == 1 && second.ignited.size() == 1 && second.decoupled.size() == 1);
    const std::vector<Craft> pieces = model.Decouple(second.decoupled[0]);
    ASTRO_CHECK(pieces.size() == 1);
    ASTRO_CHECK(model.PartCount() == 3);  // pod, upper tank, upper engine
    if (!pieces.empty()) {
        const Craft& lower = pieces[0];
        ASTRO_CHECK(lower.parts.size() == 3);  // decoupler, lower tank, lower engine
        ASTRO_CHECK(lower.parts[0].definition == "decoupler" && lower.parts[0].parent == -1);
        ASTRO_CHECK(lower.parts[2].definition == "engine_cluster" && lower.parts[2].parent == 1);
        ASTRO_CHECK_NEAR(lower.parts[2].position.z, -57.9, 1e-9);  // positions are kept
        ASTRO_CHECK(lower.parts[2].activated);                     // the lower engine is still lit
    }
    ASTRO_CHECK(model.NextStage() == -1);
}

ASTRO_TEST("Vessel/legs are drawn in on top of a rocket and out where the craft stands on them") {
    PartCatalog catalog = TestCatalog();
    PartDefinition leg;
    leg.id = "leg";
    leg.dryMass = 100.0;
    leg.profile = {{-2.0, 0.15}, {1.0, 0.12}};
    leg.leg = LegModule{};
    leg.leg->travel = 0.9;
    leg.leg->moveTime = 2.0;
    catalog.Add(leg);
    Craft rocket = TwoStageCraft(catalog);
    CraftPart foot;
    foot.definition = "leg";
    foot.parent = 0;
    foot.surfaceAttached = true;
    rocket.parts.push_back(foot);  // high up, beside the pod
    StowLegs(rocket, catalog);
    ASTRO_CHECK(!rocket.parts.back().legDown);
    ASTRO_CHECK(rocket.parts.back().legDeploy == 0.0);

    VesselModel model(catalog, rocket);
    model.SetLegs(true);
    model.MoveLegs(1.0);
    ASTRO_CHECK_NEAR(model.GetCraft().parts.back().legDeploy, 0.5, 1e-9);
    model.MoveLegs(5.0);
    ASTRO_CHECK(model.GetCraft().parts.back().legDeploy == 1.0);
    model.SetLegs(false);
    model.MoveLegs(0.5);
    ASTRO_CHECK_NEAR(model.GetCraft().parts.back().legDeploy, 0.75, 1e-9);

    // The pod alone stands on its leg.
    Craft lander;
    lander.parts = {rocket.parts[0], foot};
    lander.parts[1].position = {1.0, 0.0, -2.0};
    StowLegs(lander, catalog);
    ASTRO_CHECK(lander.parts[1].legDown);
    ASTRO_CHECK(lander.parts[1].legDeploy == 1.0);
}

ASTRO_TEST("Vessel/an interstage hides the upper engine and leaves with the lower stage") {
    const PartCatalog catalog = TestCatalog();
    VesselModel model(catalog, TwoStageCraft(catalog));
    const CraftPart& decoupler = model.GetCraft().parts[3];
    ASTRO_CHECK(decoupler.shroudNode == "top");
    ASTRO_CHECK_NEAR(decoupler.shroudLength, 3.0, 1e-9);  // as long as the engine
    ASTRO_CHECK_NEAR(decoupler.shroudRadius, 1.85, 1e-9);
    ASTRO_CHECK_NEAR(decoupler.shroudTopRadius, 1.85, 1e-9);
    for (int i = 0; i < model.PartCount(); ++i) {
        ASTRO_CHECK((model.GetCraft().parts[i].shroudLength > 0.0) == (i == 3));
    }
    model.ActivateNextStage();
    const std::vector<Craft> pieces = model.Decouple(model.ActivateNextStage().decoupled[0]);
    ASTRO_CHECK(pieces.size() == 1);
    for (const CraftPart& part : model.GetCraft().parts) {
        ASTRO_CHECK(part.shroudLength == 0.0);
    }
    if (!pieces.empty()) {
        const VesselModel lower(catalog, pieces[0]);
        ASTRO_CHECK_NEAR(lower.GetCraft().parts[0].shroudLength, 3.0, 1e-9);  // still there, empty now
    }

    // In a design a shroud goes with the engine it was for.
    Craft design = TwoStageCraft(catalog);
    RebuildShrouds(design, catalog);
    ASTRO_CHECK_NEAR(design.parts[3].shroudLength, 3.0, 1e-9);
    design.parts.resize(2);
    design.parts.push_back({"decoupler"});
    design.parts[2].parent = 1;
    design.parts[2].parentNode = "bottom";
    design.parts[2].node = "top";
    design.parts[2].shroudNode = "top";
    design.parts[2].shroudLength = 3.0;
    RebuildShrouds(design, catalog);
    ASTRO_CHECK(design.parts[2].shroudLength == 0.0);

    // None over a heat shield: the engine has to fire past it.
    PartCatalog withShield = catalog;
    PartDefinition shield = *catalog.Find("decoupler");
    shield.id = "shield";
    shield.decoupler.reset();
    shield.heatShield = HeatShieldModule{};
    withShield.Add(shield);
    Craft lander = TwoStageCraft(catalog);
    lander.parts.resize(5);
    lander.parts[4].definition = "shield";
    RebuildShrouds(lander, withShield);
    ASTRO_CHECK(lander.parts[3].shroudLength == 0.0);
}

ASTRO_TEST("Vessel/crossfeed: decouplers block fuel, solids feed only themselves") {
    const PartCatalog catalog = TestCatalog();
    const VesselModel model(catalog, TwoStageCraft(catalog));
    const std::vector<int> upper = model.FuelSources(2, Resource::LOX);
    const std::vector<int> lower = model.FuelSources(5, Resource::LOX);
    ASTRO_CHECK(upper.size() == 1 && upper[0] == 1);
    ASTRO_CHECK(lower.size() == 1 && lower[0] == 4);

    Craft withSolid = TwoStageCraft(catalog);
    CraftPart booster;
    booster.definition = "solid";
    booster.parent = 4;
    booster.parentNode = "top";  // arbitrary node, just to connect it
    booster.node = "top";
    booster.stage = 0;
    withSolid.parts.push_back(booster);
    FillTanks(withSolid, catalog);
    const VesselModel solidModel(catalog, withSolid);
    const std::vector<int> solidSources = solidModel.FuelSources(6, Resource::SolidFuel);
    ASTRO_CHECK(solidSources.size() == 1 && solidSources[0] == 6);
    ASTRO_CHECK(solidModel.FuelSources(5, Resource::SolidFuel).empty());
}

ASTRO_TEST("Vessel/engines burn at the rocket-equation rate and flame out when dry") {
    const PartCatalog catalog = TestCatalog();
    VesselModel model(catalog, TwoStageCraft(catalog));
    model.ActivateNextStage();  // light the lower cluster

    const double massBefore = model.ComputeMassProperties().mass;
    const EngineOutput out = model.UpdateEngines(1.0, 1.0, 0.0, {});
    const double expectedFlow = 8280000.0 / (311.0 * astro::kG0);
    ASTRO_CHECK(out.burningEngines == 1);
    ASTRO_CHECK_REL(out.massFlow, expectedFlow, 1e-12);
    ASTRO_CHECK_REL(out.force.Length(), 8280000.0, 1e-9);  // vacuum thrust
    ASTRO_CHECK_NEAR(out.force.z, out.force.Length(), 1e-6);  // straight up, no gimbal command
    ASTRO_CHECK_REL(massBefore - model.ComputeMassProperties().mass, expectedFlow, 1e-9);
    ASTRO_CHECK_REL(model.ResourceTotal(Resource::LOX) / (model.ResourceTotal(Resource::RP1)), 2.56, 1e-9);

    // Sea level: same mass flow, less thrust.
    const EngineOutput sl = model.UpdateEngines(1.0, 1.0, astro::kStandardAtmosphere, {});
    ASTRO_CHECK_REL(sl.force.Length(), 8280000.0 * 282.0 / 311.0, 1e-9);

    // Minimum throttle: a tiny throttle setting still runs at 40%.
    const EngineOutput low = model.UpdateEngines(1.0, 0.01, 0.0, {});
    ASTRO_CHECK_REL(low.massFlow, expectedFlow * (0.4 + 0.6 * 0.01), 1e-9);

    // Burn until dry: the engine flames out and the upper stage's fuel is untouched.
    for (int i = 0; i < 200 && model.UpdateEngines(1.0, 1.0, 0.0, {}).burningEngines > 0; ++i) {
    }
    ASTRO_CHECK(model.GetCraft().parts[5].flamedOut);
    ASTRO_CHECK_NEAR(model.GetCraft().parts[4].resources[static_cast<int>(Resource::LOX)], 0.0, 1e-6);
    ASTRO_CHECK_NEAR(model.GetCraft().parts[1].resources[static_cast<int>(Resource::LOX)], 30000.0 * kLoxFraction, 1e-6);
}

ASTRO_TEST("Vessel/engines that are starting give and burn a part of it") {
    const PartCatalog catalog = TestCatalog();
    VesselModel model(catalog, TwoStageCraft(catalog));
    model.ActivateNextStage();
    EngineStart start;
    start.liquid = 0.25;
    start.solid = 0.0;
    const EngineOutput out = model.UpdateEngines(0.5, 1.0, 0.0, {}, start);
    ASTRO_CHECK_REL(out.force.Length(), 0.25 * 8280000.0, 1e-9);
    ASTRO_CHECK_REL(out.massFlow, 0.25 * 8280000.0 / (311.0 * astro::kG0), 1e-9);
    EngineModule solid;
    solid.throttleable = false;
    ASTRO_CHECK(start.Of(solid) == 0.0);
    start.liquid = 0.0;
    ASTRO_CHECK(model.UpdateEngines(0.5, 1.0, 0.0, {}, start).burningEngines == 0);
    ASTRO_CHECK(!model.GetCraft().parts[5].flamedOut);
}

ASTRO_TEST("Vessel/gimbal produces torque in the commanded direction") {
    const PartCatalog catalog = TestCatalog();
    VesselModel model(catalog, TwoStageCraft(catalog));
    model.ActivateNextStage();
    const astro::Vec3d command{0.0, 1.0, 0.0};  // pitch about +y
    const EngineOutput out = model.UpdateEngines(0.1, 1.0, 0.0, command);
    ASTRO_CHECK(out.torque.y > 0.0);
    ASTRO_CHECK_NEAR(out.torque.x, 0.0, 1e-3);
    // Full deflection is 5 degrees: lateral force = F sin(5 deg).
    ASTRO_CHECK_REL(std::sqrt(out.force.x * out.force.x + out.force.y * out.force.y), 8280000.0 * std::sin(5.0 * astro::kDegToRad), 1e-9);
}

ASTRO_TEST("Vessel/stage analysis matches the rocket equation") {
    const PartCatalog catalog = TestCatalog();
    const VesselModel model(catalog, TwoStageCraft(catalog));
    const std::vector<StageInfo> stages = model.AnalyzeStages(0.0);
    ASTRO_CHECK(stages.size() == 2);
    if (stages.size() == 2) {
        const double m0 = 273950.0;
        const double m1 = m0 - 220000.0;
        ASTRO_CHECK(stages[0].stage == 0);
        ASTRO_CHECK_REL(stages[0].startMass, m0, 1e-12);
        ASTRO_CHECK_REL(stages[0].deltaV, astro::DeltaV(311.0, m0, m1), 1e-6);
        // Stage 1 drops the decoupler, lower tank and cluster first.
        const double u0 = 2000.0 + 2500.0 + 30000.0 + 550.0;
        ASTRO_CHECK(stages[1].stage == 1);
        ASTRO_CHECK_REL(stages[1].startMass, u0, 1e-12);
        ASTRO_CHECK_REL(stages[1].deltaV, astro::DeltaV(348.0, u0, u0 - 30000.0), 1e-6);
        ASTRO_CHECK_REL(stages[0].burnTime, 220000.0 / (8280000.0 / (311.0 * astro::kG0)), 1e-6);
    }
}
