// AstroCore: the Solar System at a fifth of its size (Constants.h). Physical data,
// on-rails body positions and body rotation. BodyId::Earth is the home planet: it has
// Earth's orbit, mass and air in proportion, and a surface of its own.
//
// Frames:
//  - Universe frame: heliocentric, ecliptic and mean equinox of J2000, metres.
//  - Body-centred inertial: axes parallel to the universe frame, origin at the body.
//  - Body-fixed: rotates with the body (IAU rotation model). z is the north
//    pole; x points to longitude 0 on the equator.
//
// Sources (public domain):
//  - Planets: E. M. Standish, "Keplerian Elements for Approximate Positions of
//    the Major Planets" (JPL SSD), Table 1, valid 1800-2050 AD.
//  - Moon: JPL SSD planetary satellite mean elements (ecliptic, J2000).
//  - GM and radii: JPL DE440 / NASA planetary fact sheets.
//  - Rotation: IAU WGCCRE reports (constant pole, linear prime meridian).
#pragma once

#include "Astro/AstroApi.h"

#include "Astro/Orbit.h"
#include "Astro/Vec3d.h"

namespace astro {

enum class BodyId : int {
    Sun = 0,
    Mercury,
    Venus,
    Earth,
    Moon,
    Mars,
    Jupiter,
    Saturn,
    Uranus,
    Neptune,
    Count
};

inline constexpr int kBodyCount = static_cast<int>(BodyId::Count);

enum class AtmosphereModel : int {
    None = 0,
    EarthUS76,
    Mars,
    // Venus, Titan and the gas giants arrive in Phase 5.
};

struct RotationModel {
    double poleRightAscensionDeg = 0.0;  // ICRF (equatorial J2000)
    double poleDeclinationDeg = 90.0;    // ICRF
    double primeMeridianAtJ2000Deg = 0.0;
    double rotationRateDegPerDay = 0.0;  // negative for retrograde rotators
};

struct BodyInfo {
    const char* name = "";
    BodyId id = BodyId::Sun;
    BodyId parent = BodyId::Sun;  // the Sun is its own parent
    double mu = 0.0;               // m^3/s^2
    double meanRadius = 0.0;       // m; terrain sea level for gameplay
    double equatorialRadius = 0.0; // m
    AtmosphereModel atmosphere = AtmosphereModel::None;
    double atmosphereHeight = 0.0; // m above meanRadius; vacuum above this
    RotationModel rotation;
};

ASTROCORE_API const BodyInfo& GetBody(BodyId id);

// Orbit of a body around its parent at time t (UT, s since J2000). These are
// osculating elements that drift slowly, so rebuild them for long spans. The
// Earth returns the Earth-Moon barycentre orbit; use BodyStateRelativeToParent
// for Earth's exact position. Calling this for the Sun is invalid.
ASTROCORE_API Orbit BodyOrbit(BodyId id, double t);

// Position and velocity of a body relative to its parent (zero for the Sun).
ASTROCORE_API StateVector BodyStateRelativeToParent(BodyId id, double t);

// Position and velocity in the universe frame (heliocentric ecliptic J2000).
ASTROCORE_API StateVector BodyStateHeliocentric(BodyId id, double t);

// Position and velocity of `body` relative to `reference`, in universe axes.
ASTROCORE_API StateVector BodyStateRelativeTo(BodyId body, BodyId reference, double t);

// Sphere-of-influence radius around the parent (infinity for the Sun).
ASTROCORE_API double BodySoiRadius(BodyId id);

// Rotation from body-fixed axes to universe (ecliptic J2000) axes at time t.
ASTROCORE_API Mat3d BodyFixedToEcliptic(BodyId id, double t);

// Unit north-pole axis in universe axes.
ASTROCORE_API Vec3d BodySpinAxis(BodyId id);

// Angular velocity vector in universe axes, rad/s.
ASTROCORE_API Vec3d BodyAngularVelocity(BodyId id);

// Sidereal rotation period, s (negative for retrograde rotators).
ASTROCORE_API double BodySiderealPeriod(BodyId id);

// Converts geodetic-style coordinates on a spherical body to body-fixed position.
ASTROCORE_API Vec3d LatLonAltToBodyFixed(double latitude, double longitude, double altitude, double radius);

struct LatLonAlt {
    double latitude = 0.0;   // rad
    double longitude = 0.0;  // rad, (-pi, pi]
    double altitude = 0.0;   // m above radius
};
ASTROCORE_API LatLonAlt BodyFixedToLatLonAlt(const Vec3d& bodyFixed, double radius);

}  // namespace astro
