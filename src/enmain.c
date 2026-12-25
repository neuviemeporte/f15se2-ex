/* enmain.c — main/init */
#include "slot.h"
#include <dos.h>
#include "offsets.h"
#include "pointers.h"
#include "log.h"
#include "shared/common.h"
#include <stdlib.h>
#include "endtypes.h"
#include "endata.h"
#include "enaward.h"
#include "enbrief.h"
#include "endbrf.h"
#include "eninput.h"
#include "enworld.h"

/* Private helpers for this translation unit. */
void initGraphics(void);
void checkQuitFlag(void);

int main(void) {
    int16 spriteSize, unused, auxBufSize;
    uint16 FAR *lowmemPtr;
    register int16 commSeg;
    int16 unusedI;

    (void)unused;
    (void)unusedI;

    log_set_app("end");
    FP_SEG(lowmemPtr) = SEG_LOWMEM;
    FP_OFF(lowmemPtr) = OFF_IACA_START;
    commSeg = *lowmemPtr;
    FP_SEG(commData) = commSeg;
    FP_OFF(commData) = 0;
    FP_SEG(gameData) = commSeg;
    FP_OFF(gameData) = COMM_GAMEDATA_OFFSET;
    setupOverlaySlots(commData->gfxOvlAddr);
    setupOverlaySlots(commData->miscOvlAddr);
    misc_clearKeyFlags();
    clearKeybuf();
    hercFlag = (char)commData->setupMono;
    installCBreakHandler();
    initGraphics();
    if (commData->setupUseJoy == 1) {
        copyJoystickData(commData->joyData);
    } else {
        joyAxes[0] = joyAxes[1] = JOY_CENTER;
    }
    loadWorldStrings();
    auxBufSize = gfx_getAuxBufSize();
    spriteSize = gfx_getBufSize();
    gfxBufSeg = allocBuffer(auxBufSize);
    if (hasVgaMode == 1) {
        vgaBufSeg = allocBuffer(VGA_BUF_SIZE);
        vgaBufSeg2 = vgaBufSeg;
        vgaBufOffset = 0;
    }
    spriteBufSeg = allocBuffer(spriteSize);
    missionResult = 3;
    if (commData->setupDone == 2) {
        computeMissionResult();
    }
    clearKeybuf();
    debriefMainLoop();
    checkQuitFlag();
    clearKeybuf();
    showPostMissionAwards();
    restoreCbreakHandler();
    exit(EXIT_DEBRIEF);
}

void checkQuitFlag(void) {
    if (cbreakHit != 0) {
        cleanup();
        restoreCbreakHandler();
        exit(0);
    }
}

void initGraphics(void) {
    int16 a, b, c, d, e, f, g, h;
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    (void)e;
    (void)f;
    (void)g;
    (void)h;
    seedRandom();
    gfx_setPageN(0);
    gfx_allocPage(0);
    gfx_getCurPage(0);
    gfx_setMonoFlag(commData->setupMono);
    gfx_setDac(1);
    gfx_storeBufPtr(commData->gfxInitResult, 1);
}

void cleanup(void) {
    uint8 regs[0xe];
    if (timerHandlerInstalled == 1) {
        restoreTimerIrqHandler();
    }
    regs[1] = 0; // func 0
    regs[0] = 3; // mode 3 (80x25)
    intDispatch(IRQ_VIDEO, regs, regs);
    misc_clearKeyFlags();
}
