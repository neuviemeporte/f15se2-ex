#include "common.h"
#include "struct.h"

#include <dos.h>

#include <cstdlib>
#include <cstring>
#include <iostream>

uint8 timerHandlerInstalled = 0;

namespace {

// Behavior-sensitive constants are named here or explained at the use site.
// Remaining numeric literals are fixture data, indices, loop/math mechanics,
// or zero/null/sentinel resets.
enum SharedRuntimeOriginalConstant : int {
    kDrawX = 106,
    kDrawY = 1,
    kTimerNotInstalled = 0,
    kTimerInstalled = 1,
    kExpectedNoCalls = 0,
    kExpectedOneCall = 1,
    kTimeOfDay = 0x4567,
    kTestFailureExitCode = 1,
};

int g_drawStringCalls = 0;
struct PageDesc *g_lastDrawPage = nullptr;
const char *g_lastDrawString = nullptr;
int g_restoreTimerCalls = 0;
int g_clearKeyFlagsCalls = 0;

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(kTestFailureExitCode);
    }
}

void resetRuntimeState() {
    g_drawStringCalls = 0;
    g_lastDrawPage = nullptr;
    g_lastDrawString = nullptr;
    g_restoreTimerCalls = 0;
    g_clearKeyFlagsCalls = 0;
    timerHandlerInstalled = 0;
}

} // namespace

void far gfx_drawString(struct PageDesc *pageNum, const char *string) {
    ++g_drawStringCalls;
    g_lastDrawPage = pageNum;
    g_lastDrawString = string;
}

void far misc_clearKeyFlags(void) {
    ++g_clearKeyFlagsCalls;
}

int FAR CDECL gfx_charWidth(uint16, uint16) { return 0; }

int getTimeOfDay(void) { return kTimeOfDay; }

void restoreTimerIrqHandler(void) {
    ++g_restoreTimerCalls;
    timerHandlerInstalled = 0;
}

int main() {
    struct PageDesc page = {};
    const char *title = "  MISSION DEBRIEFING";

    resetRuntimeState();
    drawStringAt(&page, title, kDrawX, kDrawY);
    require(page.x == kDrawX &&
                page.y == kDrawY &&
                g_drawStringCalls == kExpectedOneCall &&
                g_lastDrawPage == &page &&
                g_lastDrawString == title,
            "drawStringAt stores the x/y position before forwarding to gfx_drawString");

    resetRuntimeState();
    timerHandlerInstalled = kTimerNotInstalled;
    cleanup();
    require(g_restoreTimerCalls == kExpectedNoCalls,
            "cleanup leaves the timer IRQ alone when the original installed flag is clear");
    require(g_clearKeyFlagsCalls == kExpectedOneCall,
            "cleanup clears the original keyboard flags");

    resetRuntimeState();
    timerHandlerInstalled = kTimerInstalled;
    cleanup();
    require(g_restoreTimerCalls == kExpectedOneCall &&
                timerHandlerInstalled == kTimerNotInstalled,
            "cleanup restores the timer IRQ only when the original installed flag is set");
    require(g_clearKeyFlagsCalls == kExpectedOneCall,
            "cleanup still clears keys after restoring the timer");

    std::srand(kTimeOfDay);
    const int firstRand = std::rand();
    seedRandom();
    require(std::rand() == firstRand, "seedRandom seeds rand() from the time of day");

    std::cout << "shared_runtime_behavior_tests passed\n";
    return 0;
}
