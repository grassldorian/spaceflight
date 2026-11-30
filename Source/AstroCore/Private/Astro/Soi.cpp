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

std::optional<double> FindSoiEntryTime(const Orbit& vessel, const Orbit& body, double soiRadius, double startTime,
                                       double endTime, const SoiSearchSettings& settings) {
    auto gap = [&](double t) {
        return Distance(vessel.PositionAt(t), body.PositionAt(t)) - soiRadius;
    };

    double t = startTime;
    double g = gap(t);
    if (g <= 0.0) {
        return startTime;
    }

    // Never step more than 1/100 of either orbit (or 1/50 of the window), so the
    // search can't skip over a whole close approach.
    double maxStep = (endTime - startTime) / 50.0;
    if (vessel.IsElliptic()) {
        maxStep = std::min(maxStep, vessel.Period() / 100.0);
    }
    if (body.IsElliptic()) {
        maxStep = std::min(maxStep, body.Period() / 100.0);
    }
    maxStep = std::max(maxStep, settings.minStep);

    for (int iteration = 0; iteration < settings.maxIterations && t < endTime; ++iteration) {
        const StateVector vs = vessel.StateAt(t);
        const StateVector bs = body.StateAt(t);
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

}  // namespace astro
