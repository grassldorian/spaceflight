// AstroCore: spheres of influence and patched-conic transitions.
#pragma once

#include "Astro/AstroApi.h"

#include "Astro/Orbit.h"
#include "Astro/SolarSystem.h"

#include <optional>

namespace astro {

// Laplace sphere-of-influence radius: a * (mu_body / mu_parent)^(2/5).
ASTROCORE_API double SoiRadius(double semiMajorAxis, double muBody, double muParent);

// Time >= afterTime at which an orbit around a body leaves that body's SOI.
// Empty for closed orbits that stay inside. Returns afterTime if the vessel
// is already outside and moving outwards.
ASTROCORE_API std::optional<double> FindSoiExitTime(const Orbit& orbit, double soiRadius, double afterTime);

struct SoiSearchSettings {
    double minStep = 1.0;          // s
    int maxIterations = 1000000;
};

// First time in [startTime, endTime] at which a vessel enters a body's SOI.
// The vessel and the body must orbit the same parent. The returned time is
// within a millisecond of the crossing, with the vessel just inside.
// Returns startTime if the vessel is already inside.
ASTROCORE_API std::optional<double> FindSoiEntryTime(const Orbit& vessel, const Orbit& body, double soiRadius, double startTime,
                                       double endTime, const SoiSearchSettings& settings = {});

// Same, against a Solar System body's own ephemeris (BodyStateRelativeToParent)
// instead of a fixed conic, so the body's real motion (the Moon's turning orbit)
// is kept over long searches. The vessel orbits the body's parent. Returns empty
// at once when the vessel's radius range never comes near the body's orbit.
ASTROCORE_API std::optional<double> FindBodySoiEntryTime(const Orbit& vessel, BodyId body, double startTime, double endTime,
                                                         const SoiSearchSettings& settings = {});

}  // namespace astro
