#include "Astro/Kepler.h"

#include "Astro/Constants.h"

#include <algorithm>
#include <cmath>

namespace astro {

namespace {

constexpr int kMaxIterations = 200;
constexpr double kRelativeTolerance = 1e-15;

bool Converged(double previous, double next) {
    return std::fabs(next - previous) <= kRelativeTolerance * std::max(1.0, std::fabs(next));
}

}  // namespace

double WrapAnglePi(double angle) {
    double wrapped = std::fmod(angle + kPi, kTwoPi);
    if (wrapped < 0.0) {
        wrapped += kTwoPi;
    }
    return wrapped - kPi;
}

double WrapAngle2Pi(double angle) {
    double wrapped = std::fmod(angle, kTwoPi);
    if (wrapped < 0.0) {
        wrapped += kTwoPi;
    }
    return wrapped;
}

double SolveKeplerElliptic(double meanAnomaly, double eccentricity) {
    if (eccentricity == 0.0) {
        return meanAnomaly;
    }

    // Reduce M to [-pi, pi) and remember the whole revolutions.
    const double revolutions = std::floor((meanAnomaly + kPi) / kTwoPi);
    const double m = meanAnomaly - revolutions * kTwoPi;

    // f(E) = E - e sin E - M is strictly increasing with its root in [-pi, pi].
    double lo = -kPi;
    double hi = kPi;
    // Danby's starter: E0 = M + 0.85 e sign(sin M). sign(sin M) == sign(M) on [-pi, pi).
    double ecc = std::clamp(m + 0.85 * eccentricity * (m >= 0.0 ? 1.0 : -1.0), lo, hi);

    for (int iteration = 0; iteration < kMaxIterations; ++iteration) {
        const double f = ecc - eccentricity * std::sin(ecc) - m;
        if (f == 0.0) {
            break;
        }
        if (f > 0.0) {
            hi = ecc;
        } else {
            lo = ecc;
        }
        const double derivative = 1.0 - eccentricity * std::cos(ecc);
        double next = ecc - f / derivative;
        if (!(next > lo && next < hi)) {
            next = 0.5 * (lo + hi);  // Newton left the bracket: bisect instead.
        }
        const bool done = Converged(ecc, next);
        ecc = next;
        if (done) {
            break;
        }
    }
    return ecc + revolutions * kTwoPi;
}

double SolveKeplerHyperbolic(double meanAnomaly, double eccentricity) {
    if (meanAnomaly == 0.0) {
        return 0.0;
    }
    const double sign = meanAnomaly > 0.0 ? 1.0 : -1.0;
    const double m = std::fabs(meanAnomaly);

    // f(H) = e sinh H - H - |M| is strictly increasing. Because
    // e sinh H - H >= (e - 1) sinh H for H >= 0, the root lies in
    // [0, asinh(|M| / (e - 1))].
    double lo = 0.0;
    double hi = std::asinh(m / (eccentricity - 1.0));
    double h = std::log(2.0 * m / eccentricity + 1.8);
    if (!(h > lo && h < hi)) {
        h = 0.5 * (lo + hi);
    }

    for (int iteration = 0; iteration < kMaxIterations; ++iteration) {
        const double f = eccentricity * std::sinh(h) - h - m;
        if (f == 0.0) {
            break;
        }
        if (f > 0.0) {
            hi = h;
        } else {
            lo = h;
        }
        const double derivative = eccentricity * std::cosh(h) - 1.0;
        double next = h - f / derivative;
        if (!(next > lo && next < hi)) {
            next = 0.5 * (lo + hi);
        }
        const bool done = Converged(h, next);
        h = next;
        if (done) {
            break;
        }
    }
    return sign * h;
}

double TrueFromEccentricAnomaly(double eccentricAnomaly, double eccentricity) {
    return 2.0 * std::atan2(std::sqrt(1.0 + eccentricity) * std::sin(0.5 * eccentricAnomaly),
                            std::sqrt(1.0 - eccentricity) * std::cos(0.5 * eccentricAnomaly));
}

double EccentricFromTrueAnomaly(double trueAnomaly, double eccentricity) {
    return 2.0 * std::atan2(std::sqrt(1.0 - eccentricity) * std::sin(0.5 * trueAnomaly),
                            std::sqrt(1.0 + eccentricity) * std::cos(0.5 * trueAnomaly));
}

double TrueFromHyperbolicAnomaly(double hyperbolicAnomaly, double eccentricity) {
    return 2.0 * std::atan2(std::sqrt(eccentricity + 1.0) * std::sinh(0.5 * hyperbolicAnomaly),
                            std::sqrt(eccentricity - 1.0) * std::cosh(0.5 * hyperbolicAnomaly));
}

double HyperbolicFromTrueAnomaly(double trueAnomaly, double eccentricity) {
    // sinh H = sqrt(e^2 - 1) sin(nu) / (1 + e cos(nu)); well conditioned far out on the branch.
    const double sinhH = std::sqrt(eccentricity * eccentricity - 1.0) * std::sin(trueAnomaly) /
                         (1.0 + eccentricity * std::cos(trueAnomaly));
    return std::asinh(sinhH);
}

double MeanFromEccentricAnomaly(double eccentricAnomaly, double eccentricity) {
    return eccentricAnomaly - eccentricity * std::sin(eccentricAnomaly);
}

double MeanFromHyperbolicAnomaly(double hyperbolicAnomaly, double eccentricity) {
    return eccentricity * std::sinh(hyperbolicAnomaly) - hyperbolicAnomaly;
}

}  // namespace astro
