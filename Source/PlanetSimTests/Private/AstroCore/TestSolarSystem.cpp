#include "TestFramework.h"
#include "TestUtil.h"

#include "Astro/Constants.h"
#include "Astro/Kepler.h"
#include "Astro/SolarSystem.h"
#include "Astro/Time.h"

#include <algorithm>
#include <cmath>

using namespace astro;

namespace {

double At(int year, int month, int day, int hour, int minute) {
    return SecondsSinceJ2000FromCalendar({year, month, day, hour, minute, 0.0});
}

double DistanceAU(BodyId a, BodyId b, double t) {
    return Distance(BodyStateHeliocentric(a, t).position, BodyStateHeliocentric(b, t).position) / kAU;
}

Vec3d FiniteDifferenceVelocity(BodyId id, double t, double dt) {
    const Vec3d before = BodyStateRelativeToParent(id, t - dt).position;
    const Vec3d after = BodyStateRelativeToParent(id, t + dt).position;
    return (after - before) / (2.0 * dt);
}

}  // namespace

ASTRO_TEST("SolarSystem/body table is consistent") {
    for (int i = 0; i < kBodyCount; ++i) {
        const BodyInfo& body = GetBody(static_cast<BodyId>(i));
        ASTRO_CHECK(static_cast<int>(body.id) == i);
        ASTRO_CHECK(body.mu > 0.0 && body.meanRadius > 0.0);
    }
    ASTRO_CHECK(GetBody(BodyId::Moon).parent == BodyId::Earth);
    ASTRO_CHECK(GetBody(BodyId::Mars).parent == BodyId::Sun);
}

ASTRO_TEST("SolarSystem/Earth perihelion and aphelion distances in 2024") {
    // Perihelion 2024-01-03 00:39 UTC at 147,100,632 km; aphelion 2024-07-05 05:06 UTC at 152,099,968 km.
    ASTRO_CHECK_NEAR(DistanceAU(BodyId::Earth, BodyId::Sun, At(2024, 1, 3, 0, 39)), 147100632e3 * kUniverseScale / kAU, 2e-4);
    ASTRO_CHECK_NEAR(DistanceAU(BodyId::Earth, BodyId::Sun, At(2024, 7, 5, 5, 6)), 152099968e3 * kUniverseScale / kAU, 2e-4);
}

ASTRO_TEST("SolarSystem/Mars close approaches of 2003 and 2018") {
    // 2003-08-27 09:51 UTC: 55,758,006 km. 2018-07-31 07:50 UTC: 57,590,630 km.
    ASTRO_CHECK_NEAR(DistanceAU(BodyId::Earth, BodyId::Mars, At(2003, 8, 27, 9, 51)), 55758006e3 * kUniverseScale / kAU, 1e-3);
    ASTRO_CHECK_NEAR(DistanceAU(BodyId::Earth, BodyId::Mars, At(2018, 7, 31, 7, 50)), 57590630e3 * kUniverseScale / kAU, 1e-3);
}

ASTRO_TEST("SolarSystem/Earth heliocentric longitude and speed at J2000") {
    const StateVector earth = BodyStateHeliocentric(BodyId::Earth, 0.0);
    const double longitude = std::atan2(earth.position.y, earth.position.x) * kRadToDeg;
    ASTRO_CHECK_NEAR(longitude, 100.380, 0.01);  // mean longitude 100.465 minus the equation of centre
    ASTRO_CHECK_NEAR(earth.position.z / kAU, 0.0, 1e-4);
    ASTRO_CHECK_NEAR(earth.velocity.Length() / 1000.0, 30.28 * kTimeScale, 0.025);  // near perihelion in early January
}

ASTRO_TEST("SolarSystem/planet distances stay within their orbits") {
    for (int month = 0; month < 12 * 12; month += 7) {
        const double t = At(2000 + month / 12, 1 + month % 12, 1, 0, 0);
        const double jupiter = DistanceAU(BodyId::Jupiter, BodyId::Sun, t);
        ASTRO_CHECK(jupiter > 4.94 && jupiter < 5.47);
        const double mercury = DistanceAU(BodyId::Mercury, BodyId::Sun, t);
        ASTRO_CHECK(mercury > 0.30 && mercury < 0.47);
        const double neptune = DistanceAU(BodyId::Neptune, BodyId::Sun, t);
        ASTRO_CHECK(neptune > 29.7 && neptune < 30.4);
    }
}

ASTRO_TEST("SolarSystem/Moon distance and sidereal month") {
    double minKm = 1e12, maxKm = 0.0;
    for (int hour = 0; hour < 24 * 60; ++hour) {
        const double km = BodyStateRelativeToParent(BodyId::Moon, hour * 3600.0 * kTimeScale).position.Length() / 1000.0;
        minKm = std::min(minKm, km);
        maxKm = std::max(maxKm, km);
    }
    ASTRO_CHECK(minKm > 356000.0 * kUniverseScale && minKm < 370000.0 * kUniverseScale);
    ASTRO_CHECK(maxKm > 400000.0 * kUniverseScale && maxKm < 407000.0 * kUniverseScale);

    const double siderealMonth = 27.321661 * kSecondsPerDay;
    const Vec3d a = BodyStateRelativeToParent(BodyId::Moon, 0.0).position;
    const Vec3d b = BodyStateRelativeToParent(BodyId::Moon, siderealMonth).position;
    ASTRO_CHECK(AngleBetween(a, b) * kRadToDeg < 1.0);
}

ASTRO_TEST("SolarSystem/body velocities match the motion of their positions") {
    const double t = At(2030, 3, 14, 6, 0);
    ASTRO_CHECK_NEAR(Distance(BodyStateRelativeToParent(BodyId::Mars, t).velocity, FiniteDifferenceVelocity(BodyId::Mars, t, 60.0)), 0.0, 0.01);
    ASTRO_CHECK_NEAR(Distance(BodyStateRelativeToParent(BodyId::Moon, t).velocity, FiniteDifferenceVelocity(BodyId::Moon, t, 60.0)), 0.0, 0.01);
    ASTRO_CHECK_NEAR(Distance(BodyStateRelativeToParent(BodyId::Earth, t).velocity, FiniteDifferenceVelocity(BodyId::Earth, t, 60.0)), 0.0, 0.01);
}

ASTRO_TEST("SolarSystem/Earth and Moon orbit the barycentre") {
    const double t = At(2025, 6, 1, 0, 0);
    const StateVector earth = BodyStateHeliocentric(BodyId::Earth, t);
    const StateVector moon = BodyStateHeliocentric(BodyId::Moon, t);
    const double muE = GetBody(BodyId::Earth).mu, muM = GetBody(BodyId::Moon).mu;
    const Vec3d barycentre = (earth.position * muE + moon.position * muM) / (muE + muM);
    const Vec3d emb = BodyOrbit(BodyId::Earth, t).StateAt(t).position;
    ASTRO_CHECK_NEAR(Distance(barycentre, emb), 0.0, 1e-3);
}

ASTRO_TEST("Rotation/Earth axis, sidereal day and prime meridian") {
    ASTRO_CHECK_NEAR(AngleBetween(BodySpinAxis(BodyId::Earth), {0.0, 0.0, 1.0}) * kRadToDeg, kObliquityJ2000 * kRadToDeg, 1e-9);
    ASTRO_CHECK_NEAR(BodySiderealPeriod(BodyId::Earth), 86164.0905 * kTimeScale, 0.01);

    // At J2000 the Greenwich meridian is at right ascension 90 + 190.147 = 280.147 deg (IAU),
    // close to the classical GMST of 280.46 deg.
    const Vec3d meridianEcliptic = BodyFixedToEcliptic(BodyId::Earth, 0.0) * Vec3d{1.0, 0.0, 0.0};
    const Vec3d meridianEquatorial = Mat3d::RotationX(kObliquityJ2000) * meridianEcliptic;
    const double ra = WrapAngle2Pi(std::atan2(meridianEquatorial.y, meridianEquatorial.x)) * kRadToDeg;
    ASTRO_CHECK_NEAR(ra, 280.147, 1e-6);
    ASTRO_CHECK_NEAR(ra, 280.46, 0.5);
    ASTRO_CHECK_NEAR(meridianEquatorial.z, 0.0, 1e-12);
}

ASTRO_TEST("Rotation/Mars obliquity, Venus retrograde, matrices orthonormal") {
    const Vec3d marsOrbitNormal = BodyOrbit(BodyId::Mars, 0.0).Normal();
    ASTRO_CHECK_NEAR(AngleBetween(BodySpinAxis(BodyId::Mars), marsOrbitNormal) * kRadToDeg, 25.19, 0.1);
    ASTRO_CHECK_NEAR(BodySiderealPeriod(BodyId::Venus) / kSecondsPerDay, -243.02, 0.05);

    for (int i = 0; i < kBodyCount; ++i) {
        const Mat3d m = BodyFixedToEcliptic(static_cast<BodyId>(i), 1.0e8);
        const Mat3d product = m * m.Transposed();
        double worst = 0.0;
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                worst = std::max(worst, std::fabs(product.m[r][c] - (r == c ? 1.0 : 0.0)));
            }
        }
        ASTRO_CHECK_NEAR(worst, 0.0, 1e-12);
    }
}

ASTRO_TEST("Rotation/launch site surface speed and lat-lon round-trip") {
    const BodyInfo& earth = GetBody(BodyId::Earth);
    const double latitude = 28.5 * kDegToRad;  // a Florida launch site
    const Vec3d siteBodyFixed = LatLonAltToBodyFixed(latitude, -80.6 * kDegToRad, 0.0, earth.meanRadius);
    const Vec3d siteEcliptic = BodyFixedToEcliptic(BodyId::Earth, 0.0) * siteBodyFixed;
    const double surfaceSpeed = Cross(BodyAngularVelocity(BodyId::Earth), siteEcliptic).Length();
    ASTRO_CHECK_NEAR(surfaceSpeed, 408.3 * kTimeScale, 0.3);

    const LatLonAlt back = BodyFixedToLatLonAlt(LatLonAltToBodyFixed(-0.3, 2.5, 1234.0, earth.meanRadius), earth.meanRadius);
    ASTRO_CHECK_NEAR(back.latitude, -0.3, 1e-12);
    ASTRO_CHECK_NEAR(back.longitude, 2.5, 1e-12);
    ASTRO_CHECK_NEAR(back.altitude, 1234.0, 1e-6);
}
