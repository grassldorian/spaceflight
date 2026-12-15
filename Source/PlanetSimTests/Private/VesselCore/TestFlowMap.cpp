#include "TestFramework.h"
#include "VesselTestData.h"

#include "Vessel/FlowMap.h"
#include "Vessel/VesselModel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace vessel;
using astro::Vec3d;

namespace {

constexpr double kPi = 3.14159265358979323846;

CraftPart Part(const char* definition, int parent) {
    CraftPart part;
    part.definition = definition;
    part.parent = parent;
    part.parentNode = "bottom";
    part.node = "top";
    return part;
}

// A pod on a long tank, with or without two small boosters at its sides.
Craft Rocket(const PartCatalog& catalog, bool boosters) {
    Craft craft;
    craft.parts = {Part("pod", -1), Part("tank_lower", 0), Part("engine_cluster", 1)};
    for (int side = 0; boosters && side < 2; ++side) {
        CraftPart solid = Part("solid", 1);
        solid.surfaceAttached = true;
        solid.node = "srf";
        solid.attachOffset = {side == 0 ? 1.85 : -1.85, 0.0, -10.0};
        solid.attachRotation = side == 0 ? astro::Quatd() : astro::Quatd::FromAxisAngle({0.0, 0.0, 1.0}, kPi);
        craft.parts.push_back(solid);
    }
    std::string error;
    ASTRO_CHECK(ResolveAttachments(craft, catalog, &error));
    return craft;
}

Vec3d Air(double fromNose, double roll) {
    // The craft moves at this angle from its nose (+z); the air comes the other way.
    return Vec3d(std::sin(fromNose) * std::cos(roll), std::sin(fromNose) * std::sin(roll), std::cos(fromNose)) * -3400.0;
}

}  // namespace

ASTRO_TEST("FlowMap/the outline holds the whole craft, however it tumbles") {
    const PartCatalog catalog = vesseltest::TestCatalog();
    const VesselModel model(catalog, Rocket(catalog, true));
    const FlowHull hull = MakeFlowHull(model);
    ASTRO_CHECK(hull.points.size() > 2000 && hull.points.size() < 14000);
    double worstEdge = -1e9, worstFront = -1e9, worstRear = -1e9;
    for (int k = 0; k < 24; ++k) {
        const FlowMap map = BuildFlowMap(hull, Air(kPi * k / 23.0, 0.7 * k));
        ASTRO_CHECK(map.IsValid());
        const double cell = 2.0 * std::max(map.halfAcross, map.halfOther) / FlowMap::kSize;
        for (const Vec3d& p : hull.points) {
            const Vec3d at = p - map.origin;
            double here[4];
            map.At(Dot(at, map.across), Dot(at, map.other), here);
            const double x = Dot(at, map.downstream);
            worstEdge = std::max(worstEdge, here[0] / cell);
            worstFront = std::max(worstFront, (here[3] - x) / cell);  // the shock wave stands ahead of all of it
            worstRear = std::max(worstRear, (x - map.length) / cell);
        }
    }
    std::printf("the skin is at most %.2f cells outside the outline, %.2f ahead of the shock wave\n", worstEdge, worstFront);
    ASTRO_CHECK(worstEdge < 1.0);
    ASTRO_CHECK(worstFront < 1.0);
    ASTRO_CHECK(worstRear < 1e-6);
}

ASTRO_TEST("FlowMap/it is as large as the craft seen that way") {
    const PartCatalog catalog = vesseltest::TestCatalog();
    const VesselModel model(catalog, Rocket(catalog, false));
    const FlowHull hull = MakeFlowHull(model);
    // Tail first: a disc of 1.85 m, 45 m deep (pod 2, tank 40, engine 3).
    const FlowMap end = BuildFlowMap(hull, Air(kPi, 0.0));
    ASTRO_CHECK_NEAR(end.reach, 1.85, 0.02);
    ASTRO_CHECK_NEAR(end.thickness, 1.85, 0.15);
    ASTRO_CHECK_NEAR(end.length, 45.0, 0.01);
    double here[4];
    end.At(2.6, 0.0, here);
    ASTRO_CHECK_NEAR(here[0], 0.75, 0.12);
    end.At(0.0, 0.0, here);
    ASTRO_CHECK(here[0] < -1.5);
    ASTRO_CHECK_NEAR(here[1], 0.0, 0.1);
    ASTRO_CHECK_NEAR(here[2], 45.0, 0.1);
    ASTRO_CHECK(here[3] < here[1] - 0.1);
    // Broadside: 45 m long, still as thick.
    const FlowMap side = BuildFlowMap(hull, Air(0.5 * kPi, 0.3));
    ASTRO_CHECK_NEAR(side.length, 3.7, 0.05);
    ASTRO_CHECK(side.reach > 22.0 && side.reach < 23.5);
    ASTRO_CHECK_NEAR(side.thickness, 1.85, 0.3);
    ASTRO_CHECK(side.halfAcross > 22.5 && side.halfOther < 4.0);
}

ASTRO_TEST("FlowMap/boosters at the sides count, the propellant left does not") {
    const PartCatalog catalog = vesseltest::TestCatalog();
    const VesselModel plain(catalog, Rocket(catalog, false));
    const VesselModel boosted(catalog, Rocket(catalog, true));
    const FlowMap without = BuildFlowMap(MakeFlowHull(plain), Air(0.0, 0.0));
    const FlowMap with = BuildFlowMap(MakeFlowHull(boosted), Air(0.0, 0.0));
    ASTRO_CHECK_NEAR(without.reach, 1.85, 0.02);
    ASTRO_CHECK_NEAR(with.reach, 2.45, 0.05);
    Craft empty = Rocket(catalog, true);
    for (CraftPart& part : empty.parts) {
        part.resources = {};
    }
    const FlowMap drained = BuildFlowMap(MakeFlowHull(VesselModel(catalog, empty)), Air(0.0, 0.0));
    ASTRO_CHECK_NEAR((drained.origin - with.origin).Length(), 0.0, 1e-9);
}

ASTRO_TEST("FlowMap/it turns smoothly, also through nose first") {
    const PartCatalog catalog = vesseltest::TestCatalog();
    const FlowHull hull = MakeFlowHull(VesselModel(catalog, Rocket(catalog, true)));
    FlowMap last;
    double turn = 0.0;
    for (int k = -40; k <= 40; ++k) {
        const FlowMap map = BuildFlowMap(hull, Air(std::abs(k) * 0.005, k < 0 ? 2.0 : 2.0 + kPi));
        if (last.IsValid()) {
            turn = std::max(turn, (map.across - last.across).Length());
        }
        last = map;
    }
    ASTRO_CHECK(turn < 0.5);  // of a step of 0.3 degrees through its nose
    ASTRO_CHECK_NEAR(Dot(last.across, last.downstream), 0.0, 1e-12);
    ASTRO_CHECK_NEAR((Cross(last.across, last.downstream) - last.other).Length(), 0.0, 1e-12);
    ASTRO_CHECK(!BuildFlowMap(hull, Vec3d()).IsValid());
    ASTRO_CHECK(!BuildFlowMap(FlowHull(), Vec3d(0.0, 0.0, 1.0)).IsValid());
}
