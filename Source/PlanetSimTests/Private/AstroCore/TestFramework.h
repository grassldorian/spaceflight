// Tiny test framework shared by two hosts:
//  - Tools/AstroTests/TestMain.cpp: standalone MSVC runner (no Unreal needed)
//  - PlanetSimTests/Private/AstroCoreAutomation.cpp: Unreal automation tests
// Each host defines Registry() and RecordCheck(). Test case files include only
// this header and AstroCore headers, never Unreal headers.
// Macro names are prefixed ASTRO_ so they can't clash with Unreal's TEST_CASE/CHECK.
#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace astrotest {

struct TestCase {
    const char* name;  // "Category/description"
    void (*function)();
};

std::vector<TestCase>& Registry();

struct Registrar {
    Registrar(const char* name, void (*function)()) { Registry().push_back({name, function}); }
};

void RecordCheck(bool passed, const char* file, int line, const std::string& message);

inline std::string Format(const char* format, double a, double b, double c) {
    char buffer[512];
    std::snprintf(buffer, sizeof(buffer), format, a, b, c);
    return buffer;
}

}  // namespace astrotest

#define ASTRO_TEST_CONCAT_INNER(a, b) a##b
#define ASTRO_TEST_CONCAT(a, b) ASTRO_TEST_CONCAT_INNER(a, b)

#define ASTRO_TEST(name)                                                                                     \
    static void ASTRO_TEST_CONCAT(AstroTestFn_, __LINE__)();                                                 \
    static ::astrotest::Registrar ASTRO_TEST_CONCAT(AstroTestReg_, __LINE__)(                                \
        name, &ASTRO_TEST_CONCAT(AstroTestFn_, __LINE__));                                                   \
    static void ASTRO_TEST_CONCAT(AstroTestFn_, __LINE__)()

#define ASTRO_CHECK(condition) ::astrotest::RecordCheck(static_cast<bool>(condition), __FILE__, __LINE__, #condition)

// |actual - expected| <= tolerance
#define ASTRO_CHECK_NEAR(actual, expected, tolerance)                                                        \
    do {                                                                                                     \
        const double astroActual_ = (actual);                                                                \
        const double astroExpected_ = (expected);                                                            \
        const double astroTol_ = (tolerance);                                                                \
        const bool astroOk_ = std::fabs(astroActual_ - astroExpected_) <= astroTol_;                         \
        ::astrotest::RecordCheck(astroOk_, __FILE__, __LINE__,                                               \
                                 std::string(#actual " ~ " #expected ": ") +                                 \
                                     ::astrotest::Format("actual %.17g, expected %.17g, tolerance %.3g",     \
                                                         astroActual_, astroExpected_, astroTol_));          \
    } while (0)

// |actual - expected| <= relTolerance * |expected|
#define ASTRO_CHECK_REL(actual, expected, relTolerance)                                                      \
    ASTRO_CHECK_NEAR(actual, expected, std::fabs(static_cast<double>(expected)) * (relTolerance))
