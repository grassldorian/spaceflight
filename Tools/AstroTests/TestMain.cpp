#include "TestFramework.h"

#include <cstdio>
#include <cstring>

namespace astrotest {

namespace {
int gChecks = 0;
int gFailures = 0;
int gCurrentFailures = 0;
}  // namespace

std::vector<TestCase>& Registry() {
    static std::vector<TestCase> tests;
    return tests;
}

void RecordCheck(bool passed, const char* file, int line, const std::string& message) {
    ++gChecks;
    if (!passed) {
        ++gFailures;
        ++gCurrentFailures;
        const char* shortFile = std::strrchr(file, '\\');
        shortFile = shortFile ? shortFile + 1 : file;
        std::printf("    FAIL %s:%d  %s\n", shortFile, line, message.c_str());
    }
}

}  // namespace astrotest

int main(int argc, char** argv) {
    const char* filter = argc > 1 ? argv[1] : nullptr;
    int run = 0;
    int failedTests = 0;
    for (const astrotest::TestCase& test : astrotest::Registry()) {
        if (filter && !std::strstr(test.name, filter)) {
            continue;
        }
        astrotest::gCurrentFailures = 0;
        test.function();
        ++run;
        if (astrotest::gCurrentFailures > 0) {
            ++failedTests;
            std::printf("[FAIL] %s\n", test.name);
        } else {
            std::printf("[ ok ] %s\n", test.name);
        }
    }
    std::printf("\n%d tests, %d checks, %d failed checks, %d failed tests\n", run, astrotest::gChecks,
                astrotest::gFailures, failedTests);
    return failedTests == 0 ? 0 : 1;
}
