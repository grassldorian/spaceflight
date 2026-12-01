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
    const double speedScale = 10.0;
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
            // Units per step: 0.25 m/s, or 2 s of timing.
            auto at = [&](double amount) { return Candidate{aimTime + direction[0] * amount * 8.0, aimDeltaV + direction[1] * amount}; };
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

TransferPlan PlanCorrection(BodyId body, const Orbit& orbit, double nodeUt, BodyId target, double targetPeriapsisAltitude,
                            const PlannerSettings& settings) {
    TransferPlan plan;
    if (target == body || GetBody(target).parent != body) {
        plan.message = "The target does not orbit the current body.";
        return plan;
    }
    const double targetPeriapsis = GetBody(target).meanRadius + targetPeriapsisAltitude;
    const double soi = BodySoiRadius(target);
    TrajectorySettings trajectorySettings;
    trajectorySettings.maxPatches = 3;
    trajectorySettings.lookaheadOrbits = 1.5;
    trajectorySettings.horizon = 30.0 * 86400.0;

    auto encounterFor = [&](const Vec3d& deltaV) {
        const Orbit after = ApplyBurn(orbit, nodeUt, deltaV);
        return FindEncounter(PredictTrajectory(body, after, nodeUt, {}, trajectorySettings), target);
    };
    auto missDistance = [&](const Vec3d& deltaV) {
        const Orbit after = ApplyBurn(orbit, nodeUt, deltaV);
        const double span = after.IsElliptic() ? std::min(after.Period(), trajectorySettings.horizon) : trajectorySettings.horizon;
        return FindClosestApproach(after, target, nodeUt, nodeUt + span).distance;
    };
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
    Vec3d deltaV;
    for (int iteration = 0; iteration < 30 && !encounterFor(deltaV); ++iteration) {
        const double miss = missDistance(deltaV);
        const Vec3d g = gradient(missDistance, deltaV, 0.5);
        if (g.LengthSquared() <= 0.0) {
            break;
        }
        deltaV += limitStep(g * (-(miss - 0.3 * soi) / g.LengthSquared()), 50.0);
        if (deltaV.Length() > settings.maxCorrection) {
            break;
        }
    }
    if (!encounterFor(deltaV) || deltaV.Length() > settings.maxCorrection) {
        plan.message = "A burn at this time cannot reach the target.";
        return plan;
    }

    // 2. Newton steps on the periapsis radius.
    auto radius = [&](const Vec3d& x) {
        const std::optional<Encounter> e = encounterFor(x);
        return e ? e->periapsisRadius : -1.0;
    };
    for (int iteration = 0; iteration < 20; ++iteration) {
        const double r = radius(deltaV);
        const double error = targetPeriapsis - r;
        if (std::fabs(error) < 500.0) {
            break;
        }
        const Vec3d g = gradient(radius, deltaV, 0.05);
        if (g.LengthSquared() <= 0.0) {
            break;
        }
        Vec3d stepVector = limitStep(g * (error / g.LengthSquared()), 50.0);
        // Back off if a step loses the encounter or makes things worse.
        for (int halving = 0; halving < 10; ++halving) {
            const double rNext = radius(deltaV + stepVector);
            if (rNext >= 0.0 && std::fabs(targetPeriapsis - rNext) < std::fabs(error)) {
                break;
            }
            stepVector = stepVector * 0.5;
        }
        deltaV += stepVector;
        if (deltaV.Length() > settings.maxCorrection) {
            plan.message = "The correction would need too much delta-v.";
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
    plan.ok = std::fabs(encounter->periapsisRadius - targetPeriapsis) < 5000.0;
    plan.message = Format(plan.ok ? "Correction %.1f m/s, periapsis %.0f km." : "Best correction %.1f m/s gives periapsis %.0f km.",
                          deltaV.Length(), encounter->periapsisAltitude / 1000.0);
    return plan;
}

}  // namespace astro
