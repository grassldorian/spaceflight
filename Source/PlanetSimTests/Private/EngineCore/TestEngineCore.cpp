// EngineCore: the combustion chemistry against NASA's CEA and tables, whole engines against real
// ones, and test runs.
#include "TestFramework.h"

#include "Rocket/EngineDesign.h"
#include "Rocket/EngineMesh.h"
#include "Rocket/EngineRun.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

rocket::EngineDesign MakeDesign(rocket::Propellants propellants, rocket::Cycle cycle, double kilonewtons, double megapascals, double mixture, double ratio) {
    rocket::EngineDesign design;
    design.name = "Test";
    design.propellants = propellants;
    design.cycle = cycle;
    design.thrustVacuum = kilonewtons * 1e3;
    design.chamberPressure = megapascals * 1e6;
    design.mixtureRatio = mixture;
    design.areaRatio = ratio;
    design.minThrottle = 0.6;
    return design;
}

}  // namespace

ASTRO_TEST("EngineCore/Pure gases have their tables' heat capacities and entropies") {
    using namespace rocket;
    // Hydrogen at 1000 K and 1 atm: cp 30.2 J/(mol K), entropy 166.2 J/(mol K). Methane's enthalpy of formation is
    // in the polynomials too, but at 1000 K in equilibrium it breaks up, so water does for the enthalpy.
    Reactants hydrogen;
    hydrogen.hydrogen = 2.0 / 2.01588e-3;
    const GasState h2 = EquilibriumTP(hydrogen, 1000.0, 101325.0);
    ASTRO_CHECK(h2.converged);
    ASTRO_CHECK_REL(h2.cpFrozen * 2.01588e-3, 30.2, 0.005);
    ASTRO_CHECK_REL(h2.entropy * 2.01588e-3, 166.2, 0.005);
    Reactants water;
    water.hydrogen = 2.0 / 18.01528e-3;
    water.oxygen = 1.0 / 18.01528e-3;
    const GasState cool = EquilibriumTP(water, 298.15, 101325.0);
    ASTRO_CHECK(cool.converged);
    ASTRO_CHECK_REL(cool.enthalpy * 18.01528e-3, -241826.0, 0.002);
    // The two ranges of the polynomials meet at 1000 K.
    for (const auto propellants : {Propellants::Kerolox, Propellants::Methalox, Propellants::Hydrolox, Propellants::Hypergolic}) {
        const Reactants reactants = MakeReactants(propellants, StoichiometricRatio(propellants));
        const GasState below = EquilibriumTP(reactants, 999.99, 1e6), above = EquilibriumTP(reactants, 1000.01, 1e6);
        ASTRO_CHECK_NEAR(below.enthalpy, above.enthalpy, 400.0);
        ASTRO_CHECK_NEAR(below.entropy, above.entropy, 1.0);
    }
}

ASTRO_TEST("EngineCore/Atoms stay the same in equilibrium") {
    using namespace rocket;
    const Reactants reactants = MakeReactants(Propellants::Hypergolic, 2.2);
    for (const double temperature : {900.0, 2000.0, 3400.0}) {
        const GasState gas = EquilibriumTP(reactants, temperature, 5e6);
        ASTRO_CHECK(gas.converged);
        const auto& n = gas.moles;
        ASTRO_CHECK_REL(2 * n[kH2] + n[kH] + n[kOH] + 2 * n[kH2O] + 4 * n[kCH4], reactants.hydrogen, 1e-6);
        ASTRO_CHECK_REL(2 * n[kO2] + n[kO] + n[kOH] + n[kH2O] + n[kCO] + 2 * n[kCO2] + n[kNO], reactants.oxygen, 1e-6);
        ASTRO_CHECK_REL(n[kCO] + n[kCO2] + n[kCH4], reactants.carbon, 1e-6);
        ASTRO_CHECK_REL(2 * n[kN2] + n[kN] + n[kNO], reactants.nitrogen, 1e-6);
    }
}

ASTRO_TEST("EngineCore/Flames are as hot as CEA says") {
    using namespace rocket;
    struct Case {
        Propellants propellants;
        double mixture, pressure, temperature, cStar;
    };
    // CEA, chamber temperature (K) and c* (m/s): shifting equilibrium.
    const Case cases[] = {
        {Propellants::Hydrolox, 6.0, 20.64e6, 3600.0, 2325.0},
        {Propellants::Kerolox, 2.36, 9.7e6, 3640.0, 1810.0},
        {Propellants::Methalox, 3.6, 30.0e6, 3770.0, 1850.0},
        {Propellants::Hypergolic, 2.6, 10.0e6, 3460.0, 1730.0},
    };
    for (const Case& c : cases) {
        const Expansion flow(MakeReactants(c.propellants, c.mixture), c.pressure);
        ASTRO_CHECK(flow.IsValid());
        ASTRO_CHECK_REL(flow.Chamber().temperature, c.temperature, 0.015);
        ASTRO_CHECK_REL(flow.CharacteristicVelocity(), c.cStar, 0.015);
        ASTRO_CHECK_NEAR(flow.Throat().gas.pressure / c.pressure, 0.575, 0.015);
    }
    ASTRO_CHECK_REL(StoichiometricRatio(Propellants::Hydrolox), 7.937, 0.001);
    ASTRO_CHECK_REL(StoichiometricRatio(Propellants::Methalox), 3.989, 0.001);
}

ASTRO_TEST("EngineCore/The gas speeds up, cools and thins down the bell") {
    using namespace rocket;
    const Expansion flow(MakeReactants(Propellants::Kerolox, 2.4), 10e6);
    ExpansionPoint before = flow.Throat();
    for (double ratio = 1.1; ratio < 200.0; ratio *= 1.3) {
        const ExpansionPoint at = flow.AtAreaRatio(ratio);
        ASTRO_CHECK(at.velocity > before.velocity && at.gas.pressure < before.gas.pressure && at.gas.temperature < before.gas.temperature);
        // What flows through one section flows through the next.
        ASTRO_CHECK_REL(at.gas.density * at.velocity * ratio, flow.Throat().massFlux, 0.01);
        before = at;
    }
    ASTRO_CHECK(flow.ThrustCoefficient(50.0, 0.0) > flow.ThrustCoefficient(15.0, 0.0));
    ASTRO_CHECK(flow.ThrustCoefficient(50.0, 101325.0) < flow.ThrustCoefficient(15.0, 101325.0));
}

ASTRO_TEST("EngineCore/Designs come out like the real engines") {
    using namespace rocket;
    struct Case {
        Propellants propellants;
        Cycle cycle;
        double kilonewtons, megapascals, mixture, ratio;
        double mass, ispVacuum, ispSeaLevel;  // sea level 0: not used there
        double diameter;                      // of the exit; 0: not checked
    };
    const Case cases[] = {
        {Propellants::Kerolox, Cycle::GasGenerator, 981, 10.8, 2.36, 16, 470, 311, 282, 0.0},           // Merlin 1D
        {Propellants::Kerolox, Cycle::StagedCombustion, 4150, 26.7, 2.72, 36.4, 5480, 338, 311, 0.0},   // RD-180 (two chambers)
        {Propellants::Kerolox, Cycle::StagedCombustion, 2090, 26.3, 2.63, 37, 2290, 337, 311, 1.45},    // RD-191
        {Propellants::Kerolox, Cycle::StagedCombustion, 1680, 14.8, 2.6, 27.7, 1240, 331, 297, 1.49},   // NK-33
        {Propellants::Kerolox, Cycle::GasGenerator, 7770, 7.0, 2.27, 16, 8400, 304, 263, 3.6},          // F-1
        {Propellants::Methalox, Cycle::FullFlow, 2530, 30, 3.6, 34.3, 1630, 348, 327, 1.3},             // Raptor 2
        {Propellants::Hydrolox, Cycle::StagedCombustion, 2279, 20.64, 6.03, 69, 3177, 452.3, 366, 2.3}, // RS-25
        {Propellants::Hydrolox, Cycle::StagedCombustion, 1098, 12.0, 5.9, 52, 1832, 440, 338, 1.82},    // LE-7A
        {Propellants::Hydrolox, Cycle::GasGenerator, 1359, 11.7, 6.1, 58.2, 1950, 431, 318, 2.1},       // Vulcain 2
        {Propellants::Hydrolox, Cycle::GasGenerator, 1033, 5.26, 5.5, 27.5, 1788, 421, 0, 2.0},         // J-2
        {Propellants::Hydrolox, Cycle::Expander, 99, 4.2, 5.5, 84, 168, 451, 0, 1.17},                  // RL10A-4-2
        {Propellants::Hypergolic, Cycle::StagedCombustion, 1630, 14.7, 2.67, 26.4, 1080, 316, 285, 1.43},  // RD-253
        {Propellants::Hypergolic, Cycle::GasGenerator, 758, 5.85, 1.7, 10.5, 800, 278, 249, 0.99},      // Viking 5C
        {Propellants::Hypergolic, Cycle::PressureFed, 26.7, 0.86, 1.65, 55, 118, 316, 0, 1.1},          // AJ10-190
        {Propellants::Hypergolic, Cycle::PressureFed, 45, 0.7, 1.6, 47.5, 179, 311, 0, 1.5},            // LMDE
    };
    double massRatio = 0.0;
    for (const Case& c : cases) {
        const EnginePerformance p = Evaluate(MakeDesign(c.propellants, c.cycle, c.kilonewtons, c.megapascals, c.mixture, c.ratio));
        ASTRO_CHECK(p.possible);
        ASTRO_CHECK_REL(p.ispVacuum, c.ispVacuum, 0.045);
        if (c.ispSeaLevel > 0.0) {
            ASTRO_CHECK_REL(p.ispSeaLevel, c.ispSeaLevel, 0.045);
        }
        if (c.diameter > 0.0) {
            ASTRO_CHECK_REL(2.0 * p.exitRadius, c.diameter, 0.1);
        }
        // Sixty years lie between the lightest and the heaviest of them; the margin covers those.
        ASTRO_CHECK(p.mass.Total() > 0.5 * c.mass && p.mass.Total() < 1.7 * c.mass);
        massRatio += p.mass.Total() / c.mass / (sizeof(cases) / sizeof(cases[0]));
        ASTRO_CHECK_REL(p.ThrustAt(1.0, 0.0), c.kilonewtons * 1e3, 0.005);
    }
    ASTRO_CHECK_NEAR(massRatio, 0.95, 0.2);
}

ASTRO_TEST("EngineCore/Cycles have the limits they really have") {
    using namespace rocket;
    // Expanders run on what the walls warm: small hydrogen engines do, big ones and kerosene don't.
    ASTRO_CHECK(Evaluate(MakeDesign(Propellants::Hydrolox, Cycle::Expander, 110, 4.2, 5.8, 130)).possible);
    ASTRO_CHECK(!Evaluate(MakeDesign(Propellants::Hydrolox, Cycle::Expander, 3000, 8.0, 5.8, 80)).possible);
    ASTRO_CHECK(!Evaluate(MakeDesign(Propellants::Kerolox, Cycle::Expander, 100, 4.0, 2.5, 80)).possible);
    // Each cycle has a pressure beyond which its turbines cannot keep up, and full flow reaches the furthest.
    const auto highest = [](Cycle cycle) {
        double best = 0.0;
        for (double megapascals = 4.0; megapascals <= 40.0; megapascals += 1.0) {
            EngineDesign design = MakeDesign(Propellants::Methalox, cycle, 2000, megapascals, 3.5, 30);
            const EnginePerformance p = Evaluate(design);
            if (p.possible && p.chamberPressure > best) {
                best = p.chamberPressure;
            }
        }
        return best;
    };
    ASTRO_CHECK(highest(Cycle::FullFlow) > highest(Cycle::StagedCombustion));
    ASTRO_CHECK(highest(Cycle::StagedCombustion) > highest(Cycle::GasGenerator));
    // A gas generator throws more away the higher the pressure.
    const EnginePerformance mild = Evaluate(MakeDesign(Propellants::Kerolox, Cycle::GasGenerator, 900, 6.0, 2.4, 16));
    const EnginePerformance hard = Evaluate(MakeDesign(Propellants::Kerolox, Cycle::GasGenerator, 900, 15.0, 2.4, 16));
    ASTRO_CHECK(hard.exhaustFlow / hard.massFlow > 1.5 * mild.exhaustFlow / mild.massFlow);
    ASTRO_CHECK(hard.throatHeatFlux > mild.throatHeatFlux && hard.throatRadius < mild.throatRadius);
}

ASTRO_TEST("EngineCore/Flow tears off an overexpanded bell") {
    using namespace rocket;
    const EnginePerformance booster = Evaluate(MakeDesign(Propellants::Kerolox, Cycle::GasGenerator, 950, 10, 2.4, 16));
    const EnginePerformance vacuum = Evaluate(MakeDesign(Propellants::Kerolox, Cycle::GasGenerator, 950, 10, 2.4, 150));
    ASTRO_CHECK_NEAR(booster.FilledAreaRatio(1.0, 101325.0), 16.0, 1e-6);
    ASTRO_CHECK(vacuum.FilledAreaRatio(1.0, 101325.0) < 80.0);
    ASTRO_CHECK_NEAR(vacuum.FilledAreaRatio(1.0, 0.0), 150.0, 1e-6);
    ASTRO_CHECK(vacuum.ispVacuum > booster.ispVacuum + 20.0 && vacuum.ispSeaLevel < booster.ispSeaLevel - 20.0);
    // Less pressure outside never makes less thrust.
    double before = 0.0;
    for (double pressure = 101325.0; pressure > 1.0; pressure *= 0.8) {
        const double thrust = vacuum.ThrustAt(1.0, pressure);
        ASTRO_CHECK(thrust >= before - 1.0);
        before = thrust;
    }
    ASTRO_CHECK_REL(vacuum.ThrustAt(0.5, 0.0), 0.5 * vacuum.ThrustAt(1.0, 0.0), 1e-6);
}

ASTRO_TEST("EngineCore/Every design in range gives sane numbers and a closed contour") {
    using namespace rocket;
    int possible = 0, tried = 0;
    for (int propellants = 0; propellants < int(Propellants::Count); ++propellants) {
        for (int cycle = 0; cycle < int(Cycle::Count); ++cycle) {
            for (const double thrust : {2.0, 60.0, 1200.0, 12000.0}) {
                for (const double ratio : {3.0, 30.0, 300.0}) {
                    for (const double pressure : {0.0, 0.5, 1.0}) {
                        EngineDesign design = MakeDesign(Propellants(propellants), Cycle(cycle), thrust, 1.0, 1.0, ratio);
                        const DesignRange range = PressureRange(design.cycle), mixture = MixtureRange(design.propellants);
                        design.chamberPressure = range.low + pressure * (range.high - range.low);
                        design.mixtureRatio = mixture.low + pressure * (mixture.high - mixture.low);
                        design.bellLength = 0.6 + 0.4 * pressure;
                        const EnginePerformance p = Evaluate(design);
                        ++tried;
                        possible += p.possible;
                        ASTRO_CHECK(std::isfinite(p.mass.Total()) && p.mass.Total() > 1.0);
                        ASTRO_CHECK(p.ispVacuum > 180.0 && p.ispVacuum < 490.0);
                        ASTRO_CHECK(p.ispSeaLevel >= 0.0 && p.ispSeaLevel < p.ispVacuum);
                        ASTRO_CHECK(p.ratedBurnTime >= 30.0 && std::isfinite(p.cost));
                        const std::vector<ContourPoint> contour = MakeContour(p);
                        ASTRO_CHECK(contour.size() > 20);
                        double smallest = 1e9;
                        for (size_t i = 0; i < contour.size(); ++i) {
                            ASTRO_CHECK(contour[i].radius > 0.0 && (i == 0 || contour[i].z > contour[i - 1].z));
                            smallest = std::min(smallest, contour[i].radius);
                        }
                        ASTRO_CHECK_REL(smallest, p.throatRadius, 0.01);
                        ASTRO_CHECK_REL(contour.front().radius, p.exitRadius, 1e-6);
                        ASTRO_CHECK_REL(contour.back().radius, p.chamberRadius, 1e-6);
                    }
                }
            }
        }
    }
    ASTRO_CHECK(possible > tried / 3);
}

ASTRO_TEST("EngineCore/A design becomes a part") {
    using namespace rocket;
    ASTRO_CHECK(MakeId("Kestrel  Booster-2 (new)!") == "custom_kestrel_booster_2_new");
    ASTRO_CHECK(MakeId("???") == "custom_engine");
    for (const EngineDesign& design : Presets()) {
        const EnginePerformance p = Evaluate(design);
        ASTRO_CHECK(p.possible);
        const vessel::PartDefinition part = MakePart(design, p);
        ASTRO_CHECK(part.id == design.id && part.engine.has_value() && part.profile.size() >= 4);
        ASTRO_CHECK_NEAR(part.Height(), p.Length(), 1e-6);
        ASTRO_CHECK(part.FindNode("top") && part.FindNode("bottom"));
        double fractions = 0.0;
        for (const auto& entry : part.engine->propellants) {
            fractions += entry.second;
        }
        ASTRO_CHECK_NEAR(fractions, 1.0, 1e-9);
        for (size_t i = 1; i < part.profile.size(); ++i) {
            ASTRO_CHECK(part.profile[i].z > part.profile[i - 1].z);
        }
    }
}

ASTRO_TEST("EngineRun/Starts, follows the throttle and stops") {
    using namespace rocket;
    const EngineDesign design = Presets()[0];
    const EnginePerformance p = Evaluate(design);
    EngineRun run(design, p, 3);
    ASTRO_CHECK(run.State().phase == RunPhase::Ready);
    run.Start();
    run.Step(0.3 * p.startTime, 1.0, 101325.0);
    ASTRO_CHECK(run.State().phase == RunPhase::Starting && run.State().thrust < 1.0 && run.State().pumpSpeed > 0.1);
    run.Step(2.0 * p.startTime, 1.0, 101325.0);
    ASTRO_CHECK(run.State().phase == RunPhase::Running);
    ASTRO_CHECK_REL(run.State().thrust, p.thrustSeaLevel, 0.02);
    ASTRO_CHECK_REL(run.State().isp, p.ispSeaLevel, 0.02);
    run.Step(3.0, 0.0, 101325.0);
    ASTRO_CHECK_NEAR(run.State().pressureShare, design.minThrottle, 0.01);
    run.Step(3.0, 1.0, 0.0);
    ASTRO_CHECK_REL(run.State().thrust, design.thrustVacuum, 0.02);
    run.Stop();
    run.Step(4.0, 1.0, 0.0);
    ASTRO_CHECK(run.State().phase == RunPhase::Stopped && run.State().thrust == 0.0 && run.State().massFlow == 0.0);
    // Again, the same.
    EngineRun a(design, p, 3), b(design, p, 3);
    a.Start();
    b.Start();
    for (int i = 0; i < 200; ++i) {
        a.Step(0.05, 0.7, 5e4);
        b.Step(0.05, 0.7, 5e4);
    }
    ASTRO_CHECK(a.State().thrust == b.State().thrust && a.State().wear == b.State().wear);
}

ASTRO_TEST("EngineRun/Sound engines last, strained ones fail") {
    using namespace rocket;
    const auto share = [](const EngineDesign& design, double ambient, double seconds, bool abort, Failure& most) {
        const EnginePerformance p = Evaluate(design);
        int failed = 0;
        int counts[8] = {};
        for (std::uint32_t seed = 1; seed <= 40; ++seed) {
            EngineRun run(design, p, seed);
            run.Start();
            run.Step(seconds, 1.0, ambient, abort);
            failed += run.State().phase == RunPhase::Failed;
            ++counts[int(run.State().failure)];
        }
        most = Failure(int(std::max_element(counts + 1, counts + 8) - counts));
        return failed / 40.0;
    };
    Failure most = Failure::None;
    const EngineDesign sound = Presets()[0];
    ASTRO_CHECK(share(sound, 101325.0, Evaluate(sound).ratedBurnTime, true, most) < 0.1);
    // Three times its rated life is too much.
    ASTRO_CHECK(share(sound, 101325.0, 3.2 * Evaluate(sound).ratedBurnTime, false, most) > 0.9 && most == Failure::WornOut);
    // A bell for space, at sea level.
    ASTRO_CHECK(share(Presets()[1], 101325.0, 60.0, false, most) > 0.8 && most == Failure::BellTorn);
    ASTRO_CHECK(share(Presets()[1], 0.0, 300.0, true, most) < 0.1);
    // As much pressure as the turbines can just manage, built light.
    EngineDesign hot = MakeDesign(Propellants::Kerolox, Cycle::StagedCombustion, 2000, 28, 2.6, 30);
    hot.margin = 0.8;
    ASTRO_CHECK(share(hot, 101325.0, 200.0, false, most) > 0.6);
    // The abort saves most of them.
    ASTRO_CHECK(share(hot, 101325.0, 200.0, true, most) < 0.35);
}

// Every engine the Lab can make must come out as a sound mesh, so this also tries odd designs.
ASTRO_TEST("EngineMesh/Meshes are closed, sized to the part and cheaper from far away") {
    using namespace rocket;
    std::vector<EngineDesign> designs = Presets();
    designs.push_back(MakeDesign(Propellants::Hypergolic, Cycle::PressureFed, 2, 1.0, 1.6, 120));
    designs.push_back(MakeDesign(Propellants::Methalox, Cycle::FullFlow, 9000, 25, 3.5, 25));
    designs.push_back(MakeDesign(Propellants::Hydrolox, Cycle::Expander, 60, 4, 5.8, 180));
    designs.push_back(MakeDesign(Propellants::Kerolox, Cycle::GasGenerator, 25, 4, 2.4, 40));
    for (const EngineDesign& design : designs) {
        const EnginePerformance p = Evaluate(design);
        const double half = 0.5 * p.Length();
        size_t before = 1u << 30;
        for (const double detail : {1.0, 0.5, 0.25}) {
            const EngineMesh mesh = BuildEngineMesh(design, p, detail);
            size_t wrong = 0, bad = 0, moving = 0, fixed = 0;
            double low = 1e9, high = -1e9, wide = 0.0;
            for (const MeshSection& section : mesh.sections) {
                (section.moving ? moving : fixed) += section.triangles.size() / 3;
                for (const MeshVertex& v : section.vertices) {
                    const double n = std::sqrt(v.normal[0] * v.normal[0] + v.normal[1] * v.normal[1] + v.normal[2] * v.normal[2]);
                    bad += !(std::fabs(n - 1.0) < 0.01) || !std::isfinite(v.position[0] + v.position[1] + v.position[2] + v.uv[0] + v.uv[1]);
                    low = std::min(low, double(v.position[2]));
                    high = std::max(high, double(v.position[2]));
                    wide = std::max(wide, std::hypot(double(v.position[0]), double(v.position[1])));
                }
                for (size_t t = 0; t + 2 < section.triangles.size(); t += 3) {
                    bad += std::max({section.triangles[t], section.triangles[t + 1], section.triangles[t + 2]}) >= section.vertices.size();
                    const MeshVertex &a = section.vertices[section.triangles[t]], &b = section.vertices[section.triangles[t + 1]], &c = section.vertices[section.triangles[t + 2]];
                    double ab[3], ac[3], sum = 0.0;
                    for (int i = 0; i < 3; ++i) {
                        ab[i] = double(b.position[i]) - a.position[i];
                        ac[i] = double(c.position[i]) - a.position[i];
                    }
                    const double n[3] = {ab[1] * ac[2] - ab[2] * ac[1], ab[2] * ac[0] - ab[0] * ac[2], ab[0] * ac[1] - ab[1] * ac[0]};
                    const double size = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                    for (int i = 0; i < 3; ++i) {
                        sum += n[i] * (double(a.normal[i]) + b.normal[i] + c.normal[i]) / 3.0;
                    }
                    wrong += size > 1e-7 && sum < -0.1 * size;
                }
            }
            ASTRO_CHECK(bad == 0);
            ASTRO_CHECK(double(wrong) < 0.003 * double(mesh.TriangleCount()));
            ASTRO_CHECK(moving > 1000 && fixed > 50);
            ASTRO_CHECK(mesh.pivotZ > 0.0 && mesh.pivotZ < half);
            ASTRO_CHECK(std::fabs(low + half) < 0.03 + 0.02 * half);
            ASTRO_CHECK(high > half - 0.01 && high < half + 0.02 + 0.05 * half);
            ASTRO_CHECK(wide >= p.exitRadius && wide < p.exitRadius + 3.5 * p.chamberRadius + 1.5);
            ASTRO_CHECK(double(mesh.TriangleCount()) < (detail > 0.9 ? 170000.0 : 0.62 * double(before)));
            before = mesh.TriangleCount();
        }
    }
}
