#include "Astro/SolarSystem.h"

#include "Astro/Constants.h"
#include "Astro/Kepler.h"
#include "Astro/Soi.h"
#include "Astro/Time.h"

#include <array>
#include <cmath>
#include <limits>

namespace astro {

namespace {

// Real figures go in, this universe's come out (Constants.h).
constexpr double Length(double real) { return real * kUniverseScale; }
constexpr double Mu(double real) { return real * kUniverseScale * kUniverseScale; }

// Gravitational parameters, m^3/s^2 (planet alone, not planet+moons).
constexpr double kMuSun = Mu(1.32712440041e20);
constexpr double kMuMercury = Mu(2.2031868551e13);
constexpr double kMuVenus = Mu(3.24858592e14);
constexpr double kMuEarth = Mu(3.986004418e14);
constexpr double kMuMoon = Mu(4.902800118e12);
constexpr double kMuMars = Mu(4.282837e13);
constexpr double kMuJupiter = Mu(1.26686534e17);
constexpr double kMuSaturn = Mu(3.7931187e16);
constexpr double kMuUranus = Mu(5.793939e15);
constexpr double kMuNeptune = Mu(6.836529e15);

const std::array<BodyInfo, kBodyCount> kBodies = {{
    //  name       id                parent          mu          mean radius    eq. radius     atmosphere                    atmo height   rotation {RA, Dec, W0, rate}
    {"Sun",     BodyId::Sun,     BodyId::Sun,   kMuSun,     Length(695700000.0), Length(695700000.0), AtmosphereModel::None,      0.0,      {286.13, 63.87, 84.176, 14.1844000}},
    {"Mercury", BodyId::Mercury, BodyId::Sun,   kMuMercury, Length(2439700.0), Length(2440500.0),   AtmosphereModel::None,      0.0,      {281.0103, 61.4155, 329.5988, 6.1385108}},
    {"Venus",   BodyId::Venus,   BodyId::Sun,   kMuVenus,   Length(6051800.0), Length(6051800.0),   AtmosphereModel::None,      0.0,      {272.76, 67.16, 160.20, -1.4813688}},
    {"Earth",   BodyId::Earth,   BodyId::Sun,   kMuEarth,   Length(6371000.0), Length(6378137.0),   AtmosphereModel::EarthUS76, 140000.0 * kAirScale, {0.0, 90.0, 190.147, 360.9856235}},
    {"Moon",    BodyId::Moon,    BodyId::Earth, kMuMoon,    Length(1737400.0), Length(1738100.0),   AtmosphereModel::None,      0.0,      {269.9949, 66.5392, 38.3213, 13.17635815}},
    {"Mars",    BodyId::Mars,    BodyId::Sun,   kMuMars,    Length(3389500.0), Length(3396200.0),   AtmosphereModel::Mars,      125000.0 * kAirScale, {317.68143, 52.88650, 176.630, 350.89198226}},
    {"Jupiter", BodyId::Jupiter, BodyId::Sun,   kMuJupiter, Length(69911000.0), Length(71492000.0),  AtmosphereModel::None,      0.0,      {268.056595, 64.495303, 284.95, 870.5360000}},
    {"Saturn",  BodyId::Saturn,  BodyId::Sun,   kMuSaturn,  Length(58232000.0), Length(60268000.0),  AtmosphereModel::None,      0.0,      {40.589, 83.537, 38.90, 810.7939024}},
    {"Uranus",  BodyId::Uranus,  BodyId::Sun,   kMuUranus,  Length(25362000.0), Length(25559000.0),  AtmosphereModel::None,      0.0,      {257.311, -15.175, 203.81, -501.1600928}},
    {"Neptune", BodyId::Neptune, BodyId::Sun,   kMuNeptune, Length(24622000.0), Length(24764000.0),  AtmosphereModel::None,      0.0,      {299.36, 43.46, 249.978, 541.1397757}},
}};

// Standish Table 1: value at J2000 and rate per Julian century.
// a [au], e, I [deg], L mean longitude [deg], varpi longitude of perihelion [deg],
// Omega longitude of ascending node [deg].
struct PlanetElements {
    double a, e, inclination, meanLongitude, longitudeOfPerihelion, longitudeOfNode;
    double aRate, eRate, inclinationRate, meanLongitudeRate, longitudeOfPerihelionRate, longitudeOfNodeRate;
};

constexpr PlanetElements kMercury = {0.38709927, 0.20563593, 7.00497902, 252.25032350, 77.45779628, 48.33076593,
                                     0.00000037, 0.00001906, -0.00594749, 149472.67411175, 0.16047689, -0.12534081};
constexpr PlanetElements kVenus = {0.72333566, 0.00677672, 3.39467605, 181.97909950, 131.60246718, 76.67984255,
                                   0.00000390, -0.00004107, -0.00078890, 58517.81538729, 0.00268329, -0.27769418};
constexpr PlanetElements kEarthMoonBarycentre = {1.00000261, 0.01671123, -0.00001531, 100.46457166, 102.93768193, 0.0,
                                                 0.00000562, -0.00004392, -0.01294668, 35999.37244981, 0.32327364, 0.0};
constexpr PlanetElements kMars = {1.52371034, 0.09339410, 1.84969142, -4.55343205, -23.94362959, 49.55953891,
                                  0.00001847, 0.00007882, -0.00813131, 19140.30268499, 0.44441088, -0.29257343};
constexpr PlanetElements kJupiter = {5.20288700, 0.04838624, 1.30439695, 34.39644051, 14.72847983, 100.47390909,
                                     -0.00011607, -0.00013253, -0.00183714, 3034.74612775, 0.21252668, 0.20469106};
constexpr PlanetElements kSaturn = {9.53667594, 0.05386179, 2.48599187, 49.95424423, 92.59887831, 113.66242448,
                                    -0.00125060, -0.00050991, 0.00193609, 1222.49362201, -0.41897216, -0.28867794};
constexpr PlanetElements kUranus = {19.18916464, 0.04725744, 0.77263783, 313.23810451, 170.95427630, 74.01692503,
                                    -0.00196176, -0.00004397, -0.00242939, 428.48202785, 0.40805281, 0.04240589};
constexpr PlanetElements kNeptune = {30.06992276, 0.00859048, 1.77004347, -55.12002969, 44.96476227, 131.78422574,
                                     0.00026291, 0.00005105, 0.00035372, 218.45945325, -0.32241464, -0.00508664};

const PlanetElements* ElementsFor(BodyId id) {
    switch (id) {
        case BodyId::Mercury: return &kMercury;
        case BodyId::Venus: return &kVenus;
        case BodyId::Earth: return &kEarthMoonBarycentre;
        case BodyId::Mars: return &kMars;
        case BodyId::Jupiter: return &kJupiter;
        case BodyId::Saturn: return &kSaturn;
        case BodyId::Uranus: return &kUranus;
        case BodyId::Neptune: return &kNeptune;
        default: return nullptr;
    }
}

// The Kepler motion uses an effective mu = n^2 a^3 derived from the published
// mean motion, so position and velocity stay consistent with the ephemeris.
Orbit PlanetOrbit(const PlanetElements& el, double t) {
    const double centuries = JulianCenturiesSinceJ2000(t);
    const double a = (el.a + el.aRate * centuries) * kAU;
    const double ecc = el.e + el.eRate * centuries;
    const double inclination = (el.inclination + el.inclinationRate * centuries) * kDegToRad;
    const double meanLongitude = (el.meanLongitude + el.meanLongitudeRate * centuries) * kDegToRad;
    const double perihelion = (el.longitudeOfPerihelion + el.longitudeOfPerihelionRate * centuries) * kDegToRad;
    const double node = (el.longitudeOfNode + el.longitudeOfNodeRate * centuries) * kDegToRad;

    const double meanMotion = (el.meanLongitudeRate - el.longitudeOfPerihelionRate) * kDegToRad / kSecondsPerJulianCentury;
    const double muEffective = meanMotion * meanMotion * a * a * a;
    return Orbit::FromElements(a, ecc, inclination, node, perihelion - node, WrapAnglePi(meanLongitude - perihelion), t,
                               muEffective);
}

// Planet state relative to the Sun. The Kepler velocity only covers motion along
// the orbit, but the orbit itself drifts (perihelion and node precess, a/e/I
// change). That drift is added by differencing the position over +-1 day with
// the mean anomaly held fixed. The elements are linear in time, so this is
// accurate to ~1e-10 m/s.
StateVector PlanetState(const PlanetElements& el, double t) {
    const Orbit orbit = PlanetOrbit(el, t);
    StateVector state = orbit.StateAt(t);

    const double h = kSecondsPerDay;
    Orbit before = PlanetOrbit(el, t - h);
    Orbit after = PlanetOrbit(el, t + h);
    before.epoch = after.epoch = t;
    before.meanAnomalyAtEpoch = after.meanAnomalyAtEpoch = orbit.meanAnomalyAtEpoch;
    state.velocity += (after.PositionAt(t) - before.PositionAt(t)) / (2.0 * h);
    return state;
}

// Moon mean elements relative to Earth (JPL SSD), ecliptic J2000, epoch J2000.
constexpr double kMoonSemiMajorAxis = Length(384400e3);
constexpr double kMoonEccentricity = 0.0554;
constexpr double kMoonInclinationDeg = 5.16;
constexpr double kMoonArgPeriapsisDeg = 318.15;
constexpr double kMoonMeanAnomalyDeg = 135.27;
constexpr double kMoonNodeDeg = 125.08;
constexpr double kMoonSiderealMotionDegPerDay = 13.176358;
constexpr double kMoonApsidePeriodYears = 5.997;   // argument of periapsis advances
constexpr double kMoonNodePeriodYears = 18.600;    // node regresses

constexpr double kMoonArgPeRateDegPerDay = 360.0 / (kMoonApsidePeriodYears * kDaysPerJulianYear);
constexpr double kMoonNodeRateDegPerDay = -360.0 / (kMoonNodePeriodYears * kDaysPerJulianYear);
// Mean anomaly advances at the anomalistic rate: sidereal motion minus the
// motion of perigee (argPe rate + node rate).
constexpr double kMoonAnomalisticDegPerDay =
    kMoonSiderealMotionDegPerDay - (kMoonArgPeRateDegPerDay + kMoonNodeRateDegPerDay);

Orbit MoonOrbit(double t) {
    const double days = t / kSecondsPerDay;
    const double argPe = (kMoonArgPeriapsisDeg + kMoonArgPeRateDegPerDay * days) * kDegToRad;
    const double node = (kMoonNodeDeg + kMoonNodeRateDegPerDay * days) * kDegToRad;
    const double meanAnomaly = WrapAnglePi((kMoonMeanAnomalyDeg + kMoonAnomalisticDegPerDay * days) * kDegToRad);

    const double n = kMoonAnomalisticDegPerDay * kDegToRad / kSecondsPerDay;
    const double a = kMoonSemiMajorAxis;
    return Orbit::FromElements(a, kMoonEccentricity, kMoonInclinationDeg * kDegToRad, node, argPe, meanAnomaly, t,
                               n * n * a * a * a);
}

// Moon state relative to Earth. The orbit itself turns (periapsis advances about
// the orbit normal, the node regresses about the ecliptic pole), and that motion
// is added so the velocity is the true rate of change of position.
StateVector MoonState(double t) {
    const Orbit orbit = MoonOrbit(t);
    StateVector state = orbit.StateAt(t);
    const double argPeRate = kMoonArgPeRateDegPerDay * kDegToRad / kSecondsPerDay;
    const double nodeRate = kMoonNodeRateDegPerDay * kDegToRad / kSecondsPerDay;
    const Vec3d precession = orbit.Normal() * argPeRate + Vec3d{0.0, 0.0, 1.0} * nodeRate;
    state.velocity += Cross(precession, state.position);
    return state;
}

constexpr double kMoonMassFraction = kMuMoon / (kMuEarth + kMuMoon);

}  // namespace

const BodyInfo& GetBody(BodyId id) {
    return kBodies[static_cast<size_t>(id)];
}

Orbit BodyOrbit(BodyId id, double t) {
    if (id == BodyId::Moon) {
        return MoonOrbit(t);
    }
    const PlanetElements* el = ElementsFor(id);
    return el ? PlanetOrbit(*el, t) : Orbit{};
}

StateVector BodyStateRelativeToParent(BodyId id, double t) {
    if (id == BodyId::Sun) {
        return {};
    }
    if (id == BodyId::Moon) {
        return MoonState(t);
    }
    const StateVector state = PlanetState(*ElementsFor(id), t);
    if (id == BodyId::Earth) {
        // The ephemeris gives the Earth-Moon barycentre; Earth sits opposite the Moon.
        const StateVector moon = MoonState(t);
        return {state.position - moon.position * kMoonMassFraction, state.velocity - moon.velocity * kMoonMassFraction};
    }
    return state;
}

StateVector BodyStateHeliocentric(BodyId id, double t) {
    if (id == BodyId::Sun) {
        return {};
    }
    StateVector state = BodyStateRelativeToParent(id, t);
    const BodyId parent = GetBody(id).parent;
    if (parent != BodyId::Sun) {
        const StateVector parentState = BodyStateHeliocentric(parent, t);
        state.position += parentState.position;
        state.velocity += parentState.velocity;
    }
    return state;
}

StateVector BodyStateRelativeTo(BodyId body, BodyId reference, double t) {
    if (body == reference) {
        return {};
    }
    // Direct parent/child pairs avoid differencing two ~1e11 m heliocentric vectors.
    if (GetBody(body).parent == reference) {
        return BodyStateRelativeToParent(body, t);
    }
    if (GetBody(reference).parent == body) {
        const StateVector s = BodyStateRelativeToParent(reference, t);
        return {-s.position, -s.velocity};
    }
    const StateVector a = BodyStateHeliocentric(body, t);
    const StateVector b = BodyStateHeliocentric(reference, t);
    return {a.position - b.position, a.velocity - b.velocity};
}

double BodySoiRadius(BodyId id) {
    if (id == BodyId::Sun) {
        return std::numeric_limits<double>::infinity();
    }
    const BodyInfo& body = GetBody(id);
    const double a = (id == BodyId::Moon) ? kMoonSemiMajorAxis : ElementsFor(id)->a * kAU;
    return SoiRadius(a, body.mu, GetBody(body.parent).mu);
}

Mat3d BodyFixedToEcliptic(BodyId id, double t) {
    const RotationModel& rot = GetBody(id).rotation;
    const double days = t / kSecondsPerDay;
    const double w = WrapAngle2Pi((rot.primeMeridianAtJ2000Deg + rot.rotationRateDegPerDay * days) * kDegToRad);
    const double ra = rot.poleRightAscensionDeg * kDegToRad;
    const double dec = rot.poleDeclinationDeg * kDegToRad;
    // body-fixed -> ICRF: Rz(90 + RA) Rx(90 - Dec) Rz(W); ICRF -> ecliptic: Rx(-obliquity).
    return Mat3d::RotationX(-kObliquityJ2000) * Mat3d::RotationZ(kHalfPi + ra) * Mat3d::RotationX(kHalfPi - dec) *
           Mat3d::RotationZ(w);
}

Vec3d BodySpinAxis(BodyId id) {
    return BodyFixedToEcliptic(id, 0.0).Column(2);
}

Vec3d BodyAngularVelocity(BodyId id) {
    const double rate = GetBody(id).rotation.rotationRateDegPerDay * kDegToRad / kSecondsPerDay;
    return BodySpinAxis(id) * rate;
}

double BodySiderealPeriod(BodyId id) {
    return 360.0 / GetBody(id).rotation.rotationRateDegPerDay * kSecondsPerDay;
}

Vec3d LatLonAltToBodyFixed(double latitude, double longitude, double altitude, double radius) {
    const double r = radius + altitude;
    const double cosLat = std::cos(latitude);
    return {r * cosLat * std::cos(longitude), r * cosLat * std::sin(longitude), r * std::sin(latitude)};
}

LatLonAlt BodyFixedToLatLonAlt(const Vec3d& bodyFixed, double radius) {
    LatLonAlt out;
    const double horizontal = std::sqrt(bodyFixed.x * bodyFixed.x + bodyFixed.y * bodyFixed.y);
    out.latitude = std::atan2(bodyFixed.z, horizontal);
    out.longitude = std::atan2(bodyFixed.y, bodyFixed.x);
    out.altitude = bodyFixed.Length() - radius;
    return out;
}

}  // namespace astro
