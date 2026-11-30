// Minimal self-contained test framework for the standalone AstroCore tests.
// (Inside Unreal the same checks will run as automation tests.)
#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace astrotest {

struct TestCase {
    const char* name;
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

#define TEST_CASE(name)                                                                                      \
    static void ASTRO_TEST_CONCAT(AstroTestFn_, __LINE__)();                                                 \
    static ::astrotest::Registrar ASTRO_TEST_CONCAT(AstroTestReg_, __LINE__)(name,                           \
                                                                            &ASTRO_TEST_CONCAT(AstroTestFn_, __LINE__)); \
    static void ASTRO_TEST_CONCAT(AstroTestFn_, __LINE__)()

#define CHECK(condition) ::astrotest::RecordCheck(static_cast<bool>(condition), __FILE__, __LINE__, #condition)

// |actual - expected| <= tolerance
#define CHECK_NEAR(actual, expected, tolerance)                                                              \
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
#define CHECK_REL(actual, expected, relTolerance)                                                            \
    CHECK_NEAR(actual, expected, std::fabs(static_cast<double>(expected)) * (relTolerance))
