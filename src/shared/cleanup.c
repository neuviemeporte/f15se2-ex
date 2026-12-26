/*
 * cleanup.c - program teardown (video mode, timer IRQ, key flags),
 *           shared between start.exe and end.exe.
 */

#include "common.h"
#include "gfx.h"
#include "slot.h"

#include <dos.h>

void cleanup() {
    uint8 regs[0xe];
    if (timerHandlerInstalled == 1) {
        restoreTimerIrqHandler();
    }
    regs[1] = 0; // func 0
    regs[0] = 3; // mode 3 (80x25)
    intDispatch(IRQ_VIDEO, regs, regs);
    misc_clearKeyFlags();
}
