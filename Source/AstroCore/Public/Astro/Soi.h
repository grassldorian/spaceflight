// AstroCore: spheres of influence and patched-conic transitions.
#pragma once

#include "Astro/Orbit.h"

#include <optional>

namespace astro {

// Laplace sphere-of-influence radius: a * (mu_body / mu_parent)^(2/5).
double SoiRadius(double semiMajorAxis, double muBody, double muParent);

// Time >= afterTime at which an orbit around a body leaves that body's SOI.
// Empty for closed orbits that stay inside. Returns afterTime if the vessel
// is already outside and moving outwards.
std::optional<double> FindSoiExitTime(const Orbit& orbit, double soiRadius, double afterTime);

struct SoiSearchSettings {
    double minStep = 1.0;          // s
    int maxIterations = 1000000;
};

// First time in [startTime, endTime] at which a vessel enters a body's SOI.
// The vessel and the body must orbit the same parent. The returned time is
// within a millisecond of the crossing, with the vessel just inside.
// Returns startTime if the vessel is already inside.
std::optional<double> FindSoiEntryTime(const Orbit& vessel, const Orbit& body, double soiRadius, double startTime,
                                       double endTime, const SoiSearchSettings& settings = {});

}  // namespace astro
