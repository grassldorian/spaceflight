#include "TestFramework.h"
#include "TestUtil.h"

#include "Astro/Constants.h"
#include "Astro/Eclipse.h"
#include "Astro/SolarSystem.h"
#include "Astro/Time.h"

#include <cmath>

using namespace astro;

ASTRO_TEST("Eclipse/how much of a disc another leaves") {
    ASTRO_CHECK(VisibleShare(1.0, 1.0, 2.5) == 1.0);
    ASTRO_CHECK(VisibleShare(1.0, 1.1, 0.05) == 0.0);
    ASTRO_CHECK_NEAR(VisibleShare(1.0, 0.5, 0.2), 0.75, 1e-12);  // a ring
    // The lens of two equal discs one radius apart.
    ASTRO_CHECK_NEAR(VisibleShare(1.0, 1.0, 1.0), 1.0 - (2.0 * kPi / 3.0 - std::sqrt(3.0) / 2.0) / kPi, 1e-12);
    // A limb that is all but straight, through the middle.
    ASTRO_CHECK_NEAR(VisibleShare(0.001, 1.0, 1.0), 0.5, 1e-3);
    double last = 1.0;
    for (double d = 2.2; d >= 0.0; d -= 0.01) {
        const double share = VisibleShare(1.0, 1.05, d);
        ASTRO_CHECK(share <= last + 1e-12);
        last = share;
    }
}

ASTRO_TEST("Eclipse/the Moon hides the Sun, and the Earth hides it from the Moon") {
    const double start = SecondsSinceJ2000FromCalendar({2026, 12, 1, 15, 0, 0.0});
    const auto solar = FindEclipse(BodyId::Moon, BodyId::Earth, start, 1500.0);
    ASTRO_CHECK(solar.has_value());
    if (solar) {
        ASTRO_CHECK(solar->time > start);
        ASTRO_CHECK_NEAR(solar->ground.Length(), GetBody(BodyId::Earth).meanRadius, 1.0);
        ASTRO_CHECK(solar->share < 0.16);  // total, or a ring
        // The real one is on 6 February 2027 around 16:00 UT, a ring with 14% of the Sun left.
        ASTRO_CHECK_NEAR(solar->time, SecondsSinceJ2000FromCalendar({2027, 2, 6, 16, 0, 0.0}), 2.0 * 3600.0);
        const Vec3d earth = BodyStateHeliocentric(BodyId::Earth, solar->time).position;
        ASTRO_CHECK(Dot(solar->ground, earth) < 0.0);  // by day
        const Vec3d aside = Cross(solar->ground, earth).Normalized() * 5000.0e3 * kUniverseScale;
        ASTRO_CHECK(SunShare(BodyId::Moon, earth + solar->ground + aside, solar->time) > 0.9);
        ASTRO_CHECK(AngleBetween(BodyStateRelativeTo(BodyId::Moon, BodyId::Earth, solar->time).position, -earth) < 0.03);  // a new moon
    }
    const auto lunar = FindEclipse(BodyId::Earth, BodyId::Moon, start, 1500.0);
    ASTRO_CHECK(lunar.has_value());
    if (lunar) {
        const Vec3d then = BodyStateHeliocentric(BodyId::Moon, lunar->time).position;
        const Vec3d dayAfter = BodyStateHeliocentric(BodyId::Moon, lunar->time + kSecondsPerDay).position;
        ASTRO_CHECK(SunShare(BodyId::Earth, then, lunar->time) == 0.0);
        ASTRO_CHECK(SunShare(BodyId::Earth, dayAfter, lunar->time + kSecondsPerDay) == 1.0);
    }
}

ASTRO_TEST("Eclipse/a body's own night side is in its shadow") {
    const double t = 8.5e8;
    const Vec3d moon = BodyStateHeliocentric(BodyId::Moon, t).position;
    const double r = GetBody(BodyId::Moon).meanRadius + 2.0;
    ASTRO_CHECK(SunShare(BodyId::Moon, moon + moon.Normalized() * r, t) == 0.0);
    ASTRO_CHECK(SunShare(BodyId::Moon, moon - moon.Normalized() * r, t) == 1.0);
    ASTRO_CHECK(SunShare(BodyId::Moon, moon + moon.Normalized() * (5.0 * r), t) == 0.0);
    ASTRO_CHECK(SunShare(BodyId::Moon, moon + moon.Normalized() * (400.0 * r), t) > 0.2);  // past the tip of its umbra
}
