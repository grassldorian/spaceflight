// AstroCore: universal-variable two-body propagation (Stumpff functions).
// Independent of Orbit's element formulas, so the tests use it as a cross-check.
#pragma once

#include "Astro/Orbit.h"

namespace astro {

double StumpffC(double z);
double StumpffS(double z);

// Propagates a two-body state by dt seconds (dt may be negative).
StateVector PropagateUniversal(const StateVector& initial, double dt, double mu);

}  // namespace astro
