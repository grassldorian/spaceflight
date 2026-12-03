#include "Rocket/Thermo.h"

#include <algorithm>
#include <cmath>

namespace rocket {
namespace {

constexpr double kGasConstant = 8.31446261815324;  // J/(mol K)
constexpr double kAtmosphere = 101325.0;           // the polynomials' reference pressure, Pa
constexpr double kMidTemperature = 1000.0;

struct SpeciesData {
    int h, o, c, n;
    double high[7];  // 1000 K and up
    double low[7];
};

// GRI-Mech 3.0 thermodynamics: cp/R = a0 + a1 T + ... + a4 T^4, with a5 and a6 the constants of
// enthalpy and entropy.
const SpeciesData kData[kSpeciesCount] = {
    // H2
    {2, 0, 0, 0,
     {3.33727920e+00, -4.94024731e-05, 4.99456778e-07, -1.79566394e-10, 2.00255376e-14, -9.50158922e+02, -3.20502331e+00},
     {2.34433112e+00, 7.98052075e-03, -1.94781510e-05, 2.01572094e-08, -7.37611761e-12, -9.17935173e+02, 6.83010238e-01}},
    // H
    {1, 0, 0, 0,
     {2.50000001e+00, -2.30842973e-11, 1.61561948e-14, -4.73515235e-18, 4.98197357e-22, 2.54736599e+04, -4.46682914e-01},
     {2.50000000e+00, 7.05332819e-13, -1.99591964e-15, 2.30081632e-18, -9.27732332e-22, 2.54736599e+04, -4.46682853e-01}},
    // O2
    {0, 2, 0, 0,
     {3.28253784e+00, 1.48308754e-03, -7.57966669e-07, 2.09470555e-10, -2.16717794e-14, -1.08845772e+03, 5.45323129e+00},
     {3.78245636e+00, -2.99673416e-03, 9.84730201e-06, -9.68129509e-09, 3.24372837e-12, -1.06394356e+03, 3.65767573e+00}},
    // O
    {0, 1, 0, 0,
     {2.56942078e+00, -8.59741137e-05, 4.19484589e-08, -1.00177799e-11, 1.22833691e-15, 2.92175791e+04, 4.78433864e+00},
     {3.16826710e+00, -3.27931884e-03, 6.64306396e-06, -6.12806624e-09, 2.11265971e-12, 2.91222592e+04, 2.05193346e+00}},
    // OH
    {1, 1, 0, 0,
     {3.09288767e+00, 5.48429716e-04, 1.26505228e-07, -8.79461556e-11, 1.17412376e-14, 3.85865700e+03, 4.47669610e+00},
     {3.99201543e+00, -2.40131752e-03, 4.61793841e-06, -3.88113333e-09, 1.36411470e-12, 3.61508056e+03, -1.03925458e-01}},
    // H2O
    {2, 1, 0, 0,
     {3.03399249e+00, 2.17691804e-03, -1.64072518e-07, -9.70419870e-11, 1.68200992e-14, -3.00042971e+04, 4.96677010e+00},
     {4.19864056e+00, -2.03643410e-03, 6.52040211e-06, -5.48797062e-09, 1.77197817e-12, -3.02937267e+04, -8.49032208e-01}},
    // CO
    {0, 1, 1, 0,
     {2.71518561e+00, 2.06252743e-03, -9.98825771e-07, 2.30053008e-10, -2.03647716e-14, -1.41518724e+04, 7.81868772e+00},
     {3.57953347e+00, -6.10353680e-04, 1.01681433e-06, 9.07005884e-10, -9.04424499e-13, -1.43440860e+04, 3.50840928e+00}},
    // CO2
    {0, 2, 1, 0,
     {3.85746029e+00, 4.41437026e-03, -2.21481404e-06, 5.23490188e-10, -4.72084164e-14, -4.87591660e+04, 2.27163806e+00},
     {2.35677352e+00, 8.98459677e-03, -7.12356269e-06, 2.45919022e-09, -1.43699548e-13, -4.83719697e+04, 9.90105222e+00}},
    // N2
    {0, 0, 0, 2,
     {2.92664000e+00, 1.48797680e-03, -5.68476000e-07, 1.00970380e-10, -6.75335100e-15, -9.22797700e+02, 5.98052800e+00},
     {3.29867700e+00, 1.40824040e-03, -3.96322200e-06, 5.64151500e-09, -2.44485400e-12, -1.02089990e+03, 3.95037200e+00}},
    // N
    {0, 0, 0, 1,
     {2.41594290e+00, 1.74890650e-04, -1.19023690e-07, 3.02262450e-11, -2.03609820e-15, 5.61337730e+04, 4.64960960e+00},
     {2.50000000e+00, 0.0, 0.0, 0.0, 0.0, 5.61046370e+04, 4.19390870e+00}},
    // NO
    {0, 1, 0, 1,
     {3.26060560e+00, 1.19110430e-03, -4.29170480e-07, 6.94576690e-11, -4.03360990e-15, 9.92097460e+03, 6.36930270e+00},
     {4.21847630e+00, -4.63897600e-03, 1.10410220e-05, -9.33613540e-09, 2.80357700e-12, 9.84462300e+03, 2.28084640e+00}},
    // CH4
    {4, 0, 1, 0,
     {7.48514950e-02, 1.33909467e-02, -5.73285809e-06, 1.22292535e-09, -1.01815230e-13, -9.46834459e+03, 1.84373180e+01},
     {5.14987613e+00, -1.36709788e-02, 4.91800599e-05, -4.84743026e-08, 1.66693956e-11, -1.02466476e+04, -4.64130376e+00}},
};

struct Polynomial {
    double cp, h, s;  // over R; h over R T
};

// Above the polynomials' range (3500 to 6000 K) they are good enough for the few hundred kelvin needed.
Polynomial Evaluate(const SpeciesData& data, double t) {
    const double* a = t >= kMidTemperature ? data.high : data.low;
    Polynomial out;
    out.cp = a[0] + t * (a[1] + t * (a[2] + t * (a[3] + t * a[4])));
    out.h = a[0] + t * (a[1] / 2.0 + t * (a[2] / 3.0 + t * (a[3] / 4.0 + t * a[4] / 5.0))) + a[5] / t;
    out.s = a[0] * std::log(t) + t * (a[1] + t * (a[2] / 2.0 + t * (a[3] / 3.0 + t * a[4] / 4.0))) + a[6];
    return out;
}

// Solves a small linear system in place (partial pivoting). The answer replaces the right-hand side.
bool Solve(double (&m)[5][6], int size) {
    for (int column = 0; column < size; ++column) {
        int pivot = column;
        for (int row = column + 1; row < size; ++row) {
            if (std::fabs(m[row][column]) > std::fabs(m[pivot][column])) {
                pivot = row;
            }
        }
        if (std::fabs(m[pivot][column]) < 1e-300) {
            return false;
        }
        if (pivot != column) {
            for (int k = column; k <= size; ++k) {
                std::swap(m[pivot][k], m[column][k]);
            }
        }
        for (int row = 0; row < size; ++row) {
            if (row == column) {
                continue;
            }
            const double factor = m[row][column] / m[column][column];
            for (int k = column; k <= size; ++k) {
                m[row][k] -= factor * m[column][k];
            }
        }
    }
    for (int row = 0; row < size; ++row) {
        m[row][size] /= m[row][row];
    }
    return true;
}

struct Fuel {
    double h, c, n, o;        // atoms
    double molarMass;         // kg/mol
    double enthalpy;          // J/mol, in the tank
};

const Fuel& GetFuel(Propellants propellants) {
    static const Fuel rp1{1.95, 1.0, 0.0, 0.0, 13.9761e-3, -24717.0};
    static const Fuel methane{4.0, 1.0, 0.0, 0.0, 16.0425e-3, -89233.0};
    static const Fuel hydrogen{2.0, 0.0, 0.0, 0.0, 2.01588e-3, -9012.0};
    static const Fuel udmh{8.0, 2.0, 2.0, 0.0, 60.0983e-3, 48900.0};
    switch (propellants) {
        case Propellants::Methalox: return methane;
        case Propellants::Hydrolox: return hydrogen;
        case Propellants::Hypergolic: return udmh;
        default: return rp1;
    }
}

const Fuel& GetOxidiser(Propellants propellants) {
    static const Fuel lox{0.0, 0.0, 0.0, 2.0, 31.9988e-3, -12979.0};
    static const Fuel nto{0.0, 0.0, 2.0, 4.0, 92.0110e-3, -19564.0};
    return propellants == Propellants::Hypergolic ? nto : lox;
}

}  // namespace

Reactants MakeReactants(Propellants propellants, double mixtureRatio) {
    const Fuel& fuel = GetFuel(propellants);
    const Fuel& oxidiser = GetOxidiser(propellants);
    const double fuelShare = 1.0 / (1.0 + std::max(mixtureRatio, 0.0));
    const double f = fuelShare / fuel.molarMass, x = (1.0 - fuelShare) / oxidiser.molarMass;
    Reactants out;
    out.hydrogen = f * fuel.h + x * oxidiser.h;
    out.oxygen = f * fuel.o + x * oxidiser.o;
    out.carbon = f * fuel.c + x * oxidiser.c;
    out.nitrogen = f * fuel.n + x * oxidiser.n;
    out.enthalpy = f * fuel.enthalpy + x * oxidiser.enthalpy;
    return out;
}

double StoichiometricRatio(Propellants propellants) {
    const Fuel& fuel = GetFuel(propellants);
    const Fuel& oxidiser = GetOxidiser(propellants);
    const double oxygenNeeded = 0.5 * fuel.h + 2.0 * fuel.c - fuel.o;
    return oxygenNeeded / oxidiser.o * oxidiser.molarMass / fuel.molarMass;
}

GasState EquilibriumTP(const Reactants& reactants, double temperature, double pressure, const GasState* guess) {
    const double total[4] = {reactants.hydrogen, reactants.oxygen, reactants.carbon, reactants.nitrogen};
    int elements[4];
    int elementCount = 0;
    for (int e = 0; e < 4; ++e) {
        if (total[e] > 1e-9) {
            elements[elementCount++] = e;
        }
    }
    int used[kSpeciesCount];
    int usedCount = 0;
    double atoms[kSpeciesCount][4];
    double gibbs[kSpeciesCount];
    Polynomial values[kSpeciesCount];
    for (int j = 0; j < kSpeciesCount; ++j) {
        const double a[4] = {double(kData[j].h), double(kData[j].o), double(kData[j].c), double(kData[j].n)};
        bool possible = true;
        for (int e = 0; e < 4; ++e) {
            atoms[j][e] = a[e];
            possible = possible && (a[e] == 0.0 || total[e] > 1e-9);
        }
        if (possible) {
            used[usedCount++] = j;
            values[j] = Evaluate(kData[j], temperature);
            gibbs[j] = values[j].h - values[j].s + std::log(pressure / kAtmosphere);
        }
    }

    // Logarithms of the moles per kg: of each gas, and of all of them.
    double logMoles[kSpeciesCount];
    double logTotal = 0.0;
    const double start = 0.1 * (total[0] + total[1] + total[2] + total[3]) / usedCount;
    if (guess && guess->converged) {
        double sum = 0.0;
        for (int i = 0; i < usedCount; ++i) {
            logMoles[used[i]] = std::log(std::max(guess->moles[used[i]], 1e-14));
            sum += guess->moles[used[i]];
        }
        logTotal = std::log(sum);
    } else {
        for (int i = 0; i < usedCount; ++i) {
            logMoles[used[i]] = std::log(start);
        }
        logTotal = std::log(start * usedCount);
    }

    GasState out;
    out.temperature = temperature;
    out.pressure = pressure;
    const int size = elementCount + 1;
    for (int iteration = 0; iteration < 200; ++iteration) {
        double m[5][6] = {};
        const double n = std::exp(logTotal);
        double sum = 0.0, sumPotential = 0.0;
        double moles[kSpeciesCount], potential[kSpeciesCount];
        for (int i = 0; i < usedCount; ++i) {
            const int j = used[i];
            moles[j] = std::exp(logMoles[j]);
            potential[j] = gibbs[j] + logMoles[j] - logTotal;
            sum += moles[j];
            sumPotential += moles[j] * potential[j];
            for (int r = 0; r < elementCount; ++r) {
                const double ar = atoms[j][elements[r]];
                if (ar == 0.0) {
                    continue;
                }
                for (int k = 0; k < elementCount; ++k) {
                    m[r][k] += ar * atoms[j][elements[k]] * moles[j];
                }
                m[r][elementCount] += ar * moles[j];
                m[r][size] += ar * moles[j] * (potential[j] - 1.0);
            }
        }
        for (int r = 0; r < elementCount; ++r) {
            m[elementCount][r] = m[r][elementCount];
            m[r][size] += total[elements[r]];
        }
        m[elementCount][elementCount] = sum - n;
        m[elementCount][size] = n - sum + sumPotential;
        if (!Solve(m, size)) {
            break;
        }
        const double deltaTotal = m[elementCount][size];
        double delta[kSpeciesCount];
        double largest = 5.0 * std::fabs(deltaTotal);
        double step = 1.0;
        for (int i = 0; i < usedCount; ++i) {
            const int j = used[i];
            delta[j] = deltaTotal - potential[j];
            for (int k = 0; k < elementCount; ++k) {
                delta[j] += atoms[j][elements[k]] * m[k][size];
            }
            const bool trace = logMoles[j] - logTotal < -18.42;
            if (!trace) {
                largest = std::max(largest, std::fabs(delta[j]));
            } else if (delta[j] > 0.0) {
                // A trace gas must not shoot past one part in ten thousand in one go.
                const double room = -9.2103404 - (logMoles[j] - logTotal);
                const double change = delta[j] - deltaTotal;
                if (change > 0.0 && room > 0.0) {
                    step = std::min(step, std::fabs(room / change));
                }
            }
        }
        if (largest > 2.0) {
            step = std::min(step, 2.0 / largest);
        }
        double worst = 0.0;
        for (int i = 0; i < usedCount; ++i) {
            const int j = used[i];
            worst = std::max(worst, moles[j] * std::fabs(delta[j]) / sum);
            logMoles[j] = std::max(logMoles[j] + step * delta[j], -60.0);
        }
        logTotal += step * deltaTotal;
        if (step == 1.0 && worst < 1e-9 && std::fabs(deltaTotal) < 1e-9) {
            out.converged = true;
            break;
        }
    }

    double sum = 0.0, cp = 0.0;
    for (int i = 0; i < usedCount; ++i) {
        const int j = used[i];
        out.moles[j] = std::exp(logMoles[j]);
        sum += out.moles[j];
    }
    for (int i = 0; i < usedCount; ++i) {
        const int j = used[i];
        const double moles = out.moles[j];
        cp += moles * values[j].cp;
        out.enthalpy += moles * values[j].h * kGasConstant * temperature;
        out.entropy += moles * kGasConstant * (values[j].s - std::log(std::max(moles / sum, 1e-300)) - std::log(pressure / kAtmosphere));
    }
    out.cpFrozen = cp * kGasConstant;
    out.gammaFrozen = cp / (cp - sum);
    out.molarMass = 1.0 / sum;
    out.density = pressure / (sum * kGasConstant * temperature);
    return out;
}

namespace {

// Equilibrium at a pressure where f(state) = target; f rises with temperature.
template <typename F>
GasState FindTemperature(const Reactants& reactants, double pressure, double target, double guess, const GasState* near, F f) {
    double low = 200.0, high = 6000.0;
    double t = std::clamp(guess, low, high);
    GasState state = EquilibriumTP(reactants, t, pressure, near);
    for (int iteration = 0; iteration < 60; ++iteration) {
        const double error = f(state) - target;
        (error > 0.0 ? high : low) = t;
        // Slope over a small step, in equilibrium.
        const double dt = 0.5;
        const GasState beside = EquilibriumTP(reactants, t + dt, pressure, &state);
        const double slope = (f(beside) - f(state)) / dt;
        double next = slope > 0.0 ? t - error / slope : 0.5 * (low + high);
        if (!(next > low && next < high)) {
            next = 0.5 * (low + high);
        }
        const double change = next - t;
        t = next;
        state = EquilibriumTP(reactants, t, pressure, &state);
        if (std::fabs(change) < 1e-4) {
            break;
        }
    }
    return state;
}

}  // namespace

GasState Combust(const Reactants& reactants, double pressure) {
    return FindTemperature(reactants, pressure, reactants.enthalpy, 3200.0, nullptr, [](const GasState& s) { return s.enthalpy; });
}

Expansion::Expansion(const Reactants& reactants, double chamberPressure, double lowestPressure) {
    const GasState chamber = Combust(reactants, chamberPressure);
    if (!chamber.converged) {
        return;
    }
    auto finish = [&chamber](const GasState& gas) {
        ExpansionPoint point;
        point.gas = gas;
        point.velocity = std::sqrt(std::max(0.0, 2.0 * (chamber.enthalpy - gas.enthalpy)));
        point.massFlux = gas.density * point.velocity;
        point.mach = point.velocity / std::sqrt(gas.gammaFrozen * gas.pressure / gas.density);
        return point;
    };
    points_.push_back(finish(chamber));

    // Steps of pressure, finer round the throat (which is near 0.57 of the chamber's).
    double share = 1.0;
    GasState near = chamber;
    double guess = chamber.temperature;
    size_t best = 0;
    while (share > lowestPressure) {
        const double before = share;
        share *= share > 0.72 ? 0.92 : share > 0.48 ? 0.985 : 0.84;
        guess *= std::pow(share / before, 0.15);
        near = FindTemperature(reactants, chamberPressure * share, chamber.entropy, guess, &near, [](const GasState& s) { return s.entropy; });
        guess = near.temperature;
        if (near.temperature < 250.0) {
            break;  // it would be snow
        }
        points_.push_back(finish(near));
        if (points_.back().massFlux > points_[best].massFlux) {
            best = points_.size() - 1;
        }
    }
    if (best == 0 || best + 1 >= points_.size()) {
        points_.clear();
        return;
    }
    // The throat: the top of the parabola through the three points round it.
    const double x0 = std::log(points_[best - 1].gas.pressure), x1 = std::log(points_[best].gas.pressure), x2 = std::log(points_[best + 1].gas.pressure);
    const double y0 = points_[best - 1].massFlux, y1 = points_[best].massFlux, y2 = points_[best + 1].massFlux;
    const double d1 = (y1 - y0) / (x1 - x0), d2 = (y2 - y1) / (x2 - x1);
    const double curve = (d2 - d1) / (x2 - x0);
    const double top = curve < 0.0 ? 0.5 * (x0 + x1) - 0.5 * d1 / curve : x1;
    throat_ = finish(FindTemperature(reactants, std::exp(top), chamber.entropy, points_[best].gas.temperature, &points_[best].gas,
                                     [](const GasState& s) { return s.entropy; }));
    throat_.areaRatio = 1.0;
    throatIndex_ = points_[best].gas.pressure < throat_.gas.pressure ? best : best + 1;
    for (ExpansionPoint& point : points_) {
        point.areaRatio = point.massFlux > 0.0 ? throat_.massFlux / point.massFlux : 1e9;
    }
    characteristicVelocity_ = chamberPressure / throat_.massFlux;
}

ExpansionPoint Expansion::AtAreaRatio(double ratio) const {
    if (!IsValid() || ratio <= 1.0) {
        return throat_;
    }
    ExpansionPoint before = throat_;
    for (size_t i = throatIndex_; i < points_.size(); ++i) {
        const ExpansionPoint& after = points_[i];
        if (after.areaRatio >= ratio) {
            // Near the throat the area grows with the square of the pressure's change.
            const bool first = before.areaRatio <= 1.0 + 1e-9;
            const double span = std::log(after.areaRatio / before.areaRatio);
            double t = span > 0.0 ? std::log(ratio / before.areaRatio) / span : 0.0;
            t = first ? std::sqrt(t) : t;
            auto mix = [t](double a, double b) { return a + (b - a) * t; };
            auto mixLog = [t](double a, double b) { return std::exp(std::log(a) + (std::log(b) - std::log(a)) * t); };
            ExpansionPoint out = t < 0.5 ? before : after;
            out.gas.pressure = mixLog(before.gas.pressure, after.gas.pressure);
            out.gas.temperature = mixLog(before.gas.temperature, after.gas.temperature);
            out.gas.density = mixLog(before.gas.density, after.gas.density);
            out.gas.enthalpy = mix(before.gas.enthalpy, after.gas.enthalpy);
            out.gas.gammaFrozen = mix(before.gas.gammaFrozen, after.gas.gammaFrozen);
            out.gas.cpFrozen = mix(before.gas.cpFrozen, after.gas.cpFrozen);
            out.gas.molarMass = mix(before.gas.molarMass, after.gas.molarMass);
            out.velocity = mix(before.velocity, after.velocity);
            out.mach = mix(before.mach, after.mach);
            out.areaRatio = ratio;
            out.massFlux = throat_.massFlux / ratio;
            return out;
        }
        before = after;
    }
    return points_.back();
}

double Expansion::ThrustCoefficient(double ratio, double ambientPressure) const {
    const ExpansionPoint exit = AtAreaRatio(ratio);
    const double chamber = Chamber().pressure;
    return (throat_.massFlux * exit.velocity + (exit.gas.pressure - ambientPressure) * exit.areaRatio) / chamber;
}

}  // namespace rocket
