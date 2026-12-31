/* egmain.c - loading what a flight needs, and starting and ending it */
#include "eg3dview.h"
#include "shared/common.h"
#include "egcode.h"
#include "egdata.h"
#include "egframe.h"
#include "egmath.h"
#include "egtarget.h"
#include "egtypes.h"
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
bool loadFlightAssets();
void runGameSession();

uint8 dacSupported = 0;
int16 voiceDataSize = 0;
/* The world's files. The name of the theater's is copied over the first. */
char *regionFileName = aRegn_xxx;
const char *theaterFiles[8] = {
    "lb.xxx", "pg.xxx", "vn.xxx", "me.xxx",
    "nc.xxx", "ce.xxx", "jp.xxx", "na.xxx"};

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
    panelIndicators[LAMP_RADAR_MISSILE].color = 3;
    panelIndicators[LAMP_HEAT_MISSILE].color = 3;
    panelIndicators[LAMP_BRAKES].color = 3;
    panelIndicators[LAMP_GEAR].color = 3;
    pageFront->clipBottom = VIEW_BOTTOM;
}

int egame_main(void) {          /* GCOVR_EXCL_LINE: interactive entry point */
    resetMissionRuntimeState(); /* GCOVR_EXCL_LINE: reset body is covered directly */
    if (commonInfo->setupUseJoy != 1) {
        joyAxes[0] = joyAxes[1] = JOY_CENTER;
    }
    if (gameVars->theater < THEATER_VIETNAM) {
        gfx_setFadeSteps(12);
    } else {
        gfx_setFadeSteps(16);
    }
    gfxBufSeg = commonInfo->gfxInitResult;
    setupHudLayoutFar();
    if (loadFlightAssets()) {
        runGameSession();
        commonInfo->missionFlown = 1;
    }
    return exitCode;
}

/* Returns false when the mission data could not be loaded. */
bool loadFlightAssets() {
    loadMissionWorld();
    if (!loadAircraftModels()) return false;
    strcpy(regionFileName, theaterFiles[gameVars->theater]);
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
    voiceDataSize = (int16)loadF15DgtlBin();
    horizonGroundColor = world3dData[GROUND_COLOR_OFFSET];
    if ((dacSupported = (uint8)gfx_getModeFlag()) != 0) {
        setupDac();
    }
    gfx_setDac(1);
    if (gfx_getModecode() == GFX_MODE_VGA) {
        openShowPic("256pit.PIC", 1);
    } else {
        openShowPic("cockpit.PIC", 1);
    }
    /* Snapshot the clean lower cockpit into the save-under backing image. The
     * cockpit strip / scope panel / map-marker save-unders restore their regions
     * from here. */
    if (!g_eg2dBacking) g_eg2dBacking = gfx_allocImage(320, 200);
    gfx_captureToImage(g_eg2dBacking, 1, 0, VIEW_BOTTOM, 0, VIEW_BOTTOM, SCREEN_WIDTH, COCKPIT_HEIGHT + 1);
    return true;
}

void runGameSession() {
    audio_shutdown();
    audio_setup(0, voiceDataSize);
    setTimerTickHook(advanceTimerTick);
    setTimerIrqHandler();
    if (commonInfo->setupUseJoy == 0) {
        setInt9Handler();
    }
    runGameLoop();
    gfx_setDacAnimCount(1);
    waitTimerTicks(2);
    restoreTimerIrqHandler();
    setTimerTickHook(nullptr);
    audio_shutdown();
}
