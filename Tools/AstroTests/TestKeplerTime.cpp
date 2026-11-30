#include "TestFramework.h"
#include "TestUtil.h"

#include "Astro/Constants.h"
#include "Astro/Kepler.h"
#include "Astro/Time.h"

#include <algorithm>
#include <cmath>

using namespace astro;

TEST_CASE("Kepler/elliptic solver satisfies Kepler's equation for e in [0, 0.9999]") {
    const double eccentricities[] = {0.0, 1e-6, 0.01, 0.1, 0.3, 0.5, 0.7, 0.9, 0.97, 0.99, 0.999, 0.9999};
    double worst = 0.0;
    for (double e : eccentricities) {
        for (int k = -400; k <= 400; ++k) {
            const double m = k * 0.01 * kPi;  // spans [-4 pi, 4 pi]
            const double ecc = SolveKeplerElliptic(m, e);
            worst = std::max(worst, std::fabs(ecc - e * std::sin(ecc) - m));
        }
        // Tiny mean anomalies are the hardest case at high eccentricity.
        for (double m : {1e-12, -1e-9, 1e-6, -1e-4}) {
            const double ecc = SolveKeplerElliptic(m, e);
            worst = std::max(worst, std::fabs(ecc - e * std::sin(ecc) - m));
        }
    }
    CHECK_NEAR(worst, 0.0, 1e-13);
}

TEST_CASE("Kepler/elliptic solver keeps whole revolutions") {
    const double m = 7.0 * kTwoPi + 0.5;
    const double ecc = SolveKeplerElliptic(m, 0.3);
    CHECK_NEAR(ecc - 0.3 * std::sin(ecc), m, 1e-12);
    CHECK(ecc > 7.0 * kTwoPi && ecc < 8.0 * kTwoPi);
}

TEST_CASE("Kepler/hyperbolic solver satisfies Kepler's equation for e in [1.0001, 20]") {
    const double eccentricities[] = {1.0001, 1.01, 1.1, 1.5, 2.0, 5.0, 20.0};
    double worst = 0.0;
    for (double e : eccentricities) {
        for (int k = -500; k <= 500; ++k) {
            const double m = k * 0.1;  // [-50, 50]
            const double h = SolveKeplerHyperbolic(m, e);
            const double residual = std::fabs(e * std::sinh(h) - h - m) / std::max(1.0, std::fabs(m));
            worst = std::max(worst, residual);
        }
    }
    CHECK_NEAR(worst, 0.0, 1e-13);
}

TEST_CASE("Kepler/anomaly conversions round-trip") {
    double worst = 0.0;
    for (double e : {0.0, 0.2, 0.7, 0.95}) {
        for (int k = -17; k <= 17; ++k) {
            const double nu = k * 0.18;
            worst = std::max(worst, std::fabs(TrueFromEccentricAnomaly(EccentricFromTrueAnomaly(nu, e), e) - nu));
        }
    }
    for (double e : {1.05, 1.5, 3.0}) {
        const double limit = std::acos(-1.0 / e);
        for (int k = -9; k <= 9; ++k) {
            const double nu = k * 0.1 * limit;
            worst = std::max(worst, std::fabs(TrueFromHyperbolicAnomaly(HyperbolicFromTrueAnomaly(nu, e), e) - nu));
        }
    }
    CHECK_NEAR(worst, 0.0, 1e-12);
}

TEST_CASE("Kepler/angle wrapping") {
    CHECK_NEAR(WrapAnglePi(3.0 * kPi), -kPi, 1e-12);
    CHECK_NEAR(WrapAnglePi(-0.5), -0.5, 1e-15);
    CHECK_NEAR(WrapAngle2Pi(-0.5), kTwoPi - 0.5, 1e-15);
    CHECK_NEAR(WrapAngle2Pi(5.0 * kTwoPi + 1.0), 1.0, 1e-12);
}

TEST_CASE("Time/J2000 epoch is JD 2451545.0") {
    CHECK_NEAR(JulianDateFromCalendar({2000, 1, 1, 12, 0, 0.0}), 2451545.0, 1e-9);
    CHECK_NEAR(SecondsSinceJ2000FromCalendar({2000, 1, 1, 12, 0, 0.0}), 0.0, 1e-6);
}

TEST_CASE("Time/Sputnik launch date (Meeus example 7.a)") {
    // 1957 October 4.81 = JD 2436116.31
    CHECK_NEAR(JulianDateFromCalendar({1957, 10, 4, 19, 26, 24.0}), 2436116.31, 1e-6);
}

TEST_CASE("Time/calendar round-trip") {
    const CalendarDate in{2024, 7, 5, 5, 6, 30.25};
    const CalendarDate out = CalendarFromSecondsSinceJ2000(SecondsSinceJ2000FromCalendar(in));
    CHECK(out.year == 2024 && out.month == 7 && out.day == 5 && out.hour == 5 && out.minute == 6);
    CHECK_NEAR(out.second, 30.25, 1e-3);

    const CalendarDate leap = CalendarFromJulianDate(JulianDateFromCalendar({2024, 2, 29, 23, 59, 59.0}));
    CHECK(leap.month == 2 && leap.day == 29 && leap.hour == 23 && leap.minute == 59);

    const CalendarDate epoch = CalendarFromJulianDate(kJ2000JulianDate);
    CHECK(epoch.year == 2000 && epoch.month == 1 && epoch.day == 1 && epoch.hour == 12 && epoch.minute == 0);
}
