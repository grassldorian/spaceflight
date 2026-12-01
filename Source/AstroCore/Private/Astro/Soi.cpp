#include "Astro/Soi.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace astro {

double SoiRadius(double semiMajorAxis, double muBody, double muParent) {
    return semiMajorAxis * std::pow(muBody / muParent, 0.4);
}

std::optional<double> FindSoiExitTime(const Orbit& orbit, double soiRadius, double afterTime) {
    const StateVector now = orbit.StateAt(afterTime);
    if (now.position.Length() >= soiRadius && Dot(now.position, now.velocity) >= 0.0) {
        return afterTime;
    }
    if (orbit.IsElliptic() && orbit.ApoapsisRadius() < soiRadius) {
        return std::nullopt;
    }
    if (orbit.PeriapsisRadius() >= soiRadius) {
        return afterTime;
    }
    // r(nu) = p / (1 + e cos nu) = soi on the outbound leg (nu > 0).
    const double cosNu = (orbit.SemiLatusRectum() / soiRadius - 1.0) / orbit.eccentricity;
    const double exitAnomaly = std::acos(std::clamp(cosNu, -1.0, 1.0));
    return orbit.NextTimeAtTrueAnomaly(exitAnomaly, afterTime);
}

namespace {

// Steps forward from startTime until the vessel is inside the SOI, then bisects
// the crossing. bodyState(t) gives the body's state relative to the vessel's
// central body.
template <typename BodyStateFn>
std::optional<double> FindEntry(const Orbit& vessel, BodyStateFn bodyState, double soiRadius, double startTime, double endTime,
                                double maxStep, const SoiSearchSettings& settings) {
    auto gap = [&](double t) {
        return Distance(vessel.PositionAt(t), bodyState(t).position) - soiRadius;
    };

    double t = startTime;
    double g = gap(t);
    if (g <= 0.0) {
        return startTime;
    }
    maxStep = std::max(maxStep, settings.minStep);

    for (int iteration = 0; iteration < settings.maxIterations && t < endTime; ++iteration) {
        const StateVector vs = vessel.StateAt(t);
        const StateVector bs = bodyState(t);
        const double relativeSpeed = std::max((vs.velocity - bs.velocity).Length(), 1e-6);
        // Step at most the time needed to close half the remaining gap at the current
        // relative speed, so the distance can't jump past the SOI boundary.
        const double step = std::clamp(0.5 * g / relativeSpeed, settings.minStep, maxStep);
        const double next = std::min(t + step, endTime);
        const double nextGap = gap(next);

        if (nextGap <= 0.0) {
            // Bisect the crossing: lo is outside, hi is inside.
            double lo = t;
            double hi = next;
            for (int refine = 0; refine < 100 && hi - lo > 1e-4; ++refine) {
                const double mid = 0.5 * (lo + hi);
                if (gap(mid) > 0.0) {
                    lo = mid;
                } else {
                    hi = mid;
                }
            }
            return hi;
        }
        t = next;
        g = nextGap;
    }
    return std::nullopt;
}

// Never step more than 1/100 of either orbit (or 1/50 of the window), so the
// search can't skip over a whole close approach.
double MaxSearchStep(const Orbit& vessel, double bodyPeriod, double startTime, double endTime) {
    double maxStep = (endTime - startTime) / 50.0;
    if (vessel.IsElliptic()) {
        maxStep = std::min(maxStep, vessel.Period() / 100.0);
    }
    if (std::isfinite(bodyPeriod)) {
        maxStep = std::min(maxStep, bodyPeriod / 100.0);
    }
    return maxStep;
}

}  // namespace

std::optional<double> FindSoiEntryTime(const Orbit& vessel, const Orbit& body, double soiRadius, double startTime,
                                       double endTime, const SoiSearchSettings& settings) {
    const double maxStep = MaxSearchStep(vessel, body.IsElliptic() ? body.Period() : std::numeric_limits<double>::infinity(), startTime, endTime);
    return FindEntry(vessel, [&](double t) { return body.StateAt(t); }, soiRadius, startTime, endTime, maxStep, settings);
}

std::optional<double> FindBodySoiEntryTime(const Orbit& vessel, BodyId body, double startTime, double endTime,
                                           const SoiSearchSettings& settings) {
    if (endTime <= startTime || body == BodyId::Sun) {
        return std::nullopt;
    }
    const double soi = BodySoiRadius(body);
    const Orbit bodyOrbit = BodyOrbit(body, startTime);
    // The body's orbit drifts slowly; a 10% margin covers that.
    const double nearest = bodyOrbit.PeriapsisRadius() * 0.9 - soi;
    const double farthest = bodyOrbit.ApoapsisRadius() * 1.1 + soi;
    if (vessel.PeriapsisRadius() > farthest || (vessel.IsElliptic() && vessel.ApoapsisRadius() < nearest)) {
        return std::nullopt;
    }
    const double maxStep = MaxSearchStep(vessel, bodyOrbit.Period(), startTime, endTime);
    return FindEntry(vessel, [body](double t) { return BodyStateRelativeToParent(body, t); }, soi, startTime, endTime, maxStep,
                     settings);
}

}  // namespace astro
