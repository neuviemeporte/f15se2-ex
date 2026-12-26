/* endebrief.c — debrief main loop, compiled with /Gs */
#include "gfx.h"
#include "slot.h"
#include <stdio.h>
#include "offsets.h"
#include "log.h"
#include "shared/common.h"
#include "endata.h"
#include "endcode.h"
#include "enaward.h"
#include "enbrief.h"
#include "endbrf.h"

/* Private helpers for this translation unit. */
void recordMissionResult(int32 score);

/* Applies the mission to the pilot's record. Training missions don't count. */
void recordMissionResult(int32 score) {
    gameData->hallOfFameEligible = 0;

    if (commData->trainingFlag == 0) {
        gameData->hallOfFameEligible = (int16)score;

        if (score > (int32)gameData->lastScore) {
            gameData->lastScore = (uint16)score;
        }

        gameData->totalScore += score;

        if (commData->landingType == LANDING_CRASHED) {
            gameData->campaignProgress = 2;
        }

        if (commData->landingType == LANDING_EJECTED && commData->bailoutSurvived == 0) {
            if (++gameData->rankHigh >= 3) {
                gameData->campaignProgress = 1;
            }
        }
    }
}

void debriefMainLoop(void) {
    int16 a, b, c;
    int16 e;
    int16 g;

    goto open_theater;

insert_scenario:
    clearRect(debriefPage, 0, 0, 319, 199);
    drawStringCentered(debriefPage, "Please insert scenario disk", 0, 90, 319);
    debriefPage[6] = 4;
    drawStringCentered(debriefPage, "<Press a key when ready>", 0, 100, 319);
    debriefPage[6] = 1;
    gfx_flipPage();
    misc_getKey();

open_theater:
    worldBufHandle = openFile(theaterSprFiles[gameData->theater], 0);
    if (!worldBufHandle)
        goto insert_scenario;

    gfx_waitRetrace();
    fileClose(worldBufHandle);
    gfx_setFadeSteps(9);
    spriteBufSeg = gfx_allocSpriteBuf();
    loadPic(theaterSprFiles[gameData->theater], spriteBufSeg);
    a = (int16)spriteBufSeg;

    goto open_dbicons;

insert_diska:
    clearRect(debriefPage, 0, 0, 319, 199);
    drawStringCentered(debriefPage, "Please insert F15 Disk A", 0, 90, 319);
    debriefPage[6] = 4;
    drawStringCentered(debriefPage, "<Press a key when ready>", 0, 100, 319);
    debriefPage[6] = 1;
    gfx_flipPage();
    misc_getKey();

open_dbicons:
    worldBufHandle = openFile("dbicons.spr", 0);
    if (!worldBufHandle)
        goto insert_diska;

    gfx_waitRetrace();
    fileClose(worldBufHandle);
    gfx_setFadeSteps(8);
    /* Decode the popup icon sheet into a sprite buffer image. */
    g_dbiconsBuf = gfx_allocSpriteBuf();
    loadPic("dbicons.spr", g_dbiconsBuf);

    spriteMapAreaDef.bufPtr = a;
    spriteStatusBarDef.bufPtr = a;
    spriteAirDef.bufPtr = a;
    spriteAirBlinkDef.bufPtr = a;
    spriteSamDef.bufPtr = a;
    spriteSamBlinkDef.bufPtr = a;
    spriteGroundDef.bufPtr = a;
    spriteGroundBlinkDef.bufPtr = a;
    spriteWaypointDef.bufPtr = a;
    spriteWaypointBlinkDef.bufPtr = a;

    gfx_waitRetrace();
    clearRect(debriefPage, 0, 0, 319, 199);
    gfx_blitSprite(spriteMapArea);
    pathExtent = 0; /* fresh map: no flight path revealed yet */
    popupVisible = 0;
    blinkMarker = 0;
    gfx_blitSprite(spriteStatusBar);

    debriefPage[2] = 0;
    drawStringAt(debriefPage, "  MISSION DEBRIEFING\0", 106, 1);
    debriefPage[2] = 6;

    e = 150;
    c = 0;
    do {
        drawStringAt(debriefPage, debriefMenuStrings[c], 236, e);
        e += 10;
        c++;
    } while (c < 2);
    menuLabelsReset(); /* labels just drawn in the unselected colour */

    g = 0;
    ejectedFlag = 1;
    curRecordIdx = 0;
    /* Present the initial map through debriefPresent so the HD theatre map (GL)
     * lands on the first frame too — the page-baked legacy blit above is the
     * backdrop it composites over (and the software fallback). */
    debriefPresent();
    setTimerIrqHandler();
    b = 1;

    do {
        debriefMenuItems[g].state = 2;
        processMenuItems(debriefMenuItems, 2, 250, g * 10 + 151, debriefPage2);
        g = (int16)selectMenuItem(debriefMenuItems, 2, cursorBoundsPtr, debriefPage2);

        switch (g) {
        case 0:
            animateFlightPath(debriefPage2);
            if (animExitFlag == 1) {
                g = 1;
            }
            break;
        case 1:
            b = 0;
            break;
        }

        if (commData->setupUseJoy == 1) {
            while (misc_readJoystick(0));
            timerCounter = 0;
            while (timerCounter <= 5) timerYield();
            while (misc_readJoystick(0));
        }
    } while (b);

    restoreTimerIrqHandler();
    gfx_waitRetrace();
    missionScore = (int32)calcMissionScore(totalFlightRecords);
    recordMissionResult(missionScore);

    gfx_freeSpriteBuf(spriteBufSeg);
}
