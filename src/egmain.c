#include "eg3dview.h"
#include "egcode.h"
#include "egdata.h"
#include "egframe.h"
#include "egmath.h"
#include "egtarget.h"
#include "worldxfer.h"
#include "egpic.h"
#include "egtypes.h"
#include "offsets.h"
#include "log.h"
#include "gfx.h"
#include "slot.h"
#include "const.h"
#include "comm.h"
#include "r3dmesh.h"

#include <dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Private helpers for this translation unit. */
bool drawCockpit();
void runGameSession();

/* Restore mutable EGAME globals that the DOS executable reinitialized whenever
 * START launched it for a new mission. The native port keeps EGAME in the same
 * process, so leaving these values intact can make a new ground start look like
 * the final frame of the previous mission's landing sequence. */
void resetMissionRuntimeState(void) {
    g_mission = {};
    g_player = {};
    g_landing = {};
    g_worldEffects = {};
    g_threats = {};
    g_targeting = {};
    g_camera = {};
    g_cockpit = {};

    /* Mission-dependent entries of otherwise static tables: indicator colors, and
     * the viewport height for the cockpit view. */
    g_tacmapIndicators[7] = 3;
    g_tacmapIndicators[12] = 3;
    g_tacmapIndicators[17] = 3;
    g_tacmapIndicators[22] = 3;
    g_pageFront[8] = 0x60;
}

int egame_main(void) { /* GCOVR_EXCL_LINE: interactive entry point */
    resetMissionRuntimeState(); /* GCOVR_EXCL_LINE: reset body is covered directly */
    installCBreakHandler();
    if (commData->setupUseJoy == 1) {
        copyJoystickData(commData->joyData);
    } else {
        joyAxes[0] = joyAxes[1] = 0x80;
    }
    if (gameData->theater < 2) {
        gfx_setFadeSteps(12);
    } else {
        gfx_setFadeSteps(16);
    }
    gfxBufPtr = commData->gfxInitResult;
    setupInstrumentLayoutFar();
    if (drawCockpit()) {
        runGameSession();
    } else {
        commData->missionAborted = 1;
    }
    if (commData->setupUseJoy == 1) {
        restoreJoystickData(commData->joyData);
    }
    restoreCbreakHandler();
    return exitCode;
}

/* Returns false when the mission data could not be loaded. */
bool drawCockpit() {
    initMissionStrings();
    if (!load15Flt3d3()) return false;
    strcpy(regnStr, scenarioPlh[gameData->theater]);
    if (!loadRegion3D()) return false;
    {
        /* Verify the mesh decoder against the just-loaded world models, once
         * per process. */
        static int meshSelfTestDone = 0;
        if (!meshSelfTestDone) {
            meshSelfTestDone = 1;
            r3dmesh_selfTest();
        }
        /* World (ground/tile) shapes reload per theater, so refill every mission. */
        computeHitRadii();
    }
    f15DgtlResult = loadF15DgtlBin();
    g_horizonGroundColor = g_world3dData[47];
    if ((g_dacSupported = gfx_getModeFlag()) != 0) {
        setupDac();
    }
    gfx_setDac(1);
    gfx_waitRetrace();
    if (gfx_getModecode() == GFX_MODE_VGA) {
        openBlitClosePic("256pit.PIC", 1);
    } else {
        openBlitClosePic("cockpit.PIC", 1);
    }
    /* Snapshot the clean lower cockpit into the save-under backing image. The
     * cockpit strip / scope panel / map-marker save-unders restore their regions
     * from here. */
    if (!g_eg2dBacking) g_eg2dBacking = gfx_allocImage(320, 200);
    gfx_captureToImage(g_eg2dBacking, 1, 0, 96, 0, 96, 320, 104);
    return true;
}

void runGameSession() {
    /* The original capped the BIOS floppy motor-off countdown in the BDA;
       there is no floppy access natively, so that poke is dropped. */
    audio_shutdown();
    audio_setup(0, f15DgtlResult);
    setTimerTickHook(egAdvanceFrameTick);
    setTimerIrqHandler();
    if (commData->setupUseJoy == 0) {
        setInt9Handler();
    }
    runGameLoop();
    worldExportToEnd();
    if (commData->setupUseJoy == 0) {
        restoreInt9Handler();
    }
    gfx_setDacAnimCount(1);
    waitFrameSync(2);
    restoreTimerIrqHandler();
    setTimerTickHook(nullptr);
    audio_shutdown();
}
