/* enmain.c — main/init */
#include "gfx.h"
#include "slot.h"
#include "shared/common.h"
#include <stdlib.h>
#include "endata.h"
#include "enaward.h"
#include "endbrui.h"
#include "endbrf.h"
#include "eninput.h"
#include "enworld.h"

/* Private helpers for this translation unit. */
void enInitGraphics(void);
void checkQuitFlag(void);

int end_main(void) {
    misc_clearKeyFlags();
    clearKeybuf();
    enInitGraphics();
    /* With a joystick too: the menus get it through the event pump, so this only has to be inside the deadzone. */
    joyAxes[0] = joyAxes[1] = JOY_CENTER;
    loadWorld();
    endSide = 3;
    if (commonInfo->landingType == LANDING_EJECTED) {
        findEndTerritory();
    }
    clearKeybuf();
    /* HD debrief maps and their path/event graphics are native overlays rather
     * than pixels retained in page 0. Recompose them after expose, focus, or
     * resize events instead of repainting only the static debrief backdrop. */
    gfx_setRepaintHook(debriefPresent);
    runDebriefing();
    gfx_setRepaintHook(NULL);
    checkQuitFlag();
    clearKeybuf();
    showPostMissionAwards();
    return EXIT_DEBRIEF;
}

void checkQuitFlag(void) {
    if (cbreakHit != 0) {
        cleanup();
        exit(0);
    }
}

void enInitGraphics(void) {
    seedRandom();
    gfx_setDac(1);
}
