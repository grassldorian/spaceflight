// EngineCore: what burning propellants give. A small version of what NASA's CEA does:
// the chemical equilibrium of hydrogen, oxygen, carbon and nitrogen gases (Gibbs energy
// minimised with element potentials, after Gordon and McBride, NASA RP-1311) from the
// NASA 7-coefficient polynomials of GRI-Mech 3.0. Pressures in Pa, temperatures in K,
// energies in J/kg, per kg of propellant.
#pragma once

#include "Rocket/RocketApi.h"

#include <array>
#include <vector>

namespace rocket {

enum class Propellants : int {
    Kerolox = 0,  // LOX + RP-1
    Methalox,     // LOX + liquid methane
    Hydrolox,     // LOX + liquid hydrogen
    Hypergolic,   // NTO + UDMH, lights by itself
    Count
};

enum Species : int { kH2, kH, kO2, kO, kOH, kH2O, kCO, kCO2, kN2, kN, kNO, kCH4, kSpeciesCount };

// Moles of each element per kg of propellant, and what it brings along (J/kg).
struct Reactants {
    double hydrogen = 0.0, oxygen = 0.0, carbon = 0.0, nitrogen = 0.0;
    double enthalpy = 0.0;
};
// mixtureRatio: kg of oxidiser per kg of fuel.
ENGINECORE_API Reactants MakeReactants(Propellants propellants, double mixtureRatio);
// The ratio that would burn everything.
ENGINECORE_API double StoichiometricRatio(Propellants propellants);

struct GasState {
    double temperature = 0.0;
    double pressure = 0.0;
    double enthalpy = 0.0;     // J/kg
    double entropy = 0.0;      // J/(kg K)
    double cpFrozen = 0.0;     // J/(kg K)
    double gammaFrozen = 0.0;
    double molarMass = 0.0;    // kg/mol
    double density = 0.0;      // kg/m^3
    std::array<double, kSpeciesCount> moles{};  // mol/kg
    bool converged = false;

    double MoleFraction(Species species) const { return moles[species] * molarMass; }
};

// Equilibrium at a given temperature and pressure; guess: a state close by, to start from.
ENGINECORE_API GasState EquilibriumTP(const Reactants& reactants, double temperature, double pressure, const GasState* guess = nullptr);
// The flame: equilibrium at the reactants' enthalpy.
ENGINECORE_API GasState Combust(const Reactants& reactants, double pressure);

// A gas expanding without losses from the chamber, its composition changing as it cools.
struct ExpansionPoint {
    GasState gas;
    double velocity = 0.0;   // m/s
    double mach = 0.0;       // with the frozen speed of sound
    double massFlux = 0.0;   // kg/(s m^2)
    double areaRatio = 0.0;  // to the throat
};

class Expansion {
public:
    Expansion() = default;
    // lowestPressure: where to stop, as a share of the chamber's.
    ENGINECORE_API Expansion(const Reactants& reactants, double chamberPressure, double lowestPressure = 2.0e-5);

    bool IsValid() const { return points_.size() > 8 && characteristicVelocity_ > 0.0; }
    const GasState& Chamber() const { return points_.front().gas; }
    const ExpansionPoint& Throat() const { return throat_; }
    double CharacteristicVelocity() const { return characteristicVelocity_; }  // c*, m/s
    // The supersonic flow where the nozzle is that many times as wide as the throat (area).
    ENGINECORE_API ExpansionPoint AtAreaRatio(double ratio) const;
    // Thrust per chamber pressure and throat area at that area ratio and ambient pressure.
    ENGINECORE_API double ThrustCoefficient(double ratio, double ambientPressure) const;
    double MaxAreaRatio() const { return points_.empty() ? 1.0 : points_.back().areaRatio; }

private:
    std::vector<ExpansionPoint> points_;
    ExpansionPoint throat_;
    size_t throatIndex_ = 0;  // the first point past it
    double characteristicVelocity_ = 0.0;
};

}  // namespace rocket
