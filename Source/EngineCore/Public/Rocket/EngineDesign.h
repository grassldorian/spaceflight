// EngineCore: a liquid rocket engine worked out from the numbers a designer picks. The gas comes
// from Thermo; pumps and turbines are balanced per cycle, the throat's heat follows Bartz's
// equation, and the masses are sums of components fitted to some twenty real engines.
// SI units: N, Pa, K, kg, m, W, s.
#pragma once

#include "Rocket/Thermo.h"

#include "Vessel/PartDefinition.h"

#include <string>
#include <vector>

namespace rocket {

enum class Cycle : int {
    PressureFed = 0,   // the tanks' pressure feeds it
    GasGenerator,      // a little propellant drives the turbine and is thrown away
    StagedCombustion,  // all of one propellant goes through the turbine, then burns in the chamber
    FullFlow,          // both do, each through its own turbine
    Expander,          // fuel warmed in the chamber's walls drives the turbine
    Count
};

enum class Cooling : int {
    Regenerative = 0,  // fuel flows through the walls
    Ablative,          // a liner that chars away
    Radiative,         // a refractory metal that glows
};

struct EngineDesign {
    std::string id;    // "custom_..." (letters, digits, underscores)
    std::string name;
    Propellants propellants = Propellants::Kerolox;
    Cycle cycle = Cycle::GasGenerator;
    double thrustVacuum = 1.0e6;
    double chamberPressure = 10.0e6;
    double mixtureRatio = 2.4;   // oxidiser to fuel, by mass
    double areaRatio = 16.0;     // of the nozzle's exit to its throat
    double bellLength = 0.8;     // as a share of a 15 degree cone's
    double minThrottle = 0.6;
    double gimbalDeg = 5.0;
    int restarts = 1;
    double margin = 1.0;         // of strength: 0.8 light and short-lived, 1.6 heavy and lasting
    bool tested = false;         // has run its rated time on the stand
};

enum class Severity : int { Note = 0, Risk, Impossible };

struct Problem {
    Severity severity = Severity::Note;
    std::string text;
};

// In kg.
struct MassBreakdown {
    double injector = 0.0, chamber = 0.0, bell = 0.0, turbopumps = 0.0, gasSource = 0.0;
    double plumbing = 0.0, mount = 0.0, controls = 0.0;
    double Total() const { return injector + chamber + bell + turbopumps + gasSource + plumbing + mount + controls; }
};

struct PumpData {
    double flow = 0.0;              // kg/s
    double dischargePressure = 0.0;
    double power = 0.0;
    double turbineTemperature = 0.0;
    double turbinePressureRatio = 1.0;
    double turbineFlow = 0.0;       // kg/s
    double speed = 0.0;             // rad/s
};

// A point of the inner wall: z from the exit (0) up to the injector, and the radius there.
struct ContourPoint {
    double z = 0.0, radius = 0.0;
};

struct EnginePerformance {
    bool possible = false;
    std::vector<Problem> problems;

    Expansion expansion;
    double chamberPressure = 0.0;   // as designed
    double efficiency = 0.0;        // of the chamber and bell, against the ideal
    double ispVacuum = 0.0, ispSeaLevel = 0.0;
    double thrustSeaLevel = 0.0;
    double massFlow = 0.0, oxidiserFlow = 0.0, fuelFlow = 0.0;
    double exhaustFlow = 0.0;       // of them, through the gas generator and overboard
    double exhaustThrust = 0.0;     // N, what that still gives
    double exitPressure = 0.0, exitTemperature = 0.0, exitVelocity = 0.0, exitMach = 0.0;
    double separationPressure = 0.0;  // Pa outside, above which the flow leaves the bell's wall

    // Sizes
    double throatRadius = 0.0, throatArea = 0.0, chamberRadius = 0.0, chamberLength = 0.0, exitRadius = 0.0, bellLength = 0.0;
    double headLength = 0.0;        // from the injector's face up to the gimbal's top
    double entryAngleDeg = 0.0, exitAngleDeg = 0.0;
    double cooledAreaRatio = 0.0;   // the bell is cooled by fuel down to there
    double Length() const { return bellLength + chamberLength + headLength; }

    PumpData fuelPump, oxidiserPump;
    double gasPressure = 0.0;       // Pa in the gas generator or preburners
    double turbineMargin = 1.0;     // power there is to power needed; below 1 it cannot run

    Cooling cooling = Cooling::Regenerative;
    double throatHeatFlux = 0.0;    // W/m^2, after film cooling
    double heatLoad = 0.0;          // W into the coolant
    double wallTemperature = 0.0;   // K, hot side at the throat
    double wallLimit = 0.0;
    double filmCooling = 0.0;       // share of the fuel sprayed along the wall
    double nozzleTemperature = 0.0; // K its uncooled end glows at (0: none)

    MassBreakdown mass;
    double cost = 0.0;              // million
    double ratedBurnTime = 0.0;     // s it may run in one go
    double startTime = 0.0;         // s from the command to full thrust
    // What may go wrong on the stand, 0 (hardly) to 1 (soon).
    double burnThroughRisk = 0.0, turbineRisk = 0.0, instabilityRisk = 0.0, hardStartRisk = 0.0;

    // At a share of the chamber pressure, in air of that pressure.
    ENGINECORE_API double ThrustAt(double pressureShare, double ambientPressure) const;
    ENGINECORE_API double IspAt(double ambientPressure, double pressureShare = 1.0) const;
    // Where the flow leaves the wall: the area ratio it still fills (the exit's, when it fills it all).
    ENGINECORE_API double FilledAreaRatio(double pressureShare, double ambientPressure) const;
    double AreaRatio() const { return throatRadius > 0.0 ? exitRadius * exitRadius / (throatRadius * throatRadius) : 1.0; }
    ENGINECORE_API bool HasImpossible() const;
};

// Ranges the designer may pick from.
struct DesignRange {
    double low = 0.0, high = 1.0, usual = 0.5;
};
ENGINECORE_API DesignRange MixtureRange(Propellants propellants);
ENGINECORE_API DesignRange PressureRange(Cycle cycle);
// Puts every number inside its range. An unusable pair of cycle and propellants stays: Evaluate says so.
ENGINECORE_API void Clamp(EngineDesign& design);

ENGINECORE_API EnginePerformance Evaluate(const EngineDesign& design);

// The inner wall from the exit to the injector's face.
ENGINECORE_API std::vector<ContourPoint> MakeContour(const EnginePerformance& performance, int bellPoints = 28);

// How far below the engine's top it swings about, and the size of the gimbal there.
ENGINECORE_API double PivotDepth(const EngineDesign& design, const EnginePerformance& performance);
ENGINECORE_API double GimbalSize(const EnginePerformance& performance);
// The part the vehicle editor offers: its axis is z, the gimbal's top and the exit at +-half its length.
ENGINECORE_API vessel::PartDefinition MakePart(const EngineDesign& design, const EnginePerformance& performance);

// Engines to start from.
ENGINECORE_API const std::vector<EngineDesign>& Presets();

ENGINECORE_API const char* Name(Propellants propellants);
ENGINECORE_API const char* Name(Cycle cycle);
ENGINECORE_API const char* Name(Cooling cooling);
ENGINECORE_API vessel::Resource FuelOf(Propellants propellants);
ENGINECORE_API vessel::Resource OxidiserOf(Propellants propellants);
// "custom_" and the name in lower case, without odd characters.
ENGINECORE_API std::string MakeId(const std::string& name);

}  // namespace rocket
