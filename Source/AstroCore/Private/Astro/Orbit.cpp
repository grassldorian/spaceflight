#include "Astro/Orbit.h"

#include "Astro/Constants.h"
#include "Astro/Kepler.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace astro {

namespace {

// Orbits closer than this to e == 1 are nudged off the parabola, which the
// elliptic/hyperbolic formulas cannot represent. The resulting position error
// is far below a millimetre for any orbit the game produces.
constexpr double kParabolicGuard = 1e-9;

// Columns P (towards periapsis) and Q (90 degrees ahead in the orbit plane)
// of the perifocal-to-inertial rotation Rz(raan) * Rx(i) * Rz(argPe).
void PerifocalAxes(const Orbit& orbit, Vec3d& p, Vec3d& q) {
    const double cO = std::cos(orbit.raan), sO = std::sin(orbit.raan);
    const double ci = std::cos(orbit.inclination), si = std::sin(orbit.inclination);
    const double cw = std::cos(orbit.argumentOfPeriapsis), sw = std::sin(orbit.argumentOfPeriapsis);
    p = {cO * cw - sO * sw * ci, sO * cw + cO * sw * ci, sw * si};
    q = {-cO * sw - sO * cw * ci, -sO * sw + cO * cw * ci, cw * si};
}

}  // namespace

Orbit Orbit::FromStateVector(const Vec3d& position, const Vec3d& velocity, double mu, double epoch) {
    Orbit orbit;
    orbit.mu = mu;
    orbit.epoch = epoch;

    const double r = position.Length();
    Vec3d v = velocity;

    Vec3d h = Cross(position, v);
    // A purely radial trajectory has no orbital plane. Give it a negligible
    // sideways velocity so the conic maths stays defined.
    if (h.Length() < 1e-9 * r * std::max(1.0, v.Length())) {
        Vec3d side = Cross(position, Vec3d{0.0, 0.0, 1.0});
        if (side.LengthSquared() < 1e-12 * r * r) {
            side = Cross(position, Vec3d{1.0, 0.0, 0.0});
        }
        v += side.Normalized() * 1e-3;
        h = Cross(position, v);
    }
    const double hMag = h.Length();
    const Vec3d hHat = h / hMag;
    const double v2 = v.LengthSquared();

    const Vec3d eVec = (position * (v2 - mu / r) - v * Dot(position, v)) / mu;
    double ecc = eVec.Length();

    const double hxy = std::sqrt(h.x * h.x + h.y * h.y);
    orbit.inclination = std::atan2(hxy, h.z);

    // Ascending node direction n = z x h. For an equatorial orbit (prograde or
    // retrograde) use the x axis as the reference direction instead.
    Vec3d nodeDir{1.0, 0.0, 0.0};
    orbit.raan = 0.0;
    if (hxy > 1e-12 * hMag) {
        nodeDir = Vec3d{-h.y, h.x, 0.0} / hxy;
        orbit.raan = std::atan2(h.x, -h.y);
    }

    double trueAnomaly = 0.0;
    if (ecc > 1e-13) {
        const Vec3d eHat = eVec / ecc;
        orbit.argumentOfPeriapsis = std::atan2(Dot(Cross(nodeDir, eHat), hHat), Dot(nodeDir, eHat));
        trueAnomaly = std::atan2(Dot(Cross(eHat, position), hHat), Dot(eHat, position));
    } else {
        // Circular: periapsis is undefined, so place it at the node.
        ecc = 0.0;
        orbit.argumentOfPeriapsis = 0.0;
        trueAnomaly = std::atan2(Dot(Cross(nodeDir, position), hHat), Dot(nodeDir, position));
    }

    if (std::fabs(ecc - 1.0) < kParabolicGuard) {
        ecc = ecc < 1.0 ? 1.0 - kParabolicGuard : 1.0 + kParabolicGuard;
        const double p = hMag * hMag / mu;
        orbit.semiMajorAxis = p / (1.0 - ecc * ecc);
    } else {
        orbit.semiMajorAxis = 1.0 / (2.0 / r - v2 / mu);
    }
    orbit.eccentricity = ecc;

    if (ecc < 1.0) {
        orbit.meanAnomalyAtEpoch = MeanFromEccentricAnomaly(EccentricFromTrueAnomaly(trueAnomaly, ecc), ecc);
    } else {
        orbit.meanAnomalyAtEpoch = MeanFromHyperbolicAnomaly(HyperbolicFromTrueAnomaly(trueAnomaly, ecc), ecc);
    }
    return orbit;
}

Orbit Orbit::FromElements(double semiMajorAxis, double eccentricity, double inclination, double raan,
                          double argumentOfPeriapsis, double meanAnomalyAtEpoch, double epoch, double mu) {
    Orbit orbit;
    orbit.mu = mu;
    orbit.semiMajorAxis = semiMajorAxis;
    orbit.eccentricity = eccentricity;
    orbit.inclination = inclination;
    orbit.raan = raan;
    orbit.argumentOfPeriapsis = argumentOfPeriapsis;
    orbit.meanAnomalyAtEpoch = meanAnomalyAtEpoch;
    orbit.epoch = epoch;
    return orbit;
}

double Orbit::MeanMotion() const {
    const double a = std::fabs(semiMajorAxis);
    return std::sqrt(mu / (a * a * a));
}

double Orbit::Period() const {
    return IsElliptic() ? kTwoPi / MeanMotion() : std::numeric_limits<double>::infinity();
}

double Orbit::PeriapsisRadius() const {
    return semiMajorAxis * (1.0 - eccentricity);
}

double Orbit::ApoapsisRadius() const {
    return IsElliptic() ? semiMajorAxis * (1.0 + eccentricity) : std::numeric_limits<double>::infinity();
}

double Orbit::SemiLatusRectum() const {
    return semiMajorAxis * (1.0 - eccentricity * eccentricity);
}

double Orbit::SpecificEnergy() const {
    return -mu / (2.0 * semiMajorAxis);
}

double Orbit::SpecificAngularMomentum() const {
    return std::sqrt(mu * SemiLatusRectum());
}

Vec3d Orbit::Normal() const {
    const double si = std::sin(inclination);
    return {si * std::sin(raan), -si * std::cos(raan), std::cos(inclination)};
}

Vec3d Orbit::PeriapsisDirection() const {
    Vec3d p, q;
    PerifocalAxes(*this, p, q);
    return p;
}

double Orbit::MaxTrueAnomaly() const {
    return IsElliptic() ? kPi : std::acos(-1.0 / eccentricity);
}

double Orbit::MeanAnomalyAt(double t) const {
    const double m = meanAnomalyAtEpoch + MeanMotion() * (t - epoch);
    return IsElliptic() ? WrapAnglePi(m) : m;
}

double Orbit::TrueAnomalyAt(double t) const {
    const double m = MeanAnomalyAt(t);
    if (IsElliptic()) {
        return TrueFromEccentricAnomaly(SolveKeplerElliptic(m, eccentricity), eccentricity);
    }
    return TrueFromHyperbolicAnomaly(SolveKeplerHyperbolic(m, eccentricity), eccentricity);
}

StateVector Orbit::StateAt(double t) const {
    const double m = MeanAnomalyAt(t);
    const double ecc = eccentricity;
    double xp = 0.0, yp = 0.0, vxp = 0.0, vyp = 0.0;

    if (ecc < 1.0) {
        const double a = semiMajorAxis;
        const double eccAnomaly = SolveKeplerElliptic(m, ecc);
        const double cosE = std::cos(eccAnomaly), sinE = std::sin(eccAnomaly);
        const double b = std::sqrt(1.0 - ecc * ecc);
        const double r = a * (1.0 - ecc * cosE);
        xp = a * (cosE - ecc);
        yp = a * b * sinE;
        const double k = std::sqrt(mu * a) / r;
        vxp = -k * sinE;
        vyp = k * b * cosE;
    } else {
        const double a = -semiMajorAxis;  // positive
        const double hypAnomaly = SolveKeplerHyperbolic(m, ecc);
        const double coshH = std::cosh(hypAnomaly), sinhH = std::sinh(hypAnomaly);
        const double b = std::sqrt(ecc * ecc - 1.0);
        const double r = a * (ecc * coshH - 1.0);
        xp = a * (ecc - coshH);
        yp = a * b * sinhH;
        const double k = std::sqrt(mu * a) / r;
        vxp = -k * sinhH;
        vyp = k * b * coshH;
    }

    Vec3d p, q;
    PerifocalAxes(*this, p, q);
    return {p * xp + q * yp, p * vxp + q * vyp};
}

double Orbit::RadiusAtTrueAnomaly(double trueAnomaly) const {
    return SemiLatusRectum() / (1.0 + eccentricity * std::cos(trueAnomaly));
}

StateVector Orbit::StateAtTrueAnomaly(double trueAnomaly) const {
    Vec3d p, q;
    PerifocalAxes(*this, p, q);
    const double semiLatus = SemiLatusRectum();
    const double c = std::cos(trueAnomaly), s = std::sin(trueAnomaly);
    const double r = semiLatus / (1.0 + eccentricity * c);
    const double k = std::sqrt(mu / semiLatus);
    return {(p * c + q * s) * r, (p * -s + q * (eccentricity + c)) * k};
}

std::optional<double> Orbit::NextTimeAtTrueAnomaly(double trueAnomaly, double afterTime) const {
    const double n = MeanMotion();
    if (IsElliptic()) {
        const double target = MeanFromEccentricAnomaly(EccentricFromTrueAnomaly(trueAnomaly, eccentricity), eccentricity);
        const double now = MeanAnomalyAt(afterTime);
        const double delta = WrapAngle2Pi(target - now);
        return afterTime + delta / n;
    }
    const double nu = WrapAnglePi(trueAnomaly);
    if (std::fabs(nu) >= MaxTrueAnomaly()) {
        return std::nullopt;
    }
    const double target = MeanFromHyperbolicAnomaly(HyperbolicFromTrueAnomaly(nu, eccentricity), eccentricity);
    const double t = epoch + (target - meanAnomalyAtEpoch) / n;
    if (t < afterTime) {
        return std::nullopt;
    }
    return t;
}

double Orbit::TimeOfPeriapsis() const {
    const double m = IsElliptic() ? WrapAnglePi(meanAnomalyAtEpoch) : meanAnomalyAtEpoch;
    return epoch - m / MeanMotion();
}

}  // namespace astro
