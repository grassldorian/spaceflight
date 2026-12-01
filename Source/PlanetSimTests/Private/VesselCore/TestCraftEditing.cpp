#include "TestFramework.h"

#include "Astro/Constants.h"
#include "Vessel/CraftEditing.h"
#include "Vessel/VesselModel.h"

#include "VesselTestData.h"

#include <cmath>

using namespace vesseltest;

namespace {

int FindByDefinition(const Craft& craft, const char* definition, int nth = 0) {
    for (size_t i = 0; i < craft.parts.size(); ++i) {
        if (craft.parts[i].definition == definition && nth-- == 0) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// Builds the two-stage rocket the way the hangar does: one part at a time.
Craft BuildTwoStage(const PartCatalog& catalog) {
    Craft craft;
    craft.name = "Built";
    std::string error;
    AttachStack(craft, catalog, -1, "", SinglePart("pod"), "", &error);
    const int tank = AttachStack(craft, catalog, 0, "bottom", SinglePart("tank_upper"), "top", &error);
    const int engine = AttachStack(craft, catalog, tank, "bottom", SinglePart("engine_vac"), "top", &error);
    const int decoupler = AttachStack(craft, catalog, engine, "bottom", SinglePart("decoupler"), "top", &error);
    const int lower = AttachStack(craft, catalog, decoupler, "bottom", SinglePart("tank_lower"), "top", &error);
    AttachStack(craft, catalog, lower, "bottom", SinglePart("engine_cluster"), "top", &error);
    AutoStage(craft, catalog);
    FillTanks(craft, catalog);
    return craft;
}

double Lateral(const astro::Vec3d& p) {
    return std::sqrt(p.x * p.x + p.y * p.y);
}

}  // namespace

ASTRO_TEST("Editing/procedural tank capacity and mass follow its size") {
    const PartCatalog catalog = TestCatalog();
    CraftPart part;
    part.definition = "proc_tank";
    part.diameter = 2.0;
    part.length = 4.0;
    const PartDefinition def = EffectiveDefinition(*catalog.Find("proc_tank"), part);
    const double volume = astro::kPi * 1.0 * 1.0 * 4.0;
    const double bulkDensity = 3.56 / (2.56 / 1141.0 + 1.0 / 820.0);
    ASTRO_CHECK_REL(def.dryMass, volume * 50.0, 1e-12);
    ASTRO_CHECK_REL(def.tank->capacity[static_cast<int>(Resource::LOX)], volume * bulkDensity * 2.56 / 3.56, 1e-12);
    ASTRO_CHECK_REL(def.tank->capacity[static_cast<int>(Resource::RP1)], volume * bulkDensity * 1.0 / 3.56, 1e-12);
    ASTRO_CHECK_NEAR(def.FindNode("top")->position.z, 2.0, 1e-12);
    ASTRO_CHECK_NEAR(def.FindNode("bottom")->size, 2.0, 1e-12);
    ASTRO_CHECK_NEAR(def.MaxRadius(), 1.0, 1e-12);

    // Sizes are clamped to the part's limits, and 0 means the default.
    CraftPart defaults;
    defaults.definition = "proc_tank";
    ASTRO_CHECK_NEAR(EffectiveDefinition(*catalog.Find("proc_tank"), defaults).Height(), 4.0, 1e-12);
}

ASTRO_TEST("Editing/procedural nose cone is a closed ogive") {
    const PartCatalog catalog = TestCatalog();
    CraftPart part;
    part.definition = "proc_nose";
    const PartDefinition def = EffectiveDefinition(*catalog.Find("proc_nose"), part);
    ASTRO_CHECK_NEAR(def.profile.front().radius, 1.85, 1e-12);
    ASTRO_CHECK_NEAR(def.profile.back().radius, 0.0, 1e-9);
    ASTRO_CHECK_NEAR(def.Height(), 6.0, 1e-12);
    ASTRO_CHECK(def.FindNode("bottom") && !def.FindNode("top"));
    ASTRO_CHECK(def.dryMass > 0.0);
    for (size_t i = 1; i < def.profile.size(); ++i) {
        ASTRO_CHECK(def.profile[i].radius <= def.profile[i - 1].radius + 1e-12);  // narrows towards the tip
    }
}

ASTRO_TEST("Editing/building part by part matches the node-derived craft") {
    const PartCatalog catalog = TestCatalog();
    const Craft built = BuildTwoStage(catalog);
    const Craft reference = TwoStageCraft(catalog);
    ASTRO_CHECK(built.parts.size() == reference.parts.size());
    for (size_t i = 0; i < built.parts.size() && i < reference.parts.size(); ++i) {
        ASTRO_CHECK(built.parts[i].definition == reference.parts[i].definition);
        ASTRO_CHECK_NEAR(astro::Distance(built.parts[i].position, reference.parts[i].position), 0.0, 1e-9);
        ASTRO_CHECK(built.parts[i].stage == reference.parts[i].stage);  // auto-staging reproduces the hand-made stages
        ASTRO_CHECK(built.parts[i].id == static_cast<int>(i));
    }
    // Only the bottom of the engine cluster is free.
    const std::vector<FreeNode> free = FindFreeNodes(built, catalog);
    ASTRO_CHECK(free.size() == 1);
    if (!free.empty()) {
        ASTRO_CHECK(free[0].part == 5 && free[0].node == "bottom");
        ASTRO_CHECK_NEAR(free[0].direction.z, -1.0, 1e-12);
    }
}

ASTRO_TEST("Editing/stack attach flips a part so its node faces the parent") {
    const PartCatalog catalog = TestCatalog();
    Craft craft;
    std::string error;
    AttachStack(craft, catalog, -1, "", SinglePart("pod"), "", &error);
    // Attach the tank by its *bottom* node under the pod: it must turn upside down.
    const int tank = AttachStack(craft, catalog, 0, "bottom", SinglePart("tank_upper"), "bottom", &error);
    ASTRO_CHECK(tank == 1);
    const CraftPart& part = craft.parts[tank];
    ASTRO_CHECK_NEAR(part.rotation.Rotate({0.0, 0.0, 1.0}).z, -1.0, 1e-12);
    ASTRO_CHECK_NEAR(part.position.z, -7.0, 1e-12);
    ASTRO_CHECK(AttachStack(craft, catalog, 0, "nope", SinglePart("tank_upper"), "top", &error) == -1);
}

ASTRO_TEST("Editing/radial boosters with 3x symmetry, auto-staged and separated") {
    const PartCatalog catalog = TestCatalog();
    Craft craft = BuildTwoStage(catalog);
    const int lower = FindByDefinition(craft, "tank_lower");
    const astro::Vec3d point = craft.parts[lower].position + astro::Vec3d(1.85, 0.0, -5.0);
    std::string error;
    const std::vector<int> decouplers = AttachSurface(craft, catalog, lower, point, {1.0, 0.0, 0.0}, SinglePart("radial_decoupler"), 3, 0.0, &error);
    ASTRO_CHECK(decouplers.size() == 3);
    for (const int d : decouplers) {
        const astro::Vec3d p = craft.parts[d].position;
        ASTRO_CHECK_NEAR(Lateral(p), 2.0, 1e-9);  // srf node on the 1.85 m surface, 0.15 m radius
        ASTRO_CHECK_NEAR(p.z, point.z, 1e-9);
        ASTRO_CHECK(craft.parts[d].symmetryGroup >= 0 && craft.parts[d].symmetryGroup == craft.parts[decouplers[0]].symmetryGroup);
    }
    const double spacing = std::atan2(craft.parts[decouplers[1]].position.y, craft.parts[decouplers[1]].position.x) -
                           std::atan2(craft.parts[decouplers[0]].position.y, craft.parts[decouplers[0]].position.x);
    ASTRO_CHECK_NEAR(std::fabs(spacing), astro::kTwoPi / 3.0, 1e-9);

    // A booster on the outside of each radial decoupler.
    for (const int d : decouplers) {
        const astro::Vec3d outward = astro::Vec3d(craft.parts[d].position.x, craft.parts[d].position.y, 0.0).Normalized();
        const std::vector<int> booster =
            AttachSurface(craft, catalog, d, craft.parts[d].position + outward * 0.15, outward, SinglePart("solid"), 1, 0.0, &error);
        ASTRO_CHECK(booster.size() == 1);
        if (!booster.empty()) {
            ASTRO_CHECK_NEAR(Lateral(craft.parts[booster[0]].position), 2.45, 1e-9);
            ASTRO_CHECK_NEAR(craft.parts[booster[0]].rotation.Rotate({0.0, 0.0, 1.0}).z, 1.0, 1e-9);  // still upright
        }
    }
    AutoStage(craft, catalog);
    FillTanks(craft, catalog);
    ASTRO_CHECK(craft.parts[FindByDefinition(craft, "solid")].stage == 0);
    ASTRO_CHECK(craft.parts[FindByDefinition(craft, "engine_cluster")].stage == 1);
    ASTRO_CHECK(craft.parts[decouplers[0]].stage == 1);
    ASTRO_CHECK(craft.parts[FindByDefinition(craft, "engine_vac")].stage == 2);
    ASTRO_CHECK(craft.parts[FindByDefinition(craft, "decoupler")].stage == 2);

    // Symmetric: the centre of mass stays on the axis.
    VesselModel model(catalog, craft);
    const MassProperties props = model.ComputeMassProperties();
    ASTRO_CHECK_NEAR(Lateral(props.centerOfMass), 0.0, 1e-6);

    // Stage 0 lights the boosters; stage 1 drops all three (decoupler + booster each).
    model.ActivateNextStage();
    const StageEvents events = model.ActivateNextStage();
    ASTRO_CHECK(events.decoupled.size() == 3);
    int pieces = 0;
    for (int i = model.PartCount() - 1; i >= 0; --i) {
        if (model.Definition(i).id == "radial_decoupler") {
            const std::vector<Craft> split = model.Decouple(i);
            pieces += static_cast<int>(split.size());
            ASTRO_CHECK(split.size() == 1 && split[0].parts.size() == 2);
        }
    }
    ASTRO_CHECK(pieces == 3);
    ASTRO_CHECK(model.PartCount() == 6);
}

ASTRO_TEST("Editing/picking up a symmetric part removes its counterparts") {
    const PartCatalog catalog = TestCatalog();
    Craft craft = BuildTwoStage(catalog);
    const int lower = FindByDefinition(craft, "tank_lower");
    std::string error;
    const std::vector<int> decouplers = AttachSurface(craft, catalog, lower, craft.parts[lower].position + astro::Vec3d(1.85, 0.0, 0.0),
                                                      {1.0, 0.0, 0.0}, SinglePart("radial_decoupler"), 4, 0.0, &error);
    for (const int d : decouplers) {
        const astro::Vec3d outward = astro::Vec3d(craft.parts[d].position.x, craft.parts[d].position.y, 0.0).Normalized();
        AttachSurface(craft, catalog, d, craft.parts[d].position + outward * 0.15, outward, SinglePart("solid"), 1, 0.0, &error);
    }
    ASTRO_CHECK(craft.parts.size() == 14);

    const Craft held = Detach(craft, decouplers[2]);
    ASTRO_CHECK(craft.parts.size() == 6);  // all four decouplers and their boosters are gone
    ASTRO_CHECK(held.parts.size() == 2);
    ASTRO_CHECK(held.parts[0].definition == "radial_decoupler" && held.parts[0].parent == -1);
    ASTRO_CHECK(held.parts[1].definition == "solid" && held.parts[1].parent == 0);
    std::string why;
    ASTRO_CHECK(ValidateCraft(craft, catalog, &why));

    // Put it back with 2x symmetry.
    const std::vector<int> again = AttachSurface(craft, catalog, FindByDefinition(craft, "tank_lower"),
                                                 craft.parts[FindByDefinition(craft, "tank_lower")].position + astro::Vec3d(0.0, 1.85, 0.0),
                                                 {0.0, 1.0, 0.0}, held, 2, 0.0, &error);
    ASTRO_CHECK(again.size() == 2);
    ASTRO_CHECK(craft.parts.size() == 10);
    ASTRO_CHECK(ResolveAttachments(craft, catalog, &why));

    // Removing the root empties the craft.
    const Craft everything = Detach(craft, 0);
    ASTRO_CHECK(craft.parts.empty());
    ASTRO_CHECK(everything.parts.size() == 10);
}

ASTRO_TEST("Editing/re-rooting keeps every part where it was") {
    const PartCatalog catalog = TestCatalog();
    Craft craft = BuildTwoStage(catalog);
    std::vector<astro::Vec3d> before(craft.parts.size());
    for (const CraftPart& part : craft.parts) {
        before[part.id] = part.position;
    }
    std::string error;
    ASTRO_CHECK(Reroot(craft, catalog, 5, &error));
    ASTRO_CHECK(craft.parts[0].definition == "engine_cluster");
    ASTRO_CHECK(ValidateCraft(craft, catalog, &error));
    double worst = 0.0;
    for (const CraftPart& part : craft.parts) {
        worst = std::max(worst, astro::Distance(part.position, before[part.id]));
    }
    ASTRO_CHECK_NEAR(worst, 0.0, 1e-9);
}

ASTRO_TEST("Editing/design warnings") {
    const PartCatalog catalog = TestCatalog();
    const double g = 9.81;
    ASTRO_CHECK(!DesignWarnings(Craft(), catalog, g, 101325.0).empty());
    ASTRO_CHECK(DesignWarnings(BuildTwoStage(catalog), catalog, g, 101325.0).empty());

    // Just a pod: no engines.
    const std::vector<std::string> podOnly = DesignWarnings(SinglePart("pod"), catalog, g, 101325.0);
    ASTRO_CHECK(podOnly.size() == 1 && podOnly[0].find("No engines") != std::string::npos);

    // A huge tank on a vacuum engine can't lift off.
    Craft heavy;
    std::string error;
    AttachStack(heavy, catalog, -1, "", SinglePart("pod"), "", &error);
    AttachStack(heavy, catalog, 0, "bottom", SinglePart("tank_lower"), "top", &error);
    AttachStack(heavy, catalog, 1, "bottom", SinglePart("engine_vac"), "top", &error);
    AutoStage(heavy, catalog);
    FillTanks(heavy, catalog);
    const std::vector<std::string> warnings = DesignWarnings(heavy, catalog, g, 101325.0);
    bool sawTwr = false;
    for (const std::string& w : warnings) {
        sawTwr |= w.find("thrust-to-weight") != std::string::npos;
    }
    ASTRO_CHECK(sawTwr);

    // No pod: uncontrollable.
    Craft noPod = BuildTwoStage(catalog);
    Detach(noPod, 0);
    ASTRO_CHECK(!DesignWarnings(noPod, catalog, g, 101325.0).empty());
}
