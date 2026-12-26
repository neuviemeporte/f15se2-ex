#include "egcode.h"
#include "egdata.h"
#include "egtypes.h"
#include "inttype.h"

#include <cstdlib>
#include <cstring>
#include <iostream>

// egsys.c is linked for the tested functions, but gameMainLoop() (also in egsys.c)
// is never reached here and references render/timer/flight symbols from TUs this
// isolation target doesn't compile. GNU/Clang drop that dead code via
// --gc-sections; MSVC links whole objects, so the references need definitions.
// aRegn_xxx backs egdata.c's regnStr global. None of these are ever called.
char aRegn_xxx[] = "regn.xxx";
void drawInstrumentGaugesFar(void) {}
void timerPump(void) {}
uint64 timerNowNs(void) { return 0; }
void gfx_dacAnimate(void) {}
void renderFrame(void) {}
void renderHudFrame() {}
void stepFlightModel(void) {}
void updateFrame(void) {}

namespace {

// Behavior-sensitive constants are named here or explained at the use site.
// Remaining numeric literals are fixture data, indices, loop/math mechanics,
// or zero/null/sentinel resets.
enum SysOriginalConstant : int {
    kDacFirstRangeStart = 0x10,
    kDacFirstRangeCount = 0x50,
    kDacSecondRangeStart = 0x60,
    kDacSecondRangeCount = 0xA0,
    kGroundRampOffset = 0x30,
    kGroundRampBytes = 0x30,
    kGroundRampCopyColor = 6,
    kGroundRampSkipColor = 2,
    kNightModeOff = 0,
    kNightModeOn = 1,
    kExpectedTwoCalls = 2,
    kTestFailureExitCode = 1,
};

struct DacCall {
    uint16 startReg;
    uint16 count;
    const uint8 *data;
};

DacCall g_dacCalls[2] = {};
int g_dacCallCount = 0;

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(kTestFailureExitCode);
    }
}

void resetSysState() {
    std::memset(g_dacCalls, 0, sizeof(g_dacCalls));
    g_dacCallCount = 0;
    g_horizonGroundColor = kGroundRampCopyColor;
    g_nightMode = kNightModeOff;
}

} // namespace

void gfx_setDacRange(uint16 startReg, uint16 count, const uint8 *vgaTriples) {
    require(g_dacCallCount < kExpectedTwoCalls,
            "setupDac should issue exactly the original two DAC range loads");
    g_dacCalls[g_dacCallCount++] = {startReg, count, vgaTriples};
}

int main() {
    resetSysState();
    setupDac();
    require(g_dacCallCount == kExpectedTwoCalls,
            "setupDac issues the original two VGA DAC range loads");
    require(g_dacCalls[0].startReg == kDacFirstRangeStart &&
                g_dacCalls[0].count == kDacFirstRangeCount &&
                g_dacCalls[0].data == dacValues1,
            "setupDac loads dacValues1 into the original first DAC register range");
    require(g_dacCalls[1].startReg == kDacSecondRangeStart &&
                g_dacCalls[1].count == kDacSecondRangeCount &&
                std::memcmp(g_dacCalls[1].data, dacValues, kGroundRampOffset) == 0,
            "setupDac loads day dacValues into the original second DAC register range");
    require(std::memcmp(g_dacCalls[1].data + kGroundRampOffset,
                        g_dacGroundPaletteSrc,
                        kGroundRampBytes) == 0,
            "setupDac loads the replacement ground ramp during day setup");

    // A theater with its own ground ramp may follow one that replaced it.
    resetSysState();
    g_horizonGroundColor = kGroundRampSkipColor;
    setupDac();
    require(std::memcmp(g_dacCalls[1].data, dacValues, sizeof(dacValues)) == 0,
            "setupDac restores the built-in ground ramp for the original sentinel ground color");

    resetSysState();
    g_nightMode = kNightModeOn;
    setupDac();
    require(g_dacCalls[1].data == otherDacValues,
            "setupDac selects the original night DAC table when night mode is active");

    std::cout << "sys_behavior_tests passed\n";
    return 0;
}
