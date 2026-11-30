#include "Astro/UniversalPropagator.h"

#include "Astro/Constants.h"

#include <algorithm>
#include <cmath>

namespace astro {

double StumpffC(double z) {
    if (z > 1e-3) {
        return (1.0 - std::cos(std::sqrt(z))) / z;
    }
    if (z < -1e-3) {
        return (std::cosh(std::sqrt(-z)) - 1.0) / (-z);
    }
    return 1.0 / 2.0 - z / 24.0 + z * z / 720.0 - z * z * z / 40320.0;
}

double StumpffS(double z) {
    if (z > 1e-3) {
        const double s = std::sqrt(z);
        return (s - std::sin(s)) / (s * s * s);
    }
    if (z < -1e-3) {
        const double s = std::sqrt(-z);
        return (std::sinh(s) - s) / (s * s * s);
    }
    return 1.0 / 6.0 - z / 120.0 + z * z / 5040.0 - z * z * z / 362880.0;
}

StateVector PropagateUniversal(const StateVector& initial, double dt, double mu) {
    const Vec3d& r0 = initial.position;
    const Vec3d& v0 = initial.velocity;
    const double r0Mag = r0.Length();
    const double rDotV = Dot(r0, v0);
    const double sqrtMu = std::sqrt(mu);
    const double alpha = 2.0 / r0Mag - v0.LengthSquared() / mu;  // 1 / a

    // Whole periods change nothing for a closed orbit; dropping them keeps Newton well started.
    if (alpha > 1e-15) {
        const double period = kTwoPi / std::sqrt(mu * alpha * alpha * alpha);
        dt = std::fmod(dt, period);
    }

    double chi = 0.0;
    if (alpha > 1e-15) {
        chi = sqrtMu * alpha * dt;
    } else if (alpha < -1e-15) {
        // Vallado, Fundamentals of Astrodynamics, algorithm 8 (hyperbolic starter).
        const double a = 1.0 / alpha;
        const double sign = dt >= 0.0 ? 1.0 : -1.0;
        const double numerator = -2.0 * mu * alpha * dt;
        const double denominator = rDotV + sign * std::sqrt(-mu * a) * (1.0 - r0Mag * alpha);
        chi = sign * std::sqrt(-a) * std::log(numerator / denominator);
    }
    if (!std::isfinite(chi) || chi == 0.0) {
        chi = sqrtMu * dt / r0Mag;
    }

    const double c1 = rDotV / sqrtMu;
    const double c2 = 1.0 - alpha * r0Mag;
    for (int iteration = 0; iteration < 200; ++iteration) {
        const double z = alpha * chi * chi;
        const double c = StumpffC(z);
        const double s = StumpffS(z);
        const double f = c1 * chi * chi * c + c2 * chi * chi * chi * s + r0Mag * chi - sqrtMu * dt;
        const double df = c1 * chi * (1.0 - z * s) + c2 * chi * chi * c + r0Mag;
        const double step = f / df;
        chi -= step;
        if (std::fabs(step) <= 1e-13 * std::max(1.0, std::fabs(chi))) {
            break;
        }
    }

    const double z = alpha * chi * chi;
    const double c = StumpffC(z);
    const double s = StumpffS(z);
    const double f = 1.0 - chi * chi / r0Mag * c;
    const double g = dt - chi * chi * chi / sqrtMu * s;
    const Vec3d r = r0 * f + v0 * g;
    const double rMag = r.Length();
    const double fDot = sqrtMu / (rMag * r0Mag) * chi * (z * s - 1.0);
    const double gDot = 1.0 - chi * chi / rMag * c;
    return {r, r0 * fDot + v0 * gDot};
}

}  // namespace astro
