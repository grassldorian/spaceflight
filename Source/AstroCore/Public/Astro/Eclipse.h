// AstroCore: what stands between a place and the Sun.
#pragma once

#include "Astro/AstroApi.h"

#include "Astro/SolarSystem.h"
#include "Astro/Vec3d.h"

#include <optional>

namespace astro {

// Share (0..1) of a disc of angular radius `disc` that is left when another of angular
// radius `cover` lies `separation` away from it, all in radians (small-angle geometry).
ASTROCORE_API double VisibleShare(double disc, double cover, double separation);

// Share of the Sun's disc seen past `occluder` from `point` at time t (universe frame, m).
// 0 inside the occluder.
ASTROCORE_API double SunShare(BodyId occluder, const Vec3d& point, double t);

struct EclipseEvent {
    double time = 0.0;    // greatest eclipse, s since J2000
    double miss = 0.0;    // m between the shadow's axis and the target's centre
    Vec3d ground;         // where the axis meets the target: from its centre, universe axes, m
    double share = 1.0;   // of the Sun seen from there then
};

// The next time the shadow of `occluder` falls on `target` (the Moon's on the Earth, the
// Earth's on the Moon) with its axis within `maxMiss` (in radii of the target) of the centre.
ASTROCORE_API std::optional<EclipseEvent> FindEclipse(BodyId occluder, BodyId target, double startTime, double days, double maxMiss = 0.7);

}  // namespace astro
