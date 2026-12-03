#include "Rocket/EngineRun.h"

#include <algorithm>
#include <cmath>

namespace rocket {
namespace {

constexpr double kGravity = 9.80665;
constexpr double kTick = 0.02;          // s
constexpr double kAmbientTemperature = 290.0;
constexpr double kWarningTime = 1.2;    // s between the first signs and the end

double Hash(std::uint32_t a, std::uint32_t b) {
    std::uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA6Bu;
    h ^= h >> 15;
    h *= 0xC2B2AE35u;
    h ^= h >> 13;
    h *= 0x27D4EB2Fu;
    h ^= h >> 16;
    return h / 4294967296.0;
}

double Approach(double value, double target, double time, double dt) {
    return target + (value - target) * std::exp(-dt / std::max(time, 1e-3));
}

double Smooth(double x) {
    const double t = std::clamp(x, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

}  // namespace

const char* Name(Failure failure) {
    switch (failure) {
        case Failure::HardStart: return "Hard start: propellant had gathered before it lit";
        case Failure::BurnThrough: return "Burn-through at the throat";
        case Failure::Turbopump: return "A turbopump burst";
        case Failure::Instability: return "The flame rang and shook the injector apart";
        case Failure::BellTorn: return "Torn flow buckled the bell";
        case Failure::WornOut: return "Worn out, far past its rated time";
        default: return "";
    }
}

EngineRun::EngineRun(const EngineDesign& design, const EnginePerformance& performance, std::uint32_t seed)
    : design_(design), performance_(performance), seed_(seed) {
    state_.wallTemperature = state_.turbineTemperature = state_.nozzleTemperature = kAmbientTemperature;
    state_.mixtureRatio = design.mixtureRatio;
}

double EngineRun::Draw(int which) const {
    return Hash(seed_, 101u + static_cast<std::uint32_t>(which));
}

double EngineRun::Noise(double rate, int which) const {  // -1..1
    const double x = state_.time * rate;
    const double cell = std::floor(x);
    const auto at = [&](double c) { return 2.0 * Hash(seed_ ^ static_cast<std::uint32_t>(which * 7919), static_cast<std::uint32_t>(static_cast<std::int64_t>(c) & 0xFFFFFFFF)) - 1.0; };
    const double t = Smooth(x - cell);
    return at(cell) * (1.0 - t) + at(cell + 1.0) * t;
}

void EngineRun::Start() {
    if (!performance_.possible || state_.phase == RunPhase::Failed || state_.phase == RunPhase::Starting || state_.phase == RunPhase::Running) {
        return;
    }
    state_.phase = RunPhase::Starting;
    state_.time = state_.burnTime = 0.0;
    state_.aborted = state_.warning = false;
    coming_ = Failure::None;
    warned_ = 0.0;
    ++starts_;
}

void EngineRun::Stop() {
    if (state_.phase == RunPhase::Starting || state_.phase == RunPhase::Running) {
        state_.phase = RunPhase::Stopping;
    }
}

void EngineRun::Fail(Failure failure) {
    state_.phase = RunPhase::Failed;
    state_.failure = failure;
    state_.warning = false;
    state_.thrust = state_.isp = state_.massFlow = 0.0;
    state_.pressureShare = state_.flame = 0.0;
}

void EngineRun::Step(double dt, double throttle, double ambientPressure, bool autoAbort) {
    double left = std::clamp(dt, 0.0, 7200.0);
    while (left > 1e-9) {
        const double part = std::min(left, kTick);
        Tick(part, throttle, ambientPressure, autoAbort);
        left -= part;
    }
}

void EngineRun::Tick(double dt, double throttle, double ambientPressure, bool autoAbort) {
    RunState& s = state_;
    const EnginePerformance& p = performance_;
    if (s.phase != RunPhase::Ready) {
        s.time += dt;
    }
    const bool pumped = design_.cycle != Cycle::PressureFed;
    const double low = design_.minThrottle;
    const double wanted = low + (1.0 - low) * std::clamp(throttle, 0.0, 1.0);

    // --- Pumps, flame and pressure ---
    const double lightTime = (pumped ? 0.42 : 0.35) * p.startTime;  // the igniters light what comes out of the injector
    if (s.phase == RunPhase::Starting) {
        s.pumpSpeed = Approach(s.pumpSpeed, s.time < lightTime ? 0.28 : std::sqrt(wanted), 0.16 * p.startTime, dt);
        if (s.time >= lightTime) {
            if (s.flame == 0.0 && Draw(10 + starts_) < 0.25 * p.hardStartRisk) {
                Fail(Failure::HardStart);
                return;
            }
            s.flame = std::min(1.0, s.flame + dt / 0.25);
        }
        const double target = s.flame * (s.time < lightTime + 0.25 * p.startTime ? 0.22 * wanted : wanted);
        s.pressureShare = Approach(s.pressureShare, target, 0.11 * p.startTime, dt);
        if (s.time > lightTime && s.pressureShare > 0.96 * wanted) {
            s.phase = RunPhase::Running;
        }
    } else if (s.phase == RunPhase::Running) {
        s.flame = 1.0;
        s.pumpSpeed = Approach(s.pumpSpeed, std::sqrt(wanted), 0.2, dt);
        s.pressureShare = Approach(s.pressureShare, wanted, pumped ? 0.22 : 0.08, dt);
    } else {
        if (s.phase == RunPhase::Failed) {
            s.pumpSpeed = Approach(s.pumpSpeed, 0.0, 0.3, dt);
        } else {
            s.pumpSpeed = Approach(s.pumpSpeed, 0.0, 0.9, dt);
            s.pressureShare = Approach(s.pressureShare, 0.0, pumped ? 0.22 : 0.1, dt);
            s.flame = std::min(s.flame, Smooth(s.pressureShare / 0.05));
            if (s.phase == RunPhase::Stopping && s.pressureShare < 0.004) {
                s.phase = RunPhase::Stopped;
                s.pressureShare = s.flame = 0.0;
            }
        }
    }
    const bool burning = s.flame > 0.01 && s.pressureShare > 0.01;

    // --- What the instruments show ---
    // Pressure wanders a little; more at a low throttle and as something goes wrong.
    const double trouble = s.warning ? std::min(1.0, warned_ / kWarningTime) : 0.0;
    const double rough = 0.002 + 0.006 * std::max(0.0, 0.6 - s.pressureShare) + 0.02 * p.instabilityRisk + 0.05 * trouble;
    const double share = std::max(0.0, s.pressureShare * (1.0 + rough * (0.6 * Noise(9.0, 1) + 0.4 * Noise(23.0, 2))));
    s.mixtureRatio = design_.mixtureRatio * (1.0 + 0.006 * Noise(1.3, 3) + (s.phase == RunPhase::Starting ? 0.1 * (1.0 - s.pressureShare) : 0.0));
    const double ratio = p.AreaRatio();
    s.filled = burning ? p.FilledAreaRatio(share, ambientPressure) / ratio : 1.0;
    s.thrust = burning ? p.ThrustAt(share, ambientPressure) : 0.0;
    s.massFlow = (s.phase == RunPhase::Starting || s.phase == RunPhase::Running || s.phase == RunPhase::Stopping) ? p.massFlow * std::max(share, 0.05 * s.pumpSpeed) : 0.0;
    s.isp = s.massFlow > 0.0 ? s.thrust / (s.massFlow * kGravity) : 0.0;
    s.exitPressure = burning ? p.exitPressure * share : ambientPressure;
    const double torn = burning ? std::clamp((0.98 - s.filled) / 0.6, 0.0, 1.0) : 0.0;
    const double level = std::sqrt(share);
    s.vibration = burning ? level * (2.0 + 2.5 * p.instabilityRisk + 14.0 * torn + 20.0 * trouble) * (1.0 + 0.25 * Noise(31.0, 4)) : 0.0;

    const double flux = std::pow(std::max(share, 0.0), 0.8);
    const double wall = burning ? kAmbientTemperature + (p.wallTemperature - kAmbientTemperature) * flux * (coming_ == Failure::BurnThrough ? 1.0 + 0.35 * trouble : 1.0) : kAmbientTemperature;
    s.wallTemperature = Approach(s.wallTemperature, wall, burning ? (p.cooling == Cooling::Regenerative ? 0.5 : 8.0) : 6.0, dt);
    const double gas = pumped ? std::max(p.fuelPump.turbineTemperature, p.oxidiserPump.turbineTemperature) : kAmbientTemperature;
    const double turbine = burning ? kAmbientTemperature + (gas - kAmbientTemperature) * (0.8 + 0.2 * share) * (coming_ == Failure::Turbopump ? 1.0 + 0.2 * trouble : 1.0) : kAmbientTemperature;
    s.turbineTemperature = Approach(s.turbineTemperature, turbine, burning ? 0.4 : 12.0, dt);
    const double bell = burning && p.nozzleTemperature > 0.0 ? p.nozzleTemperature * std::pow(std::max(share, 0.01), 0.2) : kAmbientTemperature;
    s.nozzleTemperature = Approach(s.nozzleTemperature, bell, burning ? 5.0 : 9.0, dt);

    if (!burning) {
        return;
    }
    if (s.pressureShare > 0.5 * low || s.pressureShare > 0.5) {
        s.burnTime += dt;
    }

    // --- Wear ---
    // Each way to fail fills up at its own rate; how much it takes differs from engine to engine.
    const double rated = std::max(p.ratedBurnTime, 10.0);
    const double load = std::pow(share, 3.0);
    const auto endurance = [this](int which) { return 0.35 + 1.3 * Draw(which); };
    wearAt_[0] += dt * load * p.burnThroughRisk * p.burnThroughRisk / (12.0 * endurance(0));
    wearAt_[1] += dt * load * std::pow(p.turbineRisk, 2.5) / (25.0 * endurance(1));
    wearAt_[2] += dt * std::pow(p.instabilityRisk, 2.5) / (18.0 * endurance(2));
    wearAt_[3] += dt * torn * torn / (9.0 * endurance(3));
    wearAt_[4] += dt * (0.3 + 0.7 * load) / (rated * (1.9 + 0.8 * Draw(4)));
    s.wear = std::max(wearAt_[4] * 2.2, *std::max_element(wearAt_, wearAt_ + 4));
    s.wear = std::min(s.wear, 1.0);
    if (coming_ == Failure::None) {
        for (int i = 0; i < 5; ++i) {
            if (wearAt_[i] >= 1.0) {
                static const Failure which[5] = {Failure::BurnThrough, Failure::Turbopump, Failure::Instability, Failure::BellTorn, Failure::WornOut};
                coming_ = which[i];
                s.warning = true;
                warned_ = 0.0;
                break;
            }
        }
    } else if (s.phase == RunPhase::Running || s.phase == RunPhase::Starting) {
        warned_ += dt;
        if (autoAbort && warned_ > 0.35 && Draw(20) > 0.12) {  // now and then it goes too fast
            s.aborted = true;
            Stop();
        } else if (warned_ >= kWarningTime) {
            Fail(coming_);
        }
    }
}

}  // namespace rocket
