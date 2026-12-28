/*
 * cleanup.c - program teardown (timer, key flags); shared between start and end
 */

#include "common.h"
#include "slot.h"

void cleanup() {
    if (timerHandlerInstalled == 1) {
        restoreTimerIrqHandler();
    }
    misc_clearKeyFlags();
}
