#include "Rocket/EngineDesign.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace rocket {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kGravity = 9.80665;
constexpr double kSeaLevel = 101325.0;
constexpr double kDegree = kPi / 180.0;
constexpr double kStefanBoltzmann = 5.670374e-8;
// The gas next to the wall of a bell is denser than the mean over the exit, and holds on longer.
constexpr double kLipPressure = 1.7;

// What a pair of propellants is like, beyond its chemistry.
struct PairData {
    double efficiency;            // of chamber and bell, for a good pump-fed engine
    double characteristicLength;  // L*, m
    DesignRange mixture;
    double carbonLayer;           // share of the heat that gets through what the flame leaves on the wall
    double coolantConductance;    // W/(m^2 K), channels and fins
    double coolantTemperature;    // K at the throat
    double coolantLimit;          // K the fuel's side of the wall may reach
    double fuelHeatCapacity;      // J/(kg K) of the warm fuel
    double fuelExponent;          // (gamma - 1) / gamma of the warm fuel
    // Fuel-rich gas for turbines; richShare: oxidiser burnt per kg of fuel
    double richHeatCapacity, richExponent, richTemperature, richShare;
    double pumpEfficiencyFuel;
    bool oxidiserRich;            // staged combustion sends the oxidiser through the turbine
    bool selfIgniting;
};

const PairData& Pair(Propellants propellants) {
    static const PairData kerolox{0.955, 1.1, {1.8, 3.2, 2.5}, 0.60, 150.0e3, 350.0, 730.0, 2700.0, 0.06, 3100.0, 0.110, 1000.0, 0.42, 0.72, true, false};
    static const PairData methalox{0.947, 1.0, {2.4, 3.9, 3.5}, 0.85, 280.0e3, 200.0, 900.0, 3600.0, 0.18, 3700.0, 0.145, 900.0, 0.30, 0.74, true, false};
    static const PairData hydrolox{0.973, 0.85, {4.0, 7.5, 5.9}, 1.0, 420.0e3, 90.0, 900.0, 14800.0, 0.285, 8200.0, 0.268, 900.0, 0.90, 0.72, false, false};
    static const PairData hypergolic{0.960, 0.8, {1.3, 3.0, 2.2}, 0.9, 130.0e3, 320.0, 620.0, 3000.0, 0.10, 2900.0, 0.180, 900.0, 0.12, 0.68, true, true};
    switch (propellants) {
        case Propellants::Methalox: return methalox;
        case Propellants::Hydrolox: return hydrolox;
        case Propellants::Hypergolic: return hypergolic;
        default: return kerolox;
    }
}

// Oxygen-rich (or tetroxide-rich) gas for turbines.
constexpr double kLeanHeatCapacity = 1100.0, kLeanExponent = 0.237, kLeanTemperature = 800.0;

double Table(const double (&x)[5], const double (&y)[5], double at) {
    if (at <= x[0]) {
        return y[0];
    }
    for (int i = 1; i < 5; ++i) {
        if (at <= x[i]) {
            return y[i - 1] + (y[i] - y[i - 1]) * (at - x[i - 1]) / (x[i] - x[i - 1]);
        }
    }
    return y[4];
}

// Rao's bells: the angles where the wall leaves the throat and where it ends, for 80 % of a cone's
// length, and how they move with it.
void BellAngles(double areaRatio, double length, double& entry, double& exit) {
    static const double lnRatio[5] = {1.609, 2.303, 2.996, 3.912, 5.298};  // 5, 10, 20, 50, 200
    static const double entry80[5] = {23.0, 27.0, 30.0, 33.5, 36.5};
    static const double exit80[5] = {13.0, 10.5, 8.8, 7.3, 5.5};
    const double x = std::log(std::max(areaRatio, 1.5));
    entry = Table(lnRatio, entry80, x) + (0.8 - length) * 25.0;
    exit = std::max(1.5, Table(lnRatio, exit80, x) + (0.8 - length) * 28.0);
}

double Density(vessel::Resource resource) {
    return std::max(vessel::GetResource(resource).density, 50.0);
}

std::string Format(const char* format, double a, double b = 0.0) {
    char text[256];
    std::snprintf(text, sizeof(text), format, a, b);
    return text;
}

double Smooth(double x) {  // 0 below 0, 1 above 1
    const double t = std::clamp(x, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// J per kg of gas through a turbine.
double TurbineWork(double part, double heatCapacity, double temperature, double exponent, double ratio) {
    return part * heatCapacity * temperature * (1.0 - std::pow(ratio, -exponent));
}

double PumpPower(double flow, double pressure, double density, double part) {
    return flow * std::max(pressure - 0.3e6, 0.0) / (density * part);
}

// A turbine in the main flow: the more it expands the gas, the higher the pumps must lift it first.
// Finds the pressure ratio where its power suffices, or the one that comes closest.
template <typename Power>
void BalanceTurbine(Power powerAt, double flow, double part, double heatCapacity, double temperature, double exponent, double& ratio, double& margin) {
    ratio = 1.05;
    margin = 0.0;
    for (double r = 1.05; r < 6.0; r *= 1.01) {
        const double share = flow * TurbineWork(part, heatCapacity, temperature, exponent, r) / powerAt(r);
        if (share > margin) {
            margin = share;
            ratio = r;
        }
        if (share >= 1.0) {
            break;
        }
    }
}

double PumpSpeed(const PumpData& pump, double density) {
    const double stages = pump.dischargePressure / density > 1.2e5 ? 3.0 : 1.0;
    const double lift = std::max(pump.dischargePressure, 1e5) / density / stages;
    return std::min(0.85 * std::pow(lift, 0.75) / std::sqrt(std::max(pump.flow, 1e-3) / density), 8000.0);
}

// The wall pressure a supersonic layer still holds against (Schmucker), as a share of what is outside.
double SeparationShare(double mach) {
    return std::pow(std::max(1.88 * mach - 1.0, 1.2), -0.64);
}

}  // namespace

const char* Name(Propellants propellants) {
    switch (propellants) {
        case Propellants::Methalox: return "Methalox";
        case Propellants::Hydrolox: return "Hydrolox";
        case Propellants::Hypergolic: return "NTO / UDMH";
        default: return "Kerolox";
    }
}

const char* Name(Cycle cycle) {
    switch (cycle) {
        case Cycle::PressureFed: return "Pressure-fed";
        case Cycle::StagedCombustion: return "Staged combustion";
        case Cycle::FullFlow: return "Full-flow staged";
        case Cycle::Expander: return "Expander";
        default: return "Gas generator";
    }
}

const char* Name(Cooling cooling) {
    switch (cooling) {
        case Cooling::Ablative: return "ablative liner";
        case Cooling::Radiative: return "radiation";
        default: return "fuel in the walls";
    }
}

vessel::Resource FuelOf(Propellants propellants) {
    switch (propellants) {
        case Propellants::Methalox: return vessel::Resource::LCH4;
        case Propellants::Hydrolox: return vessel::Resource::LH2;
        case Propellants::Hypergolic: return vessel::Resource::UDMH;
        default: return vessel::Resource::RP1;
    }
}

vessel::Resource OxidiserOf(Propellants propellants) {
    return propellants == Propellants::Hypergolic ? vessel::Resource::NTO : vessel::Resource::LOX;
}

std::string MakeId(const std::string& name) {
    std::string id = "custom_";
    for (const char c : name) {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            id += c;
        } else if (c >= 'A' && c <= 'Z') {
            id += static_cast<char>(c - 'A' + 'a');
        } else if ((c == ' ' || c == '-' || c == '_') && id.back() != '_') {
            id += '_';
        }
    }
    while (id.size() > 7 && id.back() == '_') {
        id.pop_back();
    }
    return id.size() > 7 ? id : "custom_engine";
}

DesignRange MixtureRange(Propellants propellants) {
    return Pair(propellants).mixture;
}

DesignRange PressureRange(Cycle cycle) {
    switch (cycle) {
        case Cycle::PressureFed: return {0.3e6, 3.0e6, 0.9e6};
        case Cycle::StagedCombustion: return {4.0e6, 35.0e6, 18.0e6};
        case Cycle::FullFlow: return {8.0e6, 40.0e6, 28.0e6};
        case Cycle::Expander: return {1.5e6, 12.0e6, 4.5e6};
        default: return {2.0e6, 18.0e6, 10.0e6};
    }
}

void Clamp(EngineDesign& design) {
    const DesignRange mixture = MixtureRange(design.propellants), pressure = PressureRange(design.cycle);
    design.mixtureRatio = std::clamp(design.mixtureRatio, mixture.low, mixture.high);
    design.chamberPressure = std::clamp(design.chamberPressure, pressure.low, pressure.high);
    design.thrustVacuum = std::clamp(design.thrustVacuum, 1.0e3, 12.0e6);
    design.areaRatio = std::clamp(design.areaRatio, 3.0, 300.0);
    design.bellLength = std::clamp(design.bellLength, 0.6, 1.0);
    design.minThrottle = std::clamp(design.minThrottle, 0.1, 1.0);
    design.gimbalDeg = std::clamp(design.gimbalDeg, 0.0, 15.0);
    design.restarts = std::clamp(design.restarts, 0, 50);
    design.margin = std::clamp(design.margin, 0.8, 1.6);
}

bool EnginePerformance::HasImpossible() const {
    return std::any_of(problems.begin(), problems.end(), [](const Problem& p) { return p.severity == Severity::Impossible; });
}

// --- At any pressure outside -------------------------------------------------------------------

double EnginePerformance::FilledAreaRatio(double pressureShare, double ambientPressure) const {
    const double ratio = AreaRatio();
    if (pressureShare <= 0.0) {
        return 1.0;
    }
    if (ambientPressure <= 0.0) {
        return ratio;
    }
    const ExpansionPoint exit = expansion.AtAreaRatio(ratio);
    if (exit.gas.pressure * pressureShare * kLipPressure >= ambientPressure * SeparationShare(exit.mach)) {
        return ratio;
    }
    double low = 1.0, high = ratio;
    for (int i = 0; i < 24; ++i) {
        const double middle = 0.5 * (low + high);
        const ExpansionPoint at = expansion.AtAreaRatio(middle);
        const bool holds = at.gas.pressure * pressureShare * kLipPressure >= ambientPressure * SeparationShare(at.mach);
        (holds ? low : high) = middle;
    }
    return low;
}

double EnginePerformance::ThrustAt(double pressureShare, double ambientPressure) const {
    if (!expansion.IsValid() || pressureShare <= 0.0) {
        return 0.0;
    }
    const double filled = FilledAreaRatio(pressureShare, ambientPressure);
    const double vacuum = efficiency * expansion.ThrustCoefficient(filled, 0.0) * chamberPressure * pressureShare * throatArea;
    return std::max(0.0, vacuum - ambientPressure * filled * throatArea) + exhaustThrust * pressureShare;
}

double EnginePerformance::IspAt(double ambientPressure, double pressureShare) const {
    return massFlow > 0.0 && pressureShare > 0.0 ? ThrustAt(pressureShare, ambientPressure) / (massFlow * pressureShare * kGravity) : 0.0;
}

// --- The contour -------------------------------------------------------------------------------

std::vector<ContourPoint> MakeContour(const EnginePerformance& p, int bellPoints) {
    std::vector<ContourPoint> out;
    const double rt = p.throatRadius, re = p.exitRadius, ln = p.bellLength;
    if (rt <= 0.0 || re <= rt) {
        return out;
    }
    const double thetaN = p.entryAngleDeg * kDegree, thetaE = p.exitAngleDeg * kDegree;
    // Downstream of the throat: an arc of 0.382 throat radii, then a parabola to the exit; x counts from the throat down.
    const double nx = 0.382 * rt * std::sin(thetaN), nr = rt + 0.382 * rt * (1.0 - std::cos(thetaN));
    const double m1 = std::tan(thetaN), m2 = std::tan(thetaE);
    const double c1 = nr - m1 * nx, c2 = re - m2 * ln;
    double qx = (c2 - c1) / (m1 - m2), qr = (m1 * c2 - m2 * c1) / (m1 - m2);
    if (!(qx > nx && qx < ln)) {  // a very short or long bell: a plain curve
        qx = 0.5 * (nx + ln);
        qr = 0.5 * (nr + re) + 0.05 * (re - nr);
    }
    for (int i = bellPoints; i >= 0; --i) {
        const double t = double(i) / bellPoints;
        const double a = (1.0 - t) * (1.0 - t), b = 2.0 * t * (1.0 - t), c = t * t;
        out.push_back({ln - (a * nx + b * qx + c * ln), a * nr + b * qr + c * re});
    }
    for (int i = 3; i >= 0; --i) {
        const double angle = thetaN * i / 4.0;
        out.push_back({ln - 0.382 * rt * std::sin(angle), rt + 0.382 * rt * (1.0 - std::cos(angle))});
    }
    // Up into the chamber: 1.5 throat radii round, a straight cone at 38 degrees, rounded into the cylinder.
    const double cone = 38.0 * kDegree, rc = p.chamberRadius;
    const double big = 1.5 * rt, corner = 0.4 * rc;
    const double rise = rc - rt;
    double bend = cone;
    if ((big + corner) * (1.0 - std::cos(cone)) > rise) {
        bend = std::acos(std::max(0.0, 1.0 - rise / (big + corner)));
    }
    for (int i = 1; i <= 5; ++i) {
        const double angle = bend * i / 5.0;
        out.push_back({ln + big * std::sin(angle), rt + big * (1.0 - std::cos(angle))});
    }
    const double left = std::max(0.0, rise - (big + corner) * (1.0 - std::cos(bend)));
    const double z = ln + big * std::sin(bend) + left / std::tan(bend);
    for (int i = 5; i >= 0; --i) {
        const double angle = bend * i / 5.0;
        out.push_back({z + corner * (std::sin(bend) - std::sin(angle)), rc - corner * (1.0 - std::cos(angle))});
    }
    out.push_back({std::max(ln + p.chamberLength, out.back().z + 0.1 * rc), rc});
    // Drop points that coincide.
    out.erase(std::unique(out.begin(), out.end(), [](const ContourPoint& a, const ContourPoint& b) { return b.z - a.z < 1e-6; }), out.end());
    return out;
}

// --- The engine --------------------------------------------------------------------------------

EnginePerformance Evaluate(const EngineDesign& designIn) {
    EngineDesign d = designIn;
    Clamp(d);
    EnginePerformance p;
    const PairData& pair = Pair(d.propellants);
    const double pc = d.chamberPressure;
    const bool pumped = d.cycle != Cycle::PressureFed;
    const double fuelDensity = Density(FuelOf(d.propellants)), oxidiserDensity = Density(OxidiserOf(d.propellants));
    p.chamberPressure = pc;
    auto say = [&p](Severity severity, std::string text) { p.problems.push_back({severity, std::move(text)}); };

    p.expansion = Expansion(MakeReactants(d.propellants, d.mixtureRatio), pc);
    if (!p.expansion.IsValid()) {
        say(Severity::Impossible, "This mixture does not burn.");
        return p;
    }
    d.areaRatio = std::min(d.areaRatio, p.expansion.MaxAreaRatio());
    const ExpansionPoint exit = p.expansion.AtAreaRatio(d.areaRatio);
    const double cStar = p.expansion.CharacteristicVelocity();
    const double idealCoefficient = p.expansion.ThrustCoefficient(d.areaRatio, 0.0);
    BellAngles(d.areaRatio, d.bellLength, p.entryAngleDeg, p.exitAngleDeg);

    // Losses: the flow still spreads at the bell's end and rubs along its wall; an injector for deep
    // throttling mixes less well; small engines lose more.
    const double spread = 0.5 * (1.0 + std::cos(p.exitAngleDeg * kDegree)) / 0.9955;
    const double rub = 1.0 - 0.006 * (d.bellLength / 0.8 - 1.0) - 0.0016 * std::log(d.areaRatio / 40.0);
    const double deep = 1.0 - 0.035 * std::max(0.0, 0.4 - d.minThrottle);
    const double small = 1.0 - 0.012 * Smooth((std::log(2.0e5) - std::log(d.thrustVacuum)) / 4.0);
    const double fed = d.cycle == Cycle::FullFlow ? 1.004 : 1.0;
    const double baseEfficiency = pair.efficiency * spread * rub * deep * small * fed;

    const GasState& chamber = p.expansion.Chamber();
    const double gamma = chamber.gammaFrozen;
    const double viscosity = 1.184e-7 * std::sqrt(chamber.molarMass * 1e3) * std::pow(chamber.temperature, 0.6);
    const double prandtl = 4.0 * gamma / (9.0 * gamma - 5.0);
    const double recovery = 0.97 * chamber.temperature;

    if (!pumped) {
        p.cooling = d.propellants == Propellants::Hypergolic && d.thrustVacuum < 3.0e4 ? Cooling::Radiative : Cooling::Ablative;
    }
    const double conduction = 2.0e-6 * std::sqrt(d.margin);  // m^2 K/W: 0.7 mm of copper alloy
    const double hotLimit = 900.0;
    double film = 0.0, exhaustShare = 0.0;
    PumpData &f = p.fuelPump, &o = p.oxidiserPump;

    // The throat's size, the film on its wall and what the turbine takes depend on each other: go round a few times.
    for (int pass = 0; pass < 8; ++pass) {
        p.efficiency = baseEfficiency * (1.0 - (pumped ? 0.25 : 0.06) * film);
        p.throatArea = (d.thrustVacuum - p.exhaustThrust) / (p.efficiency * idealCoefficient * pc);
        const double rt = std::sqrt(p.throatArea / kPi);
        p.throatRadius = rt;

        // --- Sizes ---
        const double contraction = std::clamp(1.25 + 8.0 * std::pow(200.0 * rt, -0.6), 1.9, 6.5);
        p.chamberRadius = rt * std::sqrt(contraction);
        p.exitRadius = rt * std::sqrt(d.areaRatio);
        p.bellLength = d.bellLength * (std::sqrt(d.areaRatio) - 1.0) * rt / std::tan(15.0 * kDegree);
        const double coneLength = (p.chamberRadius - rt) / std::tan(38.0 * kDegree) + 0.6 * rt;
        const double coneVolume = kPi / 3.0 * coneLength * (rt * rt + rt * p.chamberRadius + p.chamberRadius * p.chamberRadius);
        const double cylinder = (pair.characteristicLength * p.throatArea - coneVolume) / (kPi * p.chamberRadius * p.chamberRadius);
        p.chamberLength = coneLength + std::max(cylinder, 0.35 * p.chamberRadius);

        // --- Heat at the throat (Bartz, at a wall of about 800 K) ---
        const double recoveryTerm = 1.0 + 0.5 * (gamma - 1.0);
        const double sigma = 1.0 / (std::pow(0.5 * (800.0 / chamber.temperature) * recoveryTerm + 0.5, 0.68) * std::pow(recoveryTerm, 0.12));
        const double h = 0.026 / std::pow(2.0 * rt, 0.2) * std::pow(viscosity, 0.2) * chamber.cpFrozen / std::pow(prandtl, 0.6) * std::pow(pc / cStar, 0.8) *
                         std::pow(2.0 / 1.5, 0.1) * sigma * pair.carbonLayer * 1.35;  // 1.35: hot streaks
        const double bare = h * (recovery - 800.0);
        if (p.cooling == Cooling::Regenerative) {
            // As much film as it takes to keep both sides of the wall within their limits, up to a tenth of the fuel.
            const double allowed = std::min((hotLimit - pair.coolantTemperature) / (1.0 / pair.coolantConductance + conduction),
                                            (pair.coolantLimit - pair.coolantTemperature) * pair.coolantConductance);
            film = std::clamp((1.0 - 0.95 * allowed / bare) / 6.0, 0.01, 0.10);
        } else {
            film = p.cooling == Cooling::Radiative ? 0.16 : 0.06;
        }
        p.throatHeatFlux = bare * (1.0 - 6.0 * std::min(film, 0.12));

        // The walls' heat, along the chamber and the cooled part of the bell. Big bells end in a thin skin that glows instead.
        p.cooledAreaRatio = p.cooling != Cooling::Regenerative ? 1.0
                                                               : std::min(d.areaRatio, d.cycle == Cycle::Expander ? 80.0 : d.propellants == Propellants::Hydrolox ? 85.0 : 45.0);
        double load = 2.0 * kPi * p.chamberRadius * p.chamberLength * std::pow(1.0 / contraction, 0.9) * p.throatHeatFlux;
        const double cooledRadius = rt * std::sqrt(p.cooledAreaRatio);
        for (int i = 0; i < 16; ++i) {
            const double r = rt + (cooledRadius - rt) * (i + 0.5) / 16.0;
            const double slant = (cooledRadius - rt) / 16.0 / std::sin(std::max(12.0, p.exitAngleDeg + 6.0) * kDegree);
            load += 2.0 * kPi * r * slant * p.throatHeatFlux * std::pow(rt / r, 1.8) * 0.85;
        }
        p.heatLoad = p.cooling == Cooling::Regenerative ? 0.72 * load : 0.0;  // away from the throat the layer at the wall is thicker

        // --- Flows ---
        const double chamberThrust = d.thrustVacuum - p.exhaustThrust;
        const double chamberFlow = chamberThrust / (p.efficiency * idealCoefficient * cStar);
        p.massFlow = chamberFlow / (1.0 - exhaustShare);
        p.exhaustFlow = p.massFlow - chamberFlow;
        p.fuelFlow = p.massFlow / (1.0 + d.mixtureRatio);
        p.oxidiserFlow = p.massFlow - p.fuelFlow;

        // --- Pumps and turbines ---
        const double injectorDrop = 0.2 * pc, lines = 0.05 * pc + 0.2e6;
        const double jacketDrop = p.cooling == Cooling::Regenerative ? 0.08 * pc + 0.05 * p.throatHeatFlux : 0.0;
        const double fuelEnd = pc + injectorDrop + lines + jacketDrop, oxidiserEnd = pc + injectorDrop + lines;
        const double size = Smooth((std::log(p.massFlow) - std::log(3.0)) / 6.0);  // small pumps leak
        const double fuelPart = pair.pumpEfficiencyFuel - 0.12 * (1.0 - size), oxidiserPart = 0.76 - 0.12 * (1.0 - size);
        f = PumpData();
        o = PumpData();
        f.flow = p.fuelFlow;
        o.flow = p.oxidiserFlow;
        f.dischargePressure = fuelEnd;
        o.dischargePressure = oxidiserEnd;
        p.gasPressure = 0.0;
        p.turbineMargin = 1.0;
        exhaustShare = 0.0;
        p.exhaustThrust = 0.0;
        if (d.cycle == Cycle::GasGenerator) {
            f.power = PumpPower(f.flow, fuelEnd, fuelDensity, fuelPart);
            o.power = PumpPower(o.flow, oxidiserEnd, oxidiserDensity, oxidiserPart);
            const double turbinePart = 0.60 - 0.18 * (1.0 - size);
            p.gasPressure = 0.75 * pc;
            const double ratio = std::clamp(p.gasPressure / 0.45e6, 4.0, 20.0);
            const double flow = (f.power + o.power) / TurbineWork(turbinePart, pair.richHeatCapacity, pair.richTemperature, pair.richExponent, ratio);
            f.turbineTemperature = o.turbineTemperature = pair.richTemperature;
            f.turbinePressureRatio = o.turbinePressureRatio = ratio;
            f.turbineFlow = flow * f.power / (f.power + o.power);
            o.turbineFlow = flow - f.turbineFlow;
            exhaustShare = std::min(flow / p.massFlow, 0.35);
            p.turbineMargin = exhaustShare < 0.3 ? 1.0 : 0.3 * p.massFlow / flow;
            // What comes out of the turbine still pushes a little.
            const double left = pair.richTemperature * (1.0 - turbinePart * (1.0 - std::pow(ratio, -pair.richExponent)));
            const double velocity = 0.8 * std::sqrt(2.0 * pair.richHeatCapacity * left * (1.0 - std::pow(3.0, -pair.richExponent)));
            p.exhaustThrust = exhaustShare * p.massFlow * velocity;
        } else if (d.cycle == Cycle::StagedCombustion) {
            const bool lean = pair.oxidiserRich;
            auto at = [&](double ratio) {
                p.gasPressure = 1.12 * pc * ratio;
                const double hot = p.gasPressure * 1.15 + lines;
                // The propellant that goes through the preburner must reach its pressure; of the other, only a little.
                if (lean) {
                    o.dischargePressure = hot;
                    f.power = PumpPower(f.flow, fuelEnd, fuelDensity, fuelPart) + PumpPower(0.06 * f.flow, hot * 1.1, fuelDensity, fuelPart);
                    o.power = PumpPower(o.flow, hot, oxidiserDensity, oxidiserPart);
                } else {
                    f.dischargePressure = hot + jacketDrop * 0.6;
                    f.power = PumpPower(f.flow, f.dischargePressure, fuelDensity, fuelPart);
                    o.power = PumpPower(o.flow, oxidiserEnd, oxidiserDensity, oxidiserPart) + PumpPower(0.12 * o.flow, hot * 1.1, oxidiserDensity, oxidiserPart);
                }
                return f.power + o.power;
            };
            const double flow = lean ? p.oxidiserFlow * 1.018 : p.fuelFlow * (1.0 + pair.richShare);
            const double temperature = lean ? kLeanTemperature : pair.richTemperature;
            double ratio = 1.0;
            BalanceTurbine(at, flow, 0.78 - 0.1 * (1.0 - size), lean ? kLeanHeatCapacity : pair.richHeatCapacity, temperature, lean ? kLeanExponent : pair.richExponent, ratio,
                           p.turbineMargin);
            at(ratio);
            f.turbineTemperature = o.turbineTemperature = temperature;
            f.turbinePressureRatio = o.turbinePressureRatio = ratio;
            f.turbineFlow = o.turbineFlow = flow;
        } else if (d.cycle == Cycle::FullFlow) {
            auto fuelAt = [&](double ratio) {
                f.dischargePressure = 1.12 * pc * ratio * 1.15 + lines + jacketDrop;
                f.power = PumpPower(f.flow, f.dischargePressure, fuelDensity, fuelPart);
                return f.power;
            };
            auto oxidiserAt = [&](double ratio) {
                o.dischargePressure = 1.12 * pc * ratio * 1.15 + lines;
                o.power = PumpPower(o.flow, o.dischargePressure, oxidiserDensity, oxidiserPart);
                return o.power;
            };
            const double turbinePart = 0.77 - 0.1 * (1.0 - size);
            double fuelMargin = 0.0, oxidiserMargin = 0.0;
            f.turbineFlow = p.fuelFlow * (1.0 + pair.richShare);
            o.turbineFlow = p.oxidiserFlow * 0.97;
            f.turbineTemperature = pair.richTemperature * 0.98;
            o.turbineTemperature = kLeanTemperature;
            BalanceTurbine(fuelAt, f.turbineFlow, turbinePart, pair.richHeatCapacity, f.turbineTemperature, pair.richExponent, f.turbinePressureRatio, fuelMargin);
            BalanceTurbine(oxidiserAt, o.turbineFlow, turbinePart, kLeanHeatCapacity, o.turbineTemperature, kLeanExponent, o.turbinePressureRatio, oxidiserMargin);
            fuelAt(f.turbinePressureRatio);
            oxidiserAt(o.turbinePressureRatio);
            p.gasPressure = 1.12 * pc * std::max(f.turbinePressureRatio, o.turbinePressureRatio);
            p.turbineMargin = std::min(fuelMargin, oxidiserMargin);
        } else if (d.cycle == Cycle::Expander) {
            auto at = [&](double ratio) {
                p.gasPressure = 1.12 * pc * ratio;
                f.dischargePressure = p.gasPressure + jacketDrop + lines;
                f.power = PumpPower(f.flow, f.dischargePressure, fuelDensity, fuelPart);
                o.power = PumpPower(o.flow, o.dischargePressure, oxidiserDensity, oxidiserPart);
                return f.power + o.power;
            };
            const double temperature = std::min(0.35 * pair.coolantTemperature + p.heatLoad / (p.fuelFlow * pair.fuelHeatCapacity), 700.0);
            double ratio = 1.0;
            f.turbineFlow = o.turbineFlow = 0.95 * p.fuelFlow;
            BalanceTurbine(at, f.turbineFlow, 0.74 - 0.1 * (1.0 - size), pair.fuelHeatCapacity, temperature, pair.fuelExponent, ratio, p.turbineMargin);
            at(ratio);
            f.turbineTemperature = o.turbineTemperature = temperature;
            f.turbinePressureRatio = o.turbinePressureRatio = ratio;
        }
        if (pumped) {
            f.speed = PumpSpeed(f, fuelDensity);
            o.speed = PumpSpeed(o, oxidiserDensity);
        }
    }
    p.filmCooling = film;
    if (p.cooling == Cooling::Regenerative) {
        p.wallTemperature = pair.coolantTemperature + p.throatHeatFlux * (1.0 / pair.coolantConductance + conduction);
        p.wallLimit = hotLimit;
    } else if (p.cooling == Cooling::Radiative) {
        // Where the film leaves off, the metal gets rid of the heat by glowing.
        p.wallTemperature = std::min(2400.0, std::pow(0.2 * p.throatHeatFlux / (0.8 * kStefanBoltzmann), 0.25));
        p.wallLimit = 1900.0;
    } else {
        p.wallTemperature = 1700.0 + 0.4e-4 * p.throatHeatFlux;
        p.wallLimit = 2600.0;
    }

    p.exitPressure = exit.gas.pressure;
    p.exitTemperature = exit.gas.temperature;
    p.exitVelocity = exit.velocity;
    p.exitMach = exit.mach;
    p.separationPressure = exit.gas.pressure * kLipPressure / SeparationShare(exit.mach);
    if (p.cooledAreaRatio < d.areaRatio) {
        const double from = std::max(p.cooledAreaRatio, 12.0);
        const double q = p.throatHeatFlux * std::pow(1.0 / from, 0.9) * 0.35;
        p.nozzleTemperature = std::clamp(std::pow(q / (2.0 * 0.85 * kStefanBoltzmann), 0.25), 900.0, 1600.0);
    }
    p.ispVacuum = p.IspAt(0.0);
    p.ispSeaLevel = p.IspAt(kSeaLevel);
    p.thrustSeaLevel = p.ThrustAt(1.0, kSeaLevel);

    // --- Mass ---
    const double mega = pc / 1e6;
    const double strong = 0.4 + 0.7 * d.margin;
    const double compact = d.cycle == Cycle::FullFlow ? 0.62 : 1.0;  // pumps and preburners in one block on top
    const double faceArea = kPi * p.chamberRadius * p.chamberRadius, chamberWall = 2.0 * kPi * p.chamberRadius * p.chamberLength;
    MassBreakdown& m = p.mass;
    m.injector = strong * faceArea * 260.0 * std::sqrt(mega) * (d.minThrottle < 0.4 ? 1.4 : 1.0) + 2.0;
    m.chamber = strong * (chamberWall * (p.cooling == Cooling::Regenerative ? 40.0 + 62.0 * mega * p.chamberRadius : p.cooling == Cooling::Ablative ? 75.0 : 25.0) + 2.0);
    const std::vector<ContourPoint> contour = MakeContour(p);
    for (size_t i = 1; i < contour.size() && contour[i].z <= p.bellLength + 1e-9; ++i) {
        const ContourPoint &a = contour[i - 1], &b = contour[i];
        const double skin = kPi * (a.radius + b.radius) * std::hypot(a.radius - b.radius, a.z - b.z);
        const double ratio = std::pow(0.5 * (a.radius + b.radius) / p.throatRadius, 2.0);
        const double cooled = 12.0 + 1.1 * mega * std::pow(p.exitRadius / 0.6, 0.35);
        const double thin = p.cooling == Cooling::Ablative && ratio < 12.0 ? 40.0 : 7.0 + 2.0 * p.exitRadius;
        m.bell += strong * skin * (ratio <= p.cooledAreaRatio ? cooled : thin);
    }
    const double megawatts = (f.power + o.power) / 1e6;
    const double pumpPressure = std::max(f.dischargePressure, o.dischargePressure) / 1e6;
    if (pumped) {
        m.turbopumps = strong * compact * (24.0 * (std::pow(f.power / 1e6, 0.7) + std::pow(o.power / 1e6, 0.7)) + 4.0);
        if (d.cycle == Cycle::GasGenerator) {
            m.gasSource = strong * (5.0 + 3.2 * p.exhaustFlow);
        } else if (d.cycle != Cycle::Expander) {
            // Preburners and the hot gas manifold.
            const double gasFlow = d.cycle == Cycle::FullFlow ? f.turbineFlow + o.turbineFlow : f.turbineFlow;
            m.gasSource = strong * compact * (6.0 + 0.0115 * gasFlow * mega * std::sqrt(p.gasPressure / pc));
        }
    }
    const double volumeFlow = p.fuelFlow / fuelDensity + p.oxidiserFlow / oxidiserDensity;
    m.plumbing = strong * compact * (4.0 + 420.0 * std::pow(volumeFlow, 0.85) * (0.75 + 0.022 * pumpPressure));
    m.mount = 3.0 + 2.4e-5 * d.thrustVacuum * strong * (1.0 + 0.03 * d.gimbalDeg);
    m.controls = 10.0 + 4.0 * std::sqrt(d.thrustVacuum / 1e5) + (pair.selfIgniting ? 0.0 : (2.0 + 3.0e-6 * d.thrustVacuum) * d.restarts * 0.5);

    p.headLength = 0.12 + 1.15 * p.chamberRadius + (pumped ? 0.1 * std::cbrt(std::max(megawatts, 0.02)) : 0.0);

    // --- What may go wrong ---
    p.burnThroughRisk = Smooth((p.wallTemperature / p.wallLimit / std::pow(d.margin, 0.25) - 0.96) / 0.35);
    if (pumped) {
        const double pushed = 0.5 * (p.gasPressure / 70.0e6 + pumpPressure / 110.0) * (std::max(f.turbineTemperature, o.turbineTemperature) > 950.0 ? 1.1 : 1.0);
        p.turbineRisk = Smooth((pushed / std::pow(d.margin, 0.7) - 0.6) / 0.8);
    }
    // Big chambers of heavy fuels ring; a low throttle loosens the injector.
    const double ring = p.chamberRadius / (d.propellants == Propellants::Hydrolox ? 0.9 : 0.55) * std::sqrt(mega / 10.0);
    p.instabilityRisk = Smooth((0.9 * ring + 0.8 * std::max(0.0, 0.35 - d.minThrottle) - 0.55) / std::pow(d.margin, 0.5));
    p.hardStartRisk = pair.selfIgniting ? 0.0 : 0.12 * std::clamp(1.4 - d.margin, 0.0, 0.6);
    const double wear = 0.5 * p.burnThroughRisk + 0.8 * p.turbineRisk;
    const double base = p.cooling == Cooling::Ablative ? 550.0 : p.cooling == Cooling::Radiative ? 1500.0 : 520.0;
    p.ratedBurnTime = std::round(base * std::pow(d.margin, 1.5) * std::max(0.15, 1.0 - wear) / 10.0) * 10.0;
    const double large = std::sqrt(d.thrustVacuum / 1e6);
    double skill = 1.0;
    switch (d.cycle) {
        case Cycle::PressureFed: p.startTime = 0.35; skill = 0.6; break;
        case Cycle::StagedCombustion: p.startTime = 2.2 + 0.5 * large; skill = 1.8; break;
        case Cycle::FullFlow: p.startTime = 2.0 + 0.4 * large; skill = 2.2; break;
        case Cycle::Expander: p.startTime = 2.4; skill = 1.6; break;
        default: p.startTime = 1.4 + 0.35 * large; break;
    }
    p.cost = 0.35 * skill * std::pow(m.Total() / 100.0, 0.75) * (0.7 + 0.3 * d.margin) * (1.0 + mega / 60.0) * (d.propellants == Propellants::Hydrolox ? 1.5 : 1.0);

    // --- Saying so ---
    if (d.cycle == Cycle::Expander && (d.propellants == Propellants::Kerolox || d.propellants == Propellants::Hypergolic)) {
        say(Severity::Impossible, std::string("An expander needs a fuel that boils in the walls: ") + (d.propellants == Propellants::Kerolox ? "kerosene turns to tar there." : "UDMH breaks up there."));
    } else if (p.turbineMargin < 1.0) {
        say(Severity::Impossible, d.cycle == Cycle::Expander ? Format("The walls warm the fuel too little: the turbines make %.0f %% of the power the pumps need. Try less thrust or pressure.", p.turbineMargin * 100.0)
                                                             : Format("The turbines make only %.0f %% of the power the pumps need. Try less chamber pressure.", p.turbineMargin * 100.0));
    }
    if (!pumped && pc > 1.5e6) {
        say(Severity::Risk, Format("The tanks would have to hold %.0f bar and weigh a lot (not counted here).", o.dischargePressure / 1e5));
    }
    if (p.exhaustFlow > 0.06 * p.massFlow) {
        say(Severity::Note, Format("%.1f %% of the propellant only drives the turbines: staged combustion would burn it.", 100.0 * p.exhaustFlow / p.massFlow));
    }
    if (d.mixtureRatio > StoichiometricRatio(d.propellants) * 0.97) {
        say(Severity::Risk, "Nearly all the fuel burns: hot, and free oxygen attacks the walls.");
    }
    if (p.burnThroughRisk > 0.02) {
        say(Severity::Risk, Format("The throat's wall reaches %.0f K; it is good for %.0f K.", p.wallTemperature, p.wallLimit));
    } else if (p.filmCooling > 0.05 && p.cooling == Cooling::Regenerative) {
        say(Severity::Note, Format("%.1f %% of the fuel has to film the walls, which costs Isp.", p.filmCooling * 100.0));
    }
    if (p.turbineRisk > 0.15) {
        say(Severity::Risk, Format("The turbopumps are pushed hard: %.0f bar behind them.", pumpPressure * 10.0));
    }
    if (p.instabilityRisk > 0.15) {
        say(Severity::Risk, "The flame may start to ring in so big a chamber, or at so low a throttle.");
    }
    if (p.separationPressure < 0.35 * kSeaLevel) {
        say(Severity::Risk, "For space only: in thick air the flow tears off the bell's wall and shakes it to pieces.");
    } else if (p.separationPressure < kSeaLevel) {
        say(Severity::Note, "At sea level the flow tears off the bell's wall: rough, and weak.");
    } else if (p.FilledAreaRatio(d.minThrottle, kSeaLevel) < d.areaRatio * 0.999) {
        say(Severity::Note, "Throttled right down at sea level, the flow leaves the bell's wall.");
    }
    if (p.exitRadius > 3.5) {
        say(Severity::Impossible, Format("The bell is %.1f m across: no shop can make one over 7 m. Try less thrust or expansion, or more pressure.", 2.0 * p.exitRadius));
    } else if (p.exitRadius > 2.5) {
        say(Severity::Note, Format("The bell is %.1f m across.", 2.0 * p.exitRadius));
    }
    p.possible = !p.HasImpossible();
    return p;
}

// --- As a part ---------------------------------------------------------------------------------

double GimbalSize(const EnginePerformance& p) {
    return std::max(0.035 + 0.28 * p.chamberRadius, 0.05);
}

double PivotDepth(const EngineDesign& design, const EnginePerformance& p) {
    return 0.022 + 1.0e-8 * design.thrustVacuum + 0.75 * GimbalSize(p);
}

vessel::PartDefinition MakePart(const EngineDesign& design, const EnginePerformance& p) {
    vessel::PartDefinition part;
    part.id = design.id.empty() ? MakeId(design.name) : design.id;
    part.name = design.name;
    part.category = "Propulsion";
    char text[320];
    std::snprintf(text, sizeof(text), "%s, %s: %.0f kN and Isp %.0f s in vacuum, %.0f kN and %.0f s at sea level. From the Engine Lab%s.", Name(design.propellants), Name(design.cycle),
                  design.thrustVacuum / 1e3, p.ispVacuum, p.thrustSeaLevel / 1e3, p.ispSeaLevel, design.tested ? ", tested" : "");
    part.description = text;
    part.dryMass = std::round(p.mass.Total());
    part.color[0] = part.color[1] = 0.28f;
    part.color[2] = 0.3f;
    part.finish = "metal";
    const double half = 0.5 * p.Length();
    const double wall = 0.02 + 0.02 * p.exitRadius;
    for (const ContourPoint& point : MakeContour(p, 5)) {
        // The throat's arc and the chamber's corner say nothing to a hull this rough.
        const double z = point.z - half;
        if (part.profile.empty() || z - part.profile.back().z > 0.04 * p.Length()) {
            part.profile.push_back({z, point.radius + wall});
        }
    }
    const double head = std::max(p.chamberRadius * 1.3, 0.12);
    part.profile.back() = {p.bellLength + p.chamberLength - half, head};
    part.profile.push_back({half, head * 0.7});
    const double size = 2.0 * std::max(p.exitRadius, head);
    part.nodes.push_back({"top", astro::Vec3d(0.0, 0.0, half), astro::Vec3d(0.0, 0.0, 1.0), size});
    part.nodes.push_back({"bottom", astro::Vec3d(0.0, 0.0, -half), astro::Vec3d(0.0, 0.0, -1.0), size});

    vessel::EngineModule engine;
    engine.thrustVacuum = design.thrustVacuum;
    engine.ispVacuum = p.ispVacuum;
    engine.ispSeaLevel = p.ispSeaLevel;
    const double oxidiser = design.mixtureRatio / (1.0 + design.mixtureRatio);
    engine.propellants = {{OxidiserOf(design.propellants), oxidiser}, {FuelOf(design.propellants), 1.0 - oxidiser}};
    engine.minThrottle = design.minThrottle;
    engine.throttleable = true;
    engine.gimbalDeg = design.gimbalDeg;
    engine.thrustPoint = astro::Vec3d(0.0, 0.0, -half);
    engine.nozzleRadius = p.exitRadius;
    engine.nozzleTemperature = p.nozzleTemperature;
    engine.gimbalZ = half - PivotDepth(design, p);
    part.engine = engine;
    return part;
}

const std::vector<EngineDesign>& Presets() {
    static const std::vector<EngineDesign> presets = [] {
        std::vector<EngineDesign> out;
        auto add = [&out](const char* name, Propellants propellants, Cycle cycle, double kilonewtons, double bar, double mixture, double ratio, double throttle, double gimbal,
                          int restarts, double margin) {
            EngineDesign d;
            d.name = name;
            d.id = MakeId(name);
            d.propellants = propellants;
            d.cycle = cycle;
            d.thrustVacuum = kilonewtons * 1e3;
            d.chamberPressure = bar * 1e5;
            d.mixtureRatio = mixture;
            d.areaRatio = ratio;
            d.minThrottle = throttle;
            d.gimbalDeg = gimbal;
            d.restarts = restarts;
            d.margin = margin;
            out.push_back(d);
        };
        add("Kestrel Booster", Propellants::Kerolox, Cycle::GasGenerator, 950, 100, 2.4, 16, 0.5, 5, 2, 1.0);
        add("Tern Vacuum", Propellants::Kerolox, Cycle::GasGenerator, 980, 97, 2.4, 150, 0.5, 5, 4, 1.0);
        add("Anvil 400", Propellants::Kerolox, Cycle::StagedCombustion, 4150, 255, 2.7, 36, 0.5, 8, 0, 1.1);
        add("Swift 250", Propellants::Methalox, Cycle::FullFlow, 2500, 290, 3.6, 34, 0.4, 12, 3, 1.0);
        add("Heron", Propellants::Hydrolox, Cycle::StagedCombustion, 2280, 205, 6.0, 69, 0.65, 10, 0, 1.2);
        add("Plover", Propellants::Hydrolox, Cycle::Expander, 110, 42, 5.8, 130, 0.5, 4, 10, 1.0);
        add("Goliath", Propellants::Kerolox, Cycle::GasGenerator, 7700, 70, 2.3, 16, 0.9, 6, 0, 1.2);
        add("Limpet", Propellants::Hypergolic, Cycle::PressureFed, 45, 8, 1.9, 48, 0.12, 6, 20, 1.0);
        return out;
    }();
    return presets;
}

}  // namespace rocket
