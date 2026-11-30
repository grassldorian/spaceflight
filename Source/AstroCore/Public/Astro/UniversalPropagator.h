// AstroCore: universal-variable two-body propagation (Stumpff functions).
// Independent of Orbit's element formulas, so the tests use it as a cross-check.
#pragma once

#include "Astro/AstroApi.h"

#include "Astro/Orbit.h"

namespace astro {

ASTROCORE_API double StumpffC(double z);
ASTROCORE_API double StumpffS(double z);

// Propagates a two-body state by dt seconds (dt may be negative).
ASTROCORE_API StateVector PropagateUniversal(const StateVector& initial, double dt, double mu);

}  // namespace astro
