#include "Astro/Planner.h"

#include "Astro/Constants.h"
#include "Astro/Maneuvers.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>

namespace astro {

namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();

// Minimum of a unimodal function on [lo, hi] (golden-section search).
template <typename Fn>
double GoldenMinimum(Fn f, double lo, double hi, int iterations = 60) {
    constexpr double kInvPhi = 0.6180339887498949;
    double a = hi - kInvPhi * (hi - lo);
    double b = lo + kInvPhi * (hi - lo);
    double fa = f(a);
    double fb = f(b);
    for (int i = 0; i < iterations; ++i) {
        if (fa < fb) {
            hi = b;
            b = a;
            fb = fa;
            a = hi - kInvPhi * (hi - lo);
            fa = f(a);
        } else {
            lo = a;
            a = b;
            fa = fb;
            b = lo + kInvPhi * (hi - lo);
            fb = f(b);
        }
    }
    return 0.5 * (lo + hi);
}

// Nelder-Mead minimisation in two variables, starting from a simplex around x0
// with the given step sizes.
template <typename Fn>
std::array<double, 2> NelderMead2(Fn f, std::array<double, 2> x0, std::array<double, 2> steps, int iterations) {
    using Point = std::array<double, 2>;
    std::array<Point, 3> p = {x0, Point{x0[0] + steps[0], x0[1]}, Point{x0[0], x0[1] + steps[1]}};
    std::array<double, 3> v = {f(p[0]), f(p[1]), f(p[2])};
    auto combine = [](const Point& a, const Point& b, double t) { return Point{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t}; };

    for (int iteration = 0; iteration < iterations; ++iteration) {
        // Order: p[0] best, p[2] worst.
        for (int i = 0; i < 2; ++i) {
            for (int j = 0; j < 2 - i; ++j) {
                if (v[j + 1] < v[j]) {
                    std::swap(v[j], v[j + 1]);
                    std::swap(p[j], p[j + 1]);
                }
            }
        }
        const double size = std::max(std::fabs(p[1][0] - p[0][0]) / steps[0] + std::fabs(p[1][1] - p[0][1]) / steps[1],
                                     std::fabs(p[2][0] - p[0][0]) / steps[0] + std::fabs(p[2][1] - p[0][1]) / steps[1]);
        if (size < 1e-6) {
            break;
        }
        const Point centroid = combine(p[0], p[1], 0.5);
        const Point reflected = combine(p[2], centroid, 2.0);
        const double vr = f(reflected);
        if (vr < v[0]) {
            const Point expanded = combine(p[2], centroid, 3.0);
            const double ve = f(expanded);
            if (ve < vr) {
                p[2] = expanded;
                v[2] = ve;
            } else {
                p[2] = reflected;
                v[2] = vr;
            }
        } else if (vr < v[1]) {
            p[2] = reflected;
            v[2] = vr;
        } else {
            const Point contracted = vr < v[2] ? combine(p[2], centroid, 1.5) : combine(p[2], centroid, 0.5);
            const double vc = f(contracted);
            if (vc < std::min(vr, v[2])) {
                p[2] = contracted;
                v[2] = vc;
            } else {
                for (int i = 1; i < 3; ++i) {
                    p[i] = combine(p[0], p[i], 0.5);
                    v[i] = f(p[i]);
                }
            }
        }
    }
    int best = 0;
    for (int i = 1; i < 3; ++i) {
        if (v[i] < v[best]) {
            best = i;
        }
    }
    return p[best];
}

Orbit ApplyBurn(const Orbit& orbit, double ut, const Vec3d& nodeDeltaV) {
    StateVector state = orbit.StateAt(ut);
    state.velocity += NodeToInertial(state, nodeDeltaV);
    return Orbit::FromStateVector(state, orbit.mu, ut);
}

std::string Format(const char* format, double a, double b) {
    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), format, a, b);
    return buffer;
}

}  // namespace

ManeuverNode PlanCircularize(const Orbit& orbit, double ut) {
    const StateVector state = orbit.StateAt(ut);
    const double r = state.position.Length();
    const Vec3d up = state.position / r;
    Vec3d normal = Cross(state.position, state.velocity);
    if (normal.LengthSquared() <= 0.0) {
        normal = Cross(up, std::fabs(up.z) < 0.9 ? Vec3d{0.0, 0.0, 1.0} : Vec3d{1.0, 0.0, 0.0});
    }
    const Vec3d horizontal = Cross(normal.Normalized(), up);
    const Vec3d target = horizontal * CircularSpeed(r, orbit.mu);
    return {ut, InertialToNode(state, target - state.velocity)};
}

double EstimateBurnTime(double deltaV, double thrust, double exhaustVelocity, double startMass) {
    if (deltaV <= 0.0) {
        return 0.0;
    }
    if (thrust <= 0.0 || exhaustVelocity <= 0.0 || startMass <= 0.0) {
        return kInfinity;
    }
    const double endMass = startMass * std::exp(-deltaV / exhaustVelocity);
    return (startMass - endMass) * exhaustVelocity / thrust;
}

TransferPlan PlanTransfer(BodyId body, const Orbit& orbit, double now, BodyId target, double targetPeriapsisAltitude,
                          const PlannerSettings& settings) {
    TransferPlan plan;
    if (target == body || GetBody(target).parent != body) {
        plan.message = "The target does not orbit the current body.";
        return plan;
    }
    if (!orbit.IsElliptic()) {
        plan.message = "Get into a closed orbit first.";
        return plan;
    }
    const Orbit targetOrbit = BodyOrbit(target, now);
    if (orbit.PeriapsisRadius() < GetBody(body).meanRadius + GetBody(body).atmosphereHeight) {
        plan.message = "Get into a stable orbit first.";
        return plan;
    }
    if (orbit.ApoapsisRadius() > 0.5 * targetOrbit.PeriapsisRadius()) {
        plan.message = "Already on a high orbit: plan a correction instead.";
        return plan;
    }
    const double mu = orbit.mu;
    const double period = orbit.Period();
    const double targetPeriapsis = GetBody(target).meanRadius + targetPeriapsisAltitude;
    auto targetPosition = [target](double t) { return BodyStateRelativeToParent(target, t).position; };

    // Hohmann geometry for a prograde burn at t: transfer time, delta-v, and the
    // angle between the transfer's apoapsis line and the target at arrival.
    struct Geometry {
        double angle;
        double deltaV;
        double transferTime;
    };
    auto geometry = [&](double t) {
        const StateVector state = orbit.StateAt(t);
        const double r1 = state.position.Length();
        double r2 = targetPosition(t).Length();
        double transferTime = 0.0;
        for (int iteration = 0; iteration < 3; ++iteration) {
            const double a = 0.5 * (r1 + r2);
            transferTime = kPi * std::sqrt(a * a * a / mu);
            r2 = targetPosition(t + transferTime).Length();
        }
        const double a = 0.5 * (r1 + r2);
        return Geometry{AngleBetween(-state.position, targetPosition(t + transferTime)), VisVivaSpeed(r1, a, mu) - state.velocity.Length(),
                        transferTime};
    };

    // 1. Window: the first revolution in which the apoapsis line can point at the
    // target's arrival position (the target must be close to the orbit plane).
    constexpr double kWindowAngle = 0.4 * kDegToRad;
    const double tStart = now + settings.minLeadTime;
    const double tEnd = now + settings.windowSearchSpan;
    const double step = period / 72.0;
    double bestTime = tStart;
    double bestAngle = kInfinity;
    double previous2 = kInfinity;
    double previous1 = kInfinity;
    for (double t = tStart; t <= tEnd; t += step) {
        const double angle = geometry(t).angle;
        if (previous1 < previous2 && previous1 <= angle) {
            const double candidate = GoldenMinimum([&](double x) { return geometry(x).angle; }, t - 2.0 * step, t, 40);
            const double candidateAngle = geometry(candidate).angle;
            if (candidateAngle < bestAngle) {
                bestAngle = candidateAngle;
                bestTime = candidate;
            }
            if (candidateAngle < kWindowAngle) {
                break;
            }
        }
        previous2 = previous1;
        previous1 = angle;
    }
    if (bestAngle > 3.0 * kDegToRad) {
        plan.message = "No transfer window found: the target stays out of this orbit's plane.";
        return plan;
    }
    const Geometry window = geometry(bestTime);

    // 2. Aim at the target's centre, ignoring its gravity: closest approach of the
    // transfer conic over (burn time, prograde delta-v).
    auto missDistance = [&](double t, double deltaV) {
        const Orbit transfer = ApplyBurn(orbit, t, {deltaV, 0.0, 0.0});
        return FindClosestApproach(transfer, target, t + 0.4 * window.transferTime, t + 1.6 * window.transferTime).distance;
    };
    const double timeScale = period / 72.0;
    const double speedScale = 10.0 * kTimeScale;
    const std::array<double, 2> aim = NelderMead2(
        [&](const std::array<double, 2>& x) { return missDistance(bestTime + x[0] * timeScale, window.deltaV + x[1] * speedScale); },
        {0.0, 0.0}, {1.0, 1.0}, 200);
    const double aimTime = bestTime + aim[0] * timeScale;
    const double aimDeltaV = window.deltaV + aim[1] * speedScale;

    // 3. Move the aim point off the centre until the patched-conic periapsis (with
    // the target's gravity) reaches the requested altitude. Try changing the speed
    // or the timing either way and keep the cheapest result.
    TrajectorySettings trajectorySettings;
    trajectorySettings.horizon = 3.0 * window.transferTime;
    trajectorySettings.maxPatches = 3;
    auto periapsisRadius = [&](double t, double deltaV) -> double {
        const Orbit transfer = ApplyBurn(orbit, t, {deltaV, 0.0, 0.0});
        const std::optional<Encounter> encounter =
            FindEncounter(PredictTrajectory(body, transfer, t, {}, trajectorySettings), target);
        return encounter ? encounter->periapsisRadius : -1.0;
    };

    struct Candidate {
        double time;
        double deltaV;
    };
    std::optional<Candidate> best;
    const double startRadius = periapsisRadius(aimTime, aimDeltaV);
    if (startRadius < 0.0) {
        plan.message = "Could not aim at the target.";
        return plan;
    }
    if (startRadius >= targetPeriapsis) {
        best = Candidate{aimTime, aimDeltaV};  // geometry already gives a higher pass
    } else {
        const std::array<std::array<double, 2>, 4> directions = {{{0.0, 1.0}, {0.0, -1.0}, {1.0, 0.0}, {-1.0, 0.0}}};
        for (const std::array<double, 2>& direction : directions) {
            // At real size a step is 0.25 m/s, or 2 s of timing.
            auto at = [&](double amount) {
                return Candidate{aimTime + direction[0] * amount * 8.0 * kTimeScale, aimDeltaV + direction[1] * amount * kTimeScale};
            };
            double inside = 0.0;  // periapsis below the target
            double outside = -1.0;
            for (double amount = 0.25; amount < 200.0; amount *= 2.0) {
                const Candidate c = at(amount);
                const double radius = periapsisRadius(c.time, c.deltaV);
                if (radius < 0.0) {
                    break;  // lost the encounter
                }
                if (radius >= targetPeriapsis) {
                    outside = amount;
                    break;
                }
                inside = amount;
            }
            if (outside < 0.0) {
                continue;
            }
            for (int iteration = 0; iteration < 40 && outside - inside > 1e-4; ++iteration) {
                const double mid = 0.5 * (inside + outside);
                const Candidate c = at(mid);
                const double radius = periapsisRadius(c.time, c.deltaV);
                if (radius >= 0.0 && radius < targetPeriapsis) {
                    inside = mid;
                } else {
                    outside = mid;
                }
            }
            const Candidate c = at(inside);
            if (!best || std::fabs(c.deltaV) < std::fabs(best->deltaV)) {
                best = c;
            }
        }
    }
    if (!best) {
        plan.message = "Could not reach the requested periapsis.";
        return plan;
    }

    plan.node = {best->time, {best->deltaV, 0.0, 0.0}};
    const Orbit transfer = ApplyBurn(orbit, best->time, plan.node.deltaV);
    const std::optional<Encounter> encounter = FindEncounter(PredictTrajectory(body, transfer, best->time, {}, trajectorySettings), target);
    if (!encounter) {
        plan.message = "Could not reach the requested periapsis.";
        return plan;
    }
    plan.encounter = *encounter;
    plan.ok = true;
    plan.message = Format("Transfer burn %.0f m/s, periapsis %.0f km.", best->deltaV, encounter->periapsisAltitude / 1000.0);
    return plan;
}

TrajectorySettings AimingSettings(BodyId body, BodyId target, double now) {
    TrajectorySettings settings;
    if (GetBody(target).parent == body && body != BodyId::Sun) {
        settings.maxPatches = 3;
        settings.lookaheadOrbits = 1.5;
        settings.horizon = 30.0 * kSecondsPerDay;
    } else {
        settings.maxPatches = 4;
        settings.lookaheadOrbits = 1.0;
        settings.horizon = std::max(60.0 * kSecondsPerDay, 0.75 * BodyOrbit(target, now).Period());
    }
    return settings;
}

namespace {

// Distance by which a predicted trajectory misses `target`: the closest approach on
// its first patch around the target's parent (infinite if it never gets there).
double MissDistance(const std::vector<TrajectoryPatch>& patches, BodyId target) {
    const BodyId parent = GetBody(target).parent;
    for (const TrajectoryPatch& patch : patches) {
        if (patch.body == parent) {
            return FindClosestApproach(patch.orbit, target, patch.startTime, std::max(patch.endTime, patch.startTime + 1.0)).distance;
        }
    }
    return kInfinity;
}

// Newton steps on a burn at nodeUt, first onto a trajectory that enters the target's
// SOI, then to the requested periapsis there. maxDeltaV bounds the whole burn.
TransferPlan AimAtTarget(BodyId body, const Orbit& orbit, double nodeUt, BodyId target, double targetPeriapsisAltitude, Vec3d deltaV,
                         double maxDeltaV, const char* successFormat) {
    TransferPlan plan;
    const double targetPeriapsis = GetBody(target).meanRadius + targetPeriapsisAltitude;
    const double soi = BodySoiRadius(target);
    // Three cases: a moon of the current planet; a planet seen from the Sun's SOI;
    // another planet straight from a parking orbit. The last is very sensitive
    // (patched conics through two SOI changes), so it only gets close and leaves
    // the rest to a correction on the way.
    const bool moon = GetBody(target).parent == body && body != BodyId::Sun;
    const bool fromParking = !moon && GetBody(target).parent != body;
    const double tolerance = moon ? 500.0 * kUniverseScale : (fromParking ? 0.01 * soi : 2000.0 * kUniverseScale);
    const double okTolerance = moon ? 5000.0 * kUniverseScale : (fromParking ? 0.05 * soi : 20000.0 * kUniverseScale);
    const TrajectorySettings trajectorySettings = AimingSettings(body, target, nodeUt);

    auto predict = [&](const Vec3d& dv) { return PredictTrajectory(body, ApplyBurn(orbit, nodeUt, dv), nodeUt, {}, trajectorySettings); };
    auto encounterFor = [&](const Vec3d& dv) { return FindEncounter(predict(dv), target); };
    auto missDistance = [&](const Vec3d& dv) { return MissDistance(predict(dv), target); };
    auto gradient = [](auto f, const Vec3d& x, double h) {
        Vec3d g;
        for (int axis = 0; axis < 3; ++axis) {
            Vec3d plus = x;
            Vec3d minus = x;
            (axis == 0 ? plus.x : axis == 1 ? plus.y : plus.z) += h;
            (axis == 0 ? minus.x : axis == 1 ? minus.y : minus.z) -= h;
            const double value = (f(plus) - f(minus)) / (2.0 * h);
            (axis == 0 ? g.x : axis == 1 ? g.y : g.z) = value;
        }
        return g;
    };
    auto limitStep = [](const Vec3d& stepVector, double maxLength) {
        const double length = stepVector.Length();
        return length > maxLength ? stepVector * (maxLength / length) : stepVector;
    };

    // 1. Without an encounter, aim at the target until the trajectory enters its SOI.
    for (int iteration = 0; iteration < 40 && !encounterFor(deltaV); ++iteration) {
        const double miss = missDistance(deltaV);
        if (!std::isfinite(miss)) {
            break;
        }
        const Vec3d g = gradient(missDistance, deltaV, kTimeScale * (moon ? 0.5 : (fromParking ? 0.05 : 0.01)));
        if (g.LengthSquared() <= 0.0) {
            break;
        }
        Vec3d stepVector = limitStep(g * (-(miss - 0.3 * soi) / g.LengthSquared()), 50.0 * kTimeScale);
        for (int halving = 0; halving < 8 && missDistance(deltaV + stepVector) > miss; ++halving) {
            stepVector = stepVector * 0.5;
        }
        deltaV += stepVector;
        if (deltaV.Length() > maxDeltaV) {
            break;
        }
    }
    if (!encounterFor(deltaV) || deltaV.Length() > maxDeltaV) {
        plan.message = "A burn at this time cannot reach the target.";
        return plan;
    }

    // 2. Newton steps on the periapsis radius.
    auto radius = [&](const Vec3d& x) {
        const std::optional<Encounter> e = encounterFor(x);
        return e ? e->periapsisRadius : -1.0;
    };
    for (int iteration = 0; iteration < 40; ++iteration) {
        const double r = radius(deltaV);
        const double error = targetPeriapsis - r;
        if (std::fabs(error) < tolerance) {
            break;
        }
        const Vec3d g = gradient(radius, deltaV, kTimeScale * (moon ? 0.05 : (fromParking ? 0.02 : 0.01)));
        if (g.LengthSquared() <= 0.0) {
            break;
        }
        Vec3d stepVector = limitStep(g * (error / g.LengthSquared()), 50.0 * kTimeScale);
        // Back off if a step loses the encounter or makes things worse.
        for (int halving = 0; halving < 12; ++halving) {
            const double rNext = radius(deltaV + stepVector);
            if (rNext >= 0.0 && std::fabs(targetPeriapsis - rNext) < std::fabs(error)) {
                break;
            }
            stepVector = stepVector * 0.5;
        }
        deltaV += stepVector;
        if (deltaV.Length() > maxDeltaV) {
            plan.message = "The burn would need too much delta-v.";
            return plan;
        }
    }

    const std::optional<Encounter> encounter = encounterFor(deltaV);
    if (!encounter) {
        plan.message = "A burn at this time cannot reach the target.";
        return plan;
    }
    plan.node = {nodeUt, deltaV};
    plan.encounter = *encounter;
    plan.ok = std::fabs(encounter->periapsisRadius - targetPeriapsis) < okTolerance;
    plan.message = Format(plan.ok ? successFormat : "Best burn %.1f m/s gives periapsis %.0f km.", deltaV.Length(),
                          encounter->periapsisAltitude / 1000.0);
    return plan;
}

}  // namespace

TransferPlan PlanPeriapsisChange(BodyId body, const Orbit& orbit, double nodeUt, double targetPeriapsisAltitude) {
    TransferPlan plan;
    const double target = GetBody(body).meanRadius + targetPeriapsisAltitude;
    const StateVector state = orbit.StateAt(nodeUt);
    auto periapsis = [&](const Vec3d& dv) {
        return Orbit::FromStateVector(state.position, state.velocity + dv, orbit.mu, nodeUt).PeriapsisRadius();
    };
    // Minimum-norm Newton steps on the periapsis radius (inertial delta-v).
    Vec3d dv;
    for (int iteration = 0; iteration < 50; ++iteration) {
        const double error = target - periapsis(dv);
        if (std::fabs(error) < 50.0) {
            break;
        }
        Vec3d g;
        const double h = 0.01;
        for (int axis = 0; axis < 3; ++axis) {
            Vec3d plus = dv, minus = dv;
            (axis == 0 ? plus.x : axis == 1 ? plus.y : plus.z) += h;
            (axis == 0 ? minus.x : axis == 1 ? minus.y : minus.z) -= h;
            (axis == 0 ? g.x : axis == 1 ? g.y : g.z) = (periapsis(plus) - periapsis(minus)) / (2.0 * h);
        }
        if (g.LengthSquared() <= 0.0) {
            break;
        }
        Vec3d step = g * (error / g.LengthSquared());
        if (step.Length() > 200.0 * kTimeScale) {
            step = step * (200.0 * kTimeScale / step.Length());
        }
        dv += step;
    }
    const Orbit after = Orbit::FromStateVector(state.position, state.velocity + dv, orbit.mu, nodeUt);
    plan.node = {nodeUt, InertialToNode(state, dv)};
    plan.encounter.body = body;
    plan.encounter.periapsisRadius = after.PeriapsisRadius();
    plan.encounter.periapsisAltitude = after.PeriapsisRadius() - GetBody(body).meanRadius;
    plan.encounter.periapsisTime = NextPeriapsisTime(after, nodeUt).value_or(nodeUt);
    plan.encounter.entryTime = nodeUt;
    plan.encounter.patchIndex = 0;
    plan.ok = std::fabs(after.PeriapsisRadius() - target) < 500.0;
    plan.message = Format(plan.ok ? "Correction %.2f m/s, periapsis %.1f km." : "Best correction %.2f m/s gives periapsis %.1f km.", dv.Length(),
                          plan.encounter.periapsisAltitude / 1000.0);
    return plan;
}

TransferPlan PlanCorrection(BodyId body, const Orbit& orbit, double nodeUt, BodyId target, double targetPeriapsisAltitude,
                            const PlannerSettings& settings) {
    if (target == body || (GetBody(target).parent != body && GetBody(target).parent != GetBody(body).parent)) {
        TransferPlan plan;
        plan.message = "The target can't be reached from here.";
        return plan;
    }
    return AimAtTarget(body, orbit, nodeUt, target, targetPeriapsisAltitude, Vec3d{}, settings.maxCorrection, "Correction %.1f m/s, periapsis %.0f km.");
}

LambertSolution SolveLambert(const Vec3d& r1, const Vec3d& r2, double tof, double mu) {
    LambertSolution out;
    const double r1n = r1.Length();
    const double r2n = r2.Length();
    if (r1n <= 0.0 || r2n <= 0.0 || tof <= 0.0) {
        return out;
    }
    const double cosNu = std::clamp(Dot(r1, r2) / (r1n * r2n), -1.0, 1.0);
    // Prograde about +z: the short way when r1 x r2 points up.
    const double nu = Cross(r1, r2).z >= 0.0 ? std::acos(cosNu) : 2.0 * kPi - std::acos(cosNu);
    const double a = std::sin(nu) * std::sqrt(r1n * r2n / (1.0 - cosNu));
    if (std::fabs(a) < 1e-9) {
        return out;
    }
    auto stumpff = [](double psi, double& c2, double& c3) {
        if (psi > 1e-6) {
            const double s = std::sqrt(psi);
            c2 = (1.0 - std::cos(s)) / psi;
            c3 = (s - std::sin(s)) / (s * psi);
        } else if (psi < -1e-6) {
            const double s = std::sqrt(-psi);
            c2 = (1.0 - std::cosh(s)) / psi;
            c3 = (std::sinh(s) - s) / (s * -psi);
        } else {
            c2 = 0.5;
            c3 = 1.0 / 6.0;
        }
    };
    double psi = 0.0, c2 = 0.5, c3 = 1.0 / 6.0;
    double psiLow = -4.0 * kPi, psiHigh = 4.0 * kPi * kPi;
    double y = 0.0;
    bool converged = false;
    for (int iteration = 0; iteration < 200; ++iteration) {
        y = r1n + r2n + a * (psi * c3 - 1.0) / std::sqrt(c2);
        if (a > 0.0 && y < 0.0) {
            // Too negative psi: move up until y is positive.
            psiLow = psi;
            psi = 0.5 * (psiLow + psiHigh);
            stumpff(psi, c2, c3);
            continue;
        }
        const double chi = std::sqrt(y / c2);
        const double t = (chi * chi * chi * c3 + a * std::sqrt(y)) / std::sqrt(mu);
        if (std::fabs(t - tof) < 1e-7 * tof) {
            converged = true;
            break;
        }
        if (t <= tof) {
            psiLow = psi;
        } else {
            psiHigh = psi;
        }
        psi = 0.5 * (psiLow + psiHigh);
        stumpff(psi, c2, c3);
    }
    if (!converged || y <= 0.0) {
        return out;
    }
    const double f = 1.0 - y / r1n;
    const double g = a * std::sqrt(y / mu);
    const double gDot = 1.0 - y / r2n;
    out.v1 = (r2 - r1 * f) / g;
    out.v2 = (r2 * gDot - r1) / g;
    out.ok = true;
    return out;
}

TransferWindow FindTransferWindow(BodyId from, BodyId to, double earliest, double searchSpan, double parkingRadius) {
    TransferWindow best;
    const BodyId parent = GetBody(from).parent;
    if (GetBody(to).parent != parent || from == to) {
        return best;
    }
    const double muParent = GetBody(parent).mu;
    const double muFrom = GetBody(from).mu;
    const double circular = std::sqrt(muFrom / parkingRadius);
    const double r1 = BodyOrbit(from, earliest).semiMajorAxis;
    const double r2 = BodyOrbit(to, earliest).semiMajorAxis;
    const double hohmann = kPi * std::sqrt(std::pow(0.5 * (r1 + r2), 3.0) / muParent);

    auto evaluate = [&](double departure, double tof, TransferWindow* out) {
        if (tof < 0.3 * hohmann || departure < earliest) {
            return kInfinity;
        }
        const StateVector a = BodyStateRelativeTo(from, parent, departure);
        const StateVector b = BodyStateRelativeTo(to, parent, departure + tof);
        const LambertSolution lambert = SolveLambert(a.position, b.position, tof, muParent);
        if (!lambert.ok) {
            return kInfinity;
        }
        const Vec3d leave = lambert.v1 - a.velocity;
        const Vec3d arrive = lambert.v2 - b.velocity;
        const double ejection = std::sqrt(leave.LengthSquared() + 2.0 * muFrom / parkingRadius) - circular;
        if (out) {
            out->ok = true;
            out->departure = departure;
            out->arrival = departure + tof;
            out->departureExcess = leave;
            out->arrivalExcess = arrive;
            out->ejectionDeltaV = ejection;
        }
        // Waiting costs a little too, so a slightly dearer window soon beats one two years off.
        return ejection + 0.5 * arrive.Length() + 1.5 * kTimeScale * (departure - earliest) / kSecondsPerDay;
    };

    // Coarse grid over departure dates and flight times, then a local polish.
    const double day = kSecondsPerDay;
    double bestCost = kInfinity;
    double bestDeparture = earliest, bestTof = hohmann;
    for (double departure = earliest; departure <= earliest + searchSpan; departure += 2.0 * day) {
        for (double tof = 0.5 * hohmann; tof <= 1.5 * hohmann; tof += 4.0 * day) {
            const double cost = evaluate(departure, tof, nullptr);
            if (cost < bestCost) {
                bestCost = cost;
                bestDeparture = departure;
                bestTof = tof;
            }
        }
    }
    if (!std::isfinite(bestCost)) {
        return best;
    }
    const std::array<double, 2> polished = NelderMead2([&](const std::array<double, 2>& x) { return evaluate(x[0], x[1], nullptr); },
                                                       {bestDeparture, bestTof}, {2.0 * day, 4.0 * day}, 200);
    if (evaluate(polished[0], polished[1], nullptr) <= bestCost) {
        evaluate(polished[0], polished[1], &best);
    } else {
        evaluate(bestDeparture, bestTof, &best);
    }
    return best;
}

TransferPlan PlanInterplanetaryTransfer(BodyId body, const Orbit& orbit, double now, BodyId target, double targetPeriapsisAltitude,
                                        const PlannerSettings& settings) {
    TransferPlan plan;
    if (target == body || GetBody(target).parent != GetBody(body).parent) {
        plan.message = "The target is not another planet.";
        return plan;
    }
    if (!orbit.IsElliptic()) {
        plan.message = "Get into a closed orbit first.";
        return plan;
    }
    if (orbit.PeriapsisRadius() < GetBody(body).meanRadius + GetBody(body).atmosphereHeight) {
        plan.message = "Get into a stable orbit first.";
        return plan;
    }
    const double mu = orbit.mu;
    const double period = orbit.Period();
    const double parkingRadius = orbit.semiMajorAxis;
    const TransferWindow window = FindTransferWindow(body, target, now + settings.minLeadTime + period, settings.planetSearchSpan, parkingRadius);
    if (!window.ok) {
        plan.message = "No transfer window found.";
        return plan;
    }

    // Ejection: from a burn point at radius r, a hyperbola with excess speed vInf can
    // send its outgoing asymptote to any direction within thetaInf(e0) of the point
    // (e0 = 1 + r vInf^2 / mu, periapsis at the burn). Closer directions need an
    // outward flight-path angle: in the plane of the point and the asymptote, find
    // the eccentricity whose remaining true anomaly to the asymptote matches. The
    // asymptote is usually out of the parking plane, so scan one orbit around the
    // window for the point needing the smallest burn.
    const double vInf = window.departureExcess.Length();
    const Vec3d s = window.departureExcess / vInf;
    const double a = mu / (vInf * vInf);  // |semi-major axis|
    // Time from periapsis to the edge of the SOI: burn that much before the window.
    const double e0Soi = 1.0 + parkingRadius / a;
    const double coshF = (1.0 + BodySoiRadius(body) / a) / e0Soi;
    const double anomaly = std::acosh(std::max(coshF, 1.0));
    const double toSoi = (e0Soi * std::sinh(anomaly) - anomaly) / std::sqrt(mu / (a * a * a));
    double aim = window.departure - toSoi;
    while (aim < now + settings.minLeadTime + 0.5 * period) {
        aim += period;
    }
    auto burnFor = [&](double t, Vec3d& out) {
        const StateVector state = orbit.StateAt(t);
        const double r = state.position.Length();
        const Vec3d up = state.position / r;
        const double phi = AngleBetween(up, s);
        const double e0 = 1.0 + r / a;
        if (phi > std::acos(-1.0 / e0) || phi < 1e-6) {
            return kInfinity;
        }
        // f(e) = thetaInf(e) - nu0(e) - phi, decreasing from >= 0 at e0 to < 0 near 1.
        auto trueAnomaly = [&](double e) { return std::acos(std::clamp((a * (e * e - 1.0) / r - 1.0) / e, -1.0, 1.0)); };
        auto f = [&](double e) { return std::acos(-1.0 / e) - trueAnomaly(e) - phi; };
        double lo = 1.0 + 1e-9, hi = e0;
        for (int k = 0; k < 80; ++k) {
            const double mid = 0.5 * (lo + hi);
            if (f(mid) >= 0.0) {
                hi = mid;
            } else {
                lo = mid;
            }
        }
        const double e = 0.5 * (lo + hi);
        const double nu = trueAnomaly(e);
        const double gamma = std::atan2(e * std::sin(nu), 1.0 + e * std::cos(nu));
        const Vec3d normal = Cross(up, s).Normalized();
        const Vec3d ahead = Cross(normal, up);
        const double speed = std::sqrt(vInf * vInf + 2.0 * mu / r);
        out = (ahead * std::cos(gamma) + up * std::sin(gamma)) * speed - state.velocity;
        return out.Length();
    };
    double burnTime = aim;
    double bestCost = kInfinity;
    constexpr int kSteps = 720;
    for (int i = 0; i <= kSteps; ++i) {
        const double t = aim - 0.5 * period + period * i / kSteps;
        Vec3d burn;
        const double cost = burnFor(t, burn);
        if (t >= now + settings.minLeadTime && cost < bestCost) {
            bestCost = cost;
            burnTime = t;
        }
    }
    if (!std::isfinite(bestCost)) {
        plan.message = "Can't line up the ejection from this orbit.";
        return plan;
    }
    burnTime = GoldenMinimum([&](double t) { Vec3d burn; return burnFor(t, burn); },
                             std::max(now + settings.minLeadTime, burnTime - period / kSteps), burnTime + period / kSteps, 40);
    Vec3d burnInertial;
    burnFor(burnTime, burnInertial);
    const Vec3d initial = InertialToNode(orbit.StateAt(burnTime), burnInertial);

    plan = AimAtTarget(body, orbit, burnTime, target, targetPeriapsisAltitude, initial, initial.Length() + 1000.0 * kTimeScale,
                       "Transfer burn %.0f m/s, periapsis %.0f km.");
    if (plan.ok) {
        char buffer[256];
        std::snprintf(buffer, sizeof(buffer), "Transfer burn %.0f m/s in %.1f days, arriving after %.0f days, periapsis %.0f km.",
                      plan.node.deltaV.Length(), (burnTime - now) / kSecondsPerDay, (plan.encounter.entryTime - burnTime) / kSecondsPerDay,
                      plan.encounter.periapsisAltitude / 1000.0);
        plan.message = buffer;
    }
    return plan;
}

}  // namespace astro
