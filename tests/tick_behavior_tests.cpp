#include "egcode.h"
#include "egdata.h"

#include <cstdlib>
#include <cstring>
#include <iostream>

extern void far advanceTimerTick(void);

static int g_gfxDacCycleCalls = 0;

void FAR CDECL gfx_dacCycle(void) {
    // advanceTimerTick calls the renderer's DAC/colour-cycle hook once per
    // tick. This test links only the timer/data objects, so provide the hook
    // locally instead of pulling the full SDL renderer into the unit test.
    g_gfxDacCycleCalls++;
}

/* Backs egdata.c's regionFileName global (defined in stdata.c, not linked here). MSVC
 * links whole objects so this reference needs a definition; unused by the test. */
char aRegn_xxx[] = "regn.xxx";

namespace {

// Behavior-sensitive constants are named here or explained at the use site.
// Remaining numeric literals are fixture data, indices, loop/math mechanics,
// or zero/null/sentinel resets.
enum TickOriginalConstant : int {
    kTimerTickBefore = 0x7E,
    kTimerTickAfter = 0x7F,
    kFrameTimingBefore = 0x1234,
    kFrameTimingAfter = 0x1235,
    kTestFailureExitCode = 1,
};

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(kTestFailureExitCode);
    }
}

void resetTickState() {
    timerTickByte = kTimerTickBefore;
    frameTimingAccum = kFrameTimingBefore;
    g_gfxDacCycleCalls = 0;
}

} // namespace

int main() {
    resetTickState();
    advanceTimerTick();

    require(timerTickByte == kTimerTickAfter,
            "egAdvanceFrameTick increments the original waitTimerTicks tick byte");
    require(frameTimingAccum == kFrameTimingAfter,
            "egAdvanceFrameTick increments the original frame timing accumulator");
    require(g_gfxDacCycleCalls == 1,
            "egAdvanceFrameTick advances the renderer DAC/colour-cycle hook once per tick");

    // The tick byte is a uint8 that waitTimerTicks busy-waits on; it must wrap
    // 0xFF -> 0x00 (not saturate or widen), or the pacing compare after a wrap
    // would never match. Drive it across the boundary.
    timerTickByte = 0xFF;
    advanceTimerTick();
    require(timerTickByte == 0x00,
            "egAdvanceFrameTick wraps the uint8 tick byte 0xFF -> 0x00");
    require(g_gfxDacCycleCalls == 2,
            "egAdvanceFrameTick keeps DAC/colour-cycle timing tied to every timer tick");

    std::cout << "tick_behavior_tests passed\n";
    return 0;
}
