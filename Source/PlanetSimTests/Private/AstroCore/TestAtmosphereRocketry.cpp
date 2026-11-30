#include "TestFramework.h"

#include "Astro/Atmosphere.h"
#include "Astro/Constants.h"
#include "Astro/Rocketry.h"
#include "Astro/SolarSystem.h"

#include <cmath>

using namespace astro;

ASTRO_TEST("Atmosphere/US76 matches the standard tables") {
    // Reference values: U.S. Standard Atmosphere 1976, geometric altitude.
    struct Row { double altitude, temperature, pressure, density; };
    const Row rows[] = {
        {0.0, 288.15, 101325.0, 1.2250},
        {11000.0, 216.77, 22700.0, 0.36480},
        {20000.0, 216.65, 5529.3, 0.088910},
        {30000.0, 226.51, 1197.0, 0.018410},
        {50000.0, 270.65, 79.779, 1.0269e-3},
        {80000.0, 198.64, 1.0524, 1.8458e-5},
        {100000.0, 195.08, 3.2011e-2, 5.604e-7},
        {150000.0, 634.39, 4.5422e-4, 2.076e-9},
    };
    for (const Row& row : rows) {
        const AtmosphereSample s = SampleUS76(row.altitude);
        ASTRO_CHECK_REL(s.temperature, row.temperature, 1e-3);
        ASTRO_CHECK_REL(s.pressure, row.pressure, 1e-3);
        ASTRO_CHECK_REL(s.density, row.density, 1e-3);
    }
    ASTRO_CHECK_NEAR(SampleUS76(0.0).speedOfSound, 340.29, 0.05);
}

ASTRO_TEST("Atmosphere/US76 is continuous at 86 km and decreases with height") {
    const AtmosphereSample below = SampleUS76(85999.0);
    const AtmosphereSample above = SampleUS76(86000.0);
    ASTRO_CHECK_REL(above.density, below.density, 5e-3);
    ASTRO_CHECK_REL(above.pressure, below.pressure, 5e-3);

    double previous = SampleUS76(-1000.0).density;
    bool monotonic = true;
    for (double z = -500.0; z <= 1000000.0; z += 500.0) {
        const double d = SampleUS76(z).density;
        monotonic = monotonic && d < previous;
        previous = d;
    }
    ASTRO_CHECK(monotonic);
    ASTRO_CHECK(SampleUS76(1000001.0).density == 0.0);
}

ASTRO_TEST("Atmosphere/body lookup returns vacuum above the atmosphere and on airless bodies") {
    const BodyInfo& earth = GetBody(BodyId::Earth);
    ASTRO_CHECK_REL(SampleAtmosphere(earth, 0.0).density, 1.2250, 1e-4);
    ASTRO_CHECK(SampleAtmosphere(earth, earth.atmosphereHeight + 1.0).pressure == 0.0);
    ASTRO_CHECK(SampleAtmosphere(GetBody(BodyId::Moon), 0.0).pressure == 0.0);
}

ASTRO_TEST("Atmosphere/Mars surface conditions") {
    const AtmosphereSample s = SampleAtmosphere(GetBody(BodyId::Mars), 0.0);
    ASTRO_CHECK_NEAR(s.pressure, 699.0, 1e-9);
    ASTRO_CHECK(s.density > 0.012 && s.density < 0.020);
    ASTRO_CHECK_NEAR(s.speedOfSound, 240.0, 15.0);
    ASTRO_CHECK(SampleMars(100000.0).temperature >= 140.0);
}

ASTRO_TEST("Rocketry/rocket equation, burn time and TWR") {
    ASTRO_CHECK_NEAR(DeltaV(300.0, 1000.0, 500.0), 300.0 * kG0 * std::log(2.0), 1e-9);
    const double dv = DeltaV(300.0, 1000.0, 500.0);
    // 10 kN at Isp 300 s burns 3.399 kg/s, so 500 kg takes ~147.1 s.
    ASTRO_CHECK_NEAR(BurnTime(dv, 10000.0, 300.0, 1000.0), 147.10, 0.01);
    ASTRO_CHECK_NEAR(MassFlowRate(10000.0, 300.0), 3.3990, 1e-4);
    const double g = SurfaceGravity(GetBody(BodyId::Earth).mu, GetBody(BodyId::Earth).meanRadius);
    ASTRO_CHECK_NEAR(g, 9.82, 0.01);
    ASTRO_CHECK_NEAR(ThrustToWeight(2.0 * 1000.0 * g, 1000.0, g), 2.0, 1e-12);
}

ASTRO_TEST("Rocketry/Isp varies linearly with ambient pressure") {
    ASTRO_CHECK_NEAR(IspAtPressure(311.0, 282.0, 0.0), 311.0, 1e-12);
    ASTRO_CHECK_NEAR(IspAtPressure(311.0, 282.0, kStandardAtmosphere), 282.0, 1e-12);
    ASTRO_CHECK_NEAR(IspAtPressure(311.0, 282.0, 0.5 * kStandardAtmosphere), 296.5, 1e-12);
    ASTRO_CHECK(IspAtPressure(311.0, 282.0, 1e9) == 0.0);
}
