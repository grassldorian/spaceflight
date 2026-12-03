// EngineCore: an engine running, second by second: starting up, following the throttle, stopping,
// wearing out and sometimes failing. The same design, seed and commands always give the same run.
#pragma once

#include "Rocket/EngineDesign.h"

#include <cstdint>

namespace rocket {

enum class RunPhase : int {
    Ready = 0,
    Starting,   // pumps spin up, then the flame lights
    Running,
    Stopping,
    Stopped,    // ran, and was shut down
    Failed,
};

enum class Failure : int {
    None = 0,
    HardStart,     // propellant gathered before it lit
    BurnThrough,   // the throat's wall gave way
    Turbopump,     // a pump burst
    Instability,   // the flame rang and shook the injector apart
    BellTorn,      // the flow tore off the bell's wall and buckled it
    WornOut,       // ran far beyond its rated time
};
ENGINECORE_API const char* Name(Failure failure);

struct RunState {
    RunPhase phase = RunPhase::Ready;
    Failure failure = Failure::None;
    double time = 0.0;             // s since the start command
    double burnTime = 0.0;         // s above half pressure, in this run
    double pressureShare = 0.0;    // of the design's chamber pressure
    double pumpSpeed = 0.0;        // share of the design's
    double flame = 0.0;            // 0..1: how well it burns
    double thrust = 0.0;           // N
    double isp = 0.0;              // s
    double massFlow = 0.0;         // kg/s
    double mixtureRatio = 0.0;
    double wallTemperature = 0.0;  // K, at the throat
    double turbineTemperature = 0.0;
    double nozzleTemperature = 0.0;  // K, the bell's uncooled end
    double exitPressure = 0.0;     // Pa
    double filled = 1.0;           // share of the bell's exit area the flow fills
    double vibration = 0.0;        // g
    double wear = 0.0;             // 0..1 of its life
    bool warning = false;          // something is about to give: shut down now
    bool aborted = false;          // the automatic abort did
};

class EngineRun {
public:
    EngineRun() = default;
    // seed: which engine of the series this is.
    ENGINECORE_API EngineRun(const EngineDesign& design, const EnginePerformance& performance, std::uint32_t seed);

    ENGINECORE_API void Start();
    ENGINECORE_API void Stop();
    // Moves on by dt seconds. throttle: 0..1 of the range from the lowest to full; ambientPressure in Pa.
    // autoAbort: shuts down as soon as a warning shows, if there is time.
    ENGINECORE_API void Step(double dt, double throttle, double ambientPressure, bool autoAbort = true);

    const RunState& State() const { return state_; }
    bool PassedRatedTime() const { return state_.phase != RunPhase::Failed && state_.burnTime >= performance_.ratedBurnTime; }
    const EnginePerformance& Performance() const { return performance_; }
    const EngineDesign& Design() const { return design_; }
    int Starts() const { return starts_; }

private:
    void Tick(double dt, double throttle, double ambientPressure, bool autoAbort);
    void Fail(Failure failure);
    double Draw(int which) const;   // 0..1, the same for the same engine
    double Noise(double rate, int which) const;

    EngineDesign design_;
    EnginePerformance performance_;
    RunState state_;
    std::uint32_t seed_ = 0;
    int starts_ = 0;
    double wearAt_[5] = {};         // of each way to fail: how much of it has built up (1: it fails)
    double warned_ = 0.0;           // s since the warning came on
    Failure coming_ = Failure::None;
};

}  // namespace rocket
