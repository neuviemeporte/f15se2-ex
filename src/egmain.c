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
void drawCockpit();
void runGameSession();

/* Restore mutable EGAME globals that the DOS executable reinitialized whenever
 * START launched it for a new mission. The native port keeps EGAME in the same
 * process, so leaving these values intact can make a new ground start look like
 * the final frame of the previous mission's landing sequence. */
void resetMissionRuntimeState(void) {
    g_initPhase = 0;
    g_missionEndedFlag[0] = g_missionEndedFlag[1] = 0;
    g_eventLogCount = 0;
    g_ejectState = 0;
    g_ejectPending = 0;
    g_slowMotionMode = 1;
    g_playerPlaneFlags = 0;
    g_autopilotEngaged = 0;
    g_autopilotAltitude = 0;
    g_inLandingCorridor = 1;
    g_landingDoneFlag = 1;
    g_landingTimer = 0;
    g_autoLandingActive = 0;
    g_resupplyCount = 1;
    g_hudMsgTimer = 0;
    g_dirMsgTimer = 0;
    tempString[0] = '\0';
    g_viewMode = VIEW_COCKPIT;
    g_directorMode = 0;
    g_directorEventDeadline = -1;
    g_tacmapIndicators[7] = 3;
    g_tacmapIndicators[12] = 3;
    g_tacmapIndicators[17] = 3;
    g_tacmapIndicators[22] = 3;

    /* Leftovers in the world: missiles, tracers, decoys, smoke, wreck, buildings. */
    memset(g_projectiles, 0, sizeof(g_projectiles));
    memset(bulletTracks, 0, sizeof(bulletTracks));
    memset(mapEvents, 0, sizeof(mapEvents));
    memset(g_particles, 0, sizeof(g_particles));
    memset(g_dynTileEntries, 0, sizeof(g_dynTileEntries));
    g_tileEntryCount = 0;
    g_render3DTiles = 1;
    g_smokeParticleSlot = 0;
    g_hitEffectTimer = 0;
    g_wreckX = g_wreckY = g_wreckAlt = g_wreckFallVel = 0;
    g_lastMissileSlot = 0;
    g_savedSamTtl = 0;
    g_loftTargetIdx = 0;

    /* Threats. g_lastSpawnTick is compared against g_missionTick. */
    g_missionTick = 0;
    g_lastSpawnTick = 0;
    g_activeThreatCount = g_enemyAircraftCount = 0;
    g_enemyAlertFlag = 0;
    g_threatDisplayTtl = 0;
    g_threatToneLevel = 0;
    g_threatLabelTarget = 0;
    g_threatRadarFlag = 0;
    g_scopeArcRange = g_scopeArcStart = g_scopeArcEnd = 0;
    g_scopeArcColor = 0;

    /* Player aircraft. The first sim step reads speed, ground height and the
     * collision flag before it computes them. */
    g_ourHead = g_ourPitch = g_ourRoll = 0;
    g_altitude = 0;
    g_playerViewAlt = 0;
    g_groundAltitude = 0;
    g_knots = 0;
    g_savedPosVisible = 0;
    g_gearDownArmed = 1;
    g_gunFiredFlag = 0;
    g_autoCrashDive = 0;
    g_deckLandingAngle = 0;
    g_damageTakenFlag = 0;
    g_destroyedCueDeadline = 0;
    g_joyCalibTimer = 0;
    g_frameRateAccum = 0;

    /* Target locks and seeker. */
    g_airTargetLock = g_groundTargetLock = -1;
    g_aamLockActive = 0;
    g_aamLockCooldown = 0;
    g_aamSeekerX = g_aamSeekerY = 0;
    g_lockedTargetKilled = 0;
    g_targetVisibleNow = g_prevKillMarker = 0;

    /* Views and cockpit. drawCockpit() picks the palette from g_nightMode, and
     * the viewport height has to match g_hudVisible and g_lastViewKey. */
    g_nightMode = 0;
    g_hudVisible = 1;
    g_lastViewKey = VIEW_COCKPIT;
    g_pageFront[8] = 0x60;
    g_externalCamDist = 4;
    g_viewTargetObj = 0;
    memset(g_viewSnapshotRing, 0, sizeof(g_viewSnapshotRing));
    g_activePanelMode = 0;
    g_weaponMarkerSel = 0;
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
    drawCockpit();
    runGameSession();
    if (commData->setupUseJoy == 1) {
        restoreJoystickData(commData->joyData);
    }
    restoreCbreakHandler();
    return exitCode;
}

void drawCockpit() {
    initMissionStrings();
    load15Flt3d3();
    strcpy(regnStr, scenarioPlh[gameData->theater]);
    loadRegion3D();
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
