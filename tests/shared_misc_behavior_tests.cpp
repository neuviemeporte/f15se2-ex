#include "common.h"
#include "inttype.h"

#include <cstdlib>
#include <ctime>
#include <iostream>

// Internal-access pattern: pull the shared misc translation unit in directly so
// the test can reach its file-scope helpers.
#include "../src/shared/miscimpl.c"

namespace {

// Behavior-sensitive constants are named here or explained at the use site.
// Remaining numeric literals are fixture data, indices, loop/math mechanics,
// or zero/null/sentinel resets.
enum SharedMiscOriginalConstant : int {
    kFcbSearchFailure = -1,
    kTestFailureExitCode = 1,
};

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(kTestFailureExitCode);
    }
}

} // namespace

int main() {
    require(checkDiskALabel() == kFcbSearchFailure,
            "doFcbSearch preserves the original native rewrite failure stub");
    // getTimeOfDay is wall-clock derived (BIOS 18.2 Hz tick low word). A prior
    // regression stubbed it to a constant 0, which froze the RNG seed and
    // disabled night missions. Verify it tracks the clock, not a constant.
    {
        unsigned long t0 = static_cast<unsigned long>(std::time(nullptr));
        int actual = getTimeOfDay();
        unsigned long t1 = static_cast<unsigned long>(std::time(nullptr));
        int expected0 = static_cast<int>(
            static_cast<unsigned long>(static_cast<double>(t0) * 18.2065) & 0xFFFF);
        int expected1 = static_cast<int>(
            static_cast<unsigned long>(static_cast<double>(t1) * 18.2065) & 0xFFFF);
        require(actual == expected0 || actual == expected1,
                "getTimeOfDay derives the BIOS tick count from the wall clock");
    }

    std::cout << "shared_misc_behavior_tests passed\n";
    return 0;
}
