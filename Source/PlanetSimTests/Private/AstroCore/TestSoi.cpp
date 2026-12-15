#include "TestFramework.h"

#include "Astro/Constants.h"
#include "Astro/Maneuvers.h"
#include "Astro/SolarSystem.h"
#include "Astro/Soi.h"

#include <cmath>

using namespace astro;

namespace {

constexpr double kMuEarth = 3.986004418e14;
constexpr double kMuMoon = 4.902800118e12;
constexpr double kMoonDistance = 384400e3;

// Moon on a circular, equatorial test orbit with the given angle at t = 0.
Orbit TestMoonOrbit(double angleAtZero) {
    const double v = CircularSpeed(kMoonDistance, kMuEarth + kMuMoon);
    const Vec3d r{kMoonDistance * std::cos(angleAtZero), kMoonDistance * std::sin(angleAtZero), 0.0};
    const Vec3d vel{-v * std::sin(angleAtZero), v * std::cos(angleAtZero), 0.0};
    return Orbit::FromStateVector(r, vel, kMuEarth + kMuMoon, 0.0);
}

}  // namespace

ASTRO_TEST("SOI/radii of the Moon, Earth and Mars") {
    ASTRO_CHECK_NEAR(BodySoiRadius(BodyId::Moon) / 1000.0, 66170.0 * kUniverseScale, 60.0);
    ASTRO_CHECK_NEAR(BodySoiRadius(BodyId::Earth) / 1000.0, 924650.0 * kUniverseScale, 1000.0);
    ASTRO_CHECK_NEAR(BodySoiRadius(BodyId::Mars) / 1000.0, 577500.0 * kUniverseScale, 1000.0);
    ASTRO_CHECK(std::isinf(BodySoiRadius(BodyId::Sun)));
}

ASTRO_TEST("SOI/entry into the Moon's SOI on a Hohmann-style transfer") {
    const double rp = 6571e3;
    const double a = 0.5 * (rp + kMoonDistance);
    const Orbit vessel = Orbit::FromStateVector({rp, 0.0, 0.0}, {0.0, VisVivaSpeed(rp, a, kMuEarth), 0.0}, kMuEarth, 0.0);
    const double transferTime = 0.5 * vessel.Period();

    // Phase the Moon so it reaches the apoapsis point (angle pi) when the vessel does.
    const double moonRate = std::sqrt((kMuEarth + kMuMoon) / (kMoonDistance * kMoonDistance * kMoonDistance));
    const Orbit moon = TestMoonOrbit(kPi - moonRate * transferTime);
    const double soi = SoiRadius(kMoonDistance, kMuMoon, kMuEarth);

    const auto entry = FindSoiEntryTime(vessel, moon, soi, 0.0, transferTime);
    ASTRO_CHECK(entry.has_value());
    if (entry) {
        ASTRO_CHECK(*entry < transferTime);
        ASTRO_CHECK(*entry > 0.5 * transferTime);
        const double gapAtEntry = Distance(vessel.PositionAt(*entry), moon.PositionAt(*entry)) - soi;
        ASTRO_CHECK(gapAtEntry <= 0.0);
        ASTRO_CHECK_NEAR(gapAtEntry, 0.0, 1.0);  // within 1 m of the boundary
        ASTRO_CHECK(Distance(vessel.PositionAt(*entry - 10.0), moon.PositionAt(*entry - 10.0)) > soi);
    }

    // With the Moon on the wrong side, there is no encounter in the window.
    const Orbit farMoon = TestMoonOrbit(0.0);
    ASTRO_CHECK(!FindSoiEntryTime(vessel, farMoon, soi, 0.0, transferTime).has_value());
}

ASTRO_TEST("SOI/exit time for hyperbolic and eccentric orbits") {
    const double soi = BodySoiRadius(BodyId::Earth);
    const double rp = 6571e3;

    // Escape trajectory with v_inf = 3 km/s.
    const double vEscape = std::sqrt(EscapeSpeed(rp, kMuEarth) * EscapeSpeed(rp, kMuEarth) + 3000.0 * 3000.0);
    const Orbit escape = Orbit::FromStateVector({rp, 0.0, 0.0}, {0.0, vEscape, 0.0}, kMuEarth, 0.0);
    const auto exit = FindSoiExitTime(escape, soi, 0.0);
    ASTRO_CHECK(exit.has_value());
    if (exit) {
        ASTRO_CHECK_NEAR(escape.PositionAt(*exit).Length(), soi, 1.0);
        ASTRO_CHECK(Dot(escape.StateAt(*exit).position, escape.StateAt(*exit).velocity) > 0.0);  // outbound
    }

    // Low orbit never leaves.
    const Orbit low = Orbit::FromStateVector({rp, 0.0, 0.0}, {0.0, CircularSpeed(rp, kMuEarth), 0.0}, kMuEarth, 0.0);
    ASTRO_CHECK(!FindSoiExitTime(low, soi, 0.0).has_value());

    // Very eccentric bound orbit with apoapsis beyond the SOI leaves on the way out.
    const double a = 0.5 * (rp + 2.0 * soi);
    const Orbit eccentric = Orbit::FromStateVector({rp, 0.0, 0.0}, {0.0, VisVivaSpeed(rp, a, kMuEarth), 0.0}, kMuEarth, 0.0);
    const auto eccentricExit = FindSoiExitTime(eccentric, soi, 0.0);
    ASTRO_CHECK(eccentricExit.has_value());
    if (eccentricExit) {
        ASTRO_CHECK(*eccentricExit < 0.5 * eccentric.Period());
        ASTRO_CHECK_NEAR(eccentric.PositionAt(*eccentricExit).Length(), soi, 1.0);
    }
}
