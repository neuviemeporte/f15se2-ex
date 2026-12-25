/*
 * egsys.c - DOS system services for egame (game loop, DAC palette),
 * isolated here so a fork can replace just this file.
 */

#include "egtypes.h"
#include "egcode.h"
#include "egdata.h"
#include "egflight.h"
#include "egframe.h"
#include "egtacmap.h"
#include "inttype.h"
#include "pointers.h"
#include "slot.h"
#include <dos.h>

/* gameMainLoop / runGameLoop (egcode.asm). Each iteration composites a frame
 * into the back buffer (renderFrame = 3D world, renderHudFrame = tac map / 2D
 * overlays), draws the dynamic gauges on top (unless a menu key overlay is up),
 * presents the back buffer (gfx_dacAnimate, slot 0x2c), advances the flight
 * model + bookkeeping, and repeats until the mission ends. */
void gameMainLoop(void) {
    do {
        renderFrame();
        renderHudFrame(0);
        if (g_viewMode == VIEW_COCKPIT)
            drawInstrumentGaugesFar();
        gfx_dacAnimate();
        g_frameSyncPending = 1;
        stepFlightModel();
        updateFrame();
    } while (g_missionEndedFlag[0] == 0);
}

void runGameLoop(void) {
    gameMainLoop();
}

/* setupDac (egcode.asm _setupDac) - load the 256-colour palette: dacValues1 →
 * DAC entries 0x10-0x5F, dacValues (otherDacValues at night) → 0x60-0xFF, and
 * unless g_horizonGroundColor==2 the 16-entry ground ramp (g_dacGroundPaletteSrc)
 * is copied over g_dacGroundPalette (= dacValues+0x30) first. */
void setupDac(void) {
    union REGS r;
    struct SREGS s;
    int16 i;
    segread(&s);
    s.es = s.ds; /* ES:DX = palette table (DGROUP) */
    r.x.ax = 0x1012;
    r.x.bx = 0x10;
    r.x.cx = 0x50;
    r.x.dx = PTR_OFF(dacValues1);
    int86x(0x10, &r, &r, &s);
    if (g_horizonGroundColor != 2) {
        for (i = 0; i < 0x30; i++)
            dacValues[0x30 + i] = g_dacGroundPaletteSrc[i];
    }
    r.x.ax = 0x1012;
    r.x.bx = 0x60;
    r.x.cx = 0xA0;
    r.x.dx = PTR_OFF(g_nightMode != 0 ? otherDacValues : dacValues);
    int86x(0x10, &r, &r, &s);
}
