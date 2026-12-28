/* endbrf.c — debrief main loop */
#include "gfx.h"
#include "slot.h"
#include "shared/common.h"
#include "endata.h"
#include "endbrui.h"
#include "endbrf.h"

/* Private helpers for this translation unit. */
void recordMissionResult(int32 score);

struct PageDesc pageStruct = {
    0,                    /* page */
    TEXTMODE_TRANSPARENT, /* textMode */
    COLOR_GREEN,          /* color */
    COLOR_WHITE,          /* bgColor */
    0, 0,                 /* x, y */
    FONT_NORMAL,          /* font */
    0, 0, 0, 0            /* clipTop, clipBottom, clipLeft, clipRight */
};
struct PageDesc *debriefPage = &pageStruct;

struct PageDesc pageStruct2 = {
    0,                    /* page */
    TEXTMODE_TRANSPARENT, /* textMode */
    COLOR_BLACK,          /* color */
    COLOR_WHITE,          /* bgColor */
    0, 0,                 /* x, y */
    FONT_TINY,            /* font */
    0, 0, 0, 0            /* clipTop, clipBottom, clipLeft, clipRight */
};
struct PageDesc *debriefPage2 = &pageStruct2;

/* Map area, status bar and the map symbols. The blinking ones are drawn in turn with the others. */
struct SpriteParams spriteMapAreaDef = {
    0, 0, 0, 0, 8, 10, 224, 168, {0, 0}, 0xC7, {0, 0, 0}, 0x36, 0x01, 0x09, 0, {0, 0}};
struct SpriteParams *spriteMapArea = &spriteMapAreaDef;

struct SpriteParams spriteStatusBarDef = {
    0, 0, 178, 0, 0, 178, 320, 21, {0, 0}, 0xC7, {0, 0, 0}, 0x36, 0x01, 0x09, 0, {0, 0}};
struct SpriteParams *spriteStatusBar = &spriteStatusBarDef;

struct SpriteParams spriteTargetDef = {
    0, 301, 0, 0, 0, 0, 5, 5, {0, 0}, 0xC7, {0, 0, 0}, 0x36, 0x01, 0x09, 0, {0, 0}};
struct SpriteParams *spriteTarget = &spriteTargetDef;

struct SpriteParams spriteTargetBlinkDef = {
    0, 301, 5, 0, 0, 0, 5, 5, {0, 0}, 0xC7, {0, 0, 0}, 0x36, 0x01, 0x09, 0, {0, 0}};
struct SpriteParams *spriteTargetBlink = &spriteTargetBlinkDef;

struct SpriteParams spriteAircraftDef = {
    0, 291, 0, 0, 0, 0, 5, 5, {0, 0}, 0xC7, {0, 0, 0}, 0x36, 0x01, 0x09, 0, {0, 0}};
struct SpriteParams *spriteAircraft = &spriteAircraftDef;

struct SpriteParams spriteAircraftBlinkDef = {
    0, 291, 5, 0, 0, 0, 5, 5, {0, 0}, 0xC7, {0, 0, 0}, 0x36, 0x01, 0x09, 0, {0, 0}};
struct SpriteParams *spriteAircraftBlink = &spriteAircraftBlinkDef;

struct SpriteParams spriteObjectDef = {
    0, 279, 0, 0, 0, 0, 5, 5, {0, 0}, 0xC7, {0, 0, 0}, 0x36, 0x01, 0x09, 0, {0, 0}};
struct SpriteParams *spriteObject = &spriteObjectDef;

struct SpriteParams spriteObjectBlinkDef = {
    0, 279, 5, 0, 0, 0, 5, 5, {0, 0}, 0xC7, {0, 0, 0}, 0x36, 0x01, 0x09, 0, {0, 0}};
struct SpriteParams *spriteObjectBlink = &spriteObjectBlinkDef;

struct SpriteParams spriteDotDef = {
    0, 298, 0, 0, 0, 0, 1, 1, {0, 0}, 0xC7, {0, 0, 0}, 0x36, 0x01, 0x09, 0, {0, 0}};
struct SpriteParams *spriteDot = &spriteDotDef;

struct SpriteParams spriteDotBlinkDef = {
    0, 298, 5, 0, 0, 0, 1, 1, {0, 0}, 0xC7, {0, 0, 0}, 0x36, 0x01, 0x09, 0, {0, 0}};
struct SpriteParams *spriteDotBlink = &spriteDotBlinkDef;

MenuItem debriefMenuItems[2] = {
    {
        236, 150, 316, 159,      /* hit rect */
        236, 150, 316, 159,      /* color rect */
        0,                       /* colorTableIdx */
        COLOR_MENU_NORMAL << 4 | COLOR_LIGHTBLUE, /* colorPair: normal and selected */
        {152, 8, 273, 57, 7},    /* labelData1 */
        &pageStruct2,            /* pagePtr */
        {26, 7, 250, 60},        /* labelData2 */
        &spriteTargetDef,        /* spriteNormal */
        &spriteTargetBlinkDef,   /* spriteBlink */
        0,                       /* groupId */
        MENUSTATE_NORMAL,        /* state */
        MENUITEM_SPRITE_BLINK | MENUITEM_HAS_SPRITE | MENUITEM_SELECTABLE /* flags */
    },
    {
        236, 160, 316, 169,      /* hit rect */
        236, 160, 316, 169,      /* color rect */
        0,                       /* colorTableIdx */
        COLOR_MENU_NORMAL << 4 | COLOR_LIGHTBLUE, /* colorPair: normal and selected */
        {152, 8, 273, 57, 7},    /* labelData1 */
        &pageStruct2,            /* pagePtr */
        {26, 7, 250, 60},        /* labelData2 */
        &spriteTargetDef,        /* spriteNormal */
        &spriteTargetBlinkDef,   /* spriteBlink */
        0,                       /* groupId */
        MENUSTATE_NORMAL,        /* state */
        MENUITEM_HAS_SPRITE | MENUITEM_SELECTABLE | MENUITEM_TYPE_EXIT /* flags */
    }};

struct CursorBounds cursorBoundsDef = {
    0, 10,    /* stepX, stepY */
    250, 250, /* minX, maxX */
    151, 161  /* minY, maxY */
};
struct CursorBounds *cursorBoundsPtr = &cursorBoundsDef;

/* Theater sprite filename pointer table (8 entries) */
const char *theaterSprFiles[] = {
    "libya.spr",
    "persian.spr",
    "vn.spr",
    "me.spr",
    "ncape.spr",
    "ceurope.spr",
    "jp.spr",
    "na.spr"};

/* Debrief menu string pointer table (2 entries) */
const char *debriefMenuStrings[] = {
    "Review Mission",
    "Exit Debriefing"};

/* Applies the mission to the pilot's record. Training missions don't count. */
void recordMissionResult(int32 score) {
    gameVars->missionScore = 0;

    if (commonInfo->trainingFlag == 0) {
        gameVars->missionScore = (int16)score;

        if (score > (int32)gameVars->bestScore) {
            gameVars->bestScore = (uint16)score;
        }

        gameVars->totalScore += score;

        if (commonInfo->landingType == LANDING_CRASHED) {
            gameVars->careerState = CAREER_DEAD;
        }

        if (commonInfo->landingType == LANDING_EJECTED && commonInfo->missionOutcome == OUTCOME_SURVIVED) {
            if (++gameVars->timesEjected >= 3) {
                gameVars->careerState = CAREER_DESK_JOB;
            }
        }
    }
}

void runDebriefing(void) {
    int16 scenarioSeg, keepRunning, entryIdx;
    int16 entryY, itemNo;

    while (!(diskFilePtr = openFile(theaterSprFiles[gameVars->theater], 0))) {
        clearRect(debriefPage, 0, 0, SCREEN_MAXX, SCREEN_MAXY);
        drawStringCentered(debriefPage, "Please insert scenario disk", 0, 90, SCREEN_MAXX);
        debriefPage->font = FONT_SMALL;
        drawStringCentered(debriefPage, "<Press a key when ready>", 0, 100, SCREEN_MAXX);
        debriefPage->font = FONT_NORMAL;
        gfx_flipPage();
        misc_getKey();
    }

    gfx_waitRetrace();
    closeFile(diskFilePtr);
    gfx_setFadeSteps(9);
    spriteSheetBufPtr = gfx_allocSpriteBuf();
    loadPic(theaterSprFiles[gameVars->theater], spriteSheetBufPtr);
    scenarioSeg = (int16)spriteSheetBufPtr;

    while (!(diskFilePtr = openFile("dbicons.spr", 0))) {
        clearRect(debriefPage, 0, 0, SCREEN_MAXX, SCREEN_MAXY);
        drawStringCentered(debriefPage, "Please insert F15 Disk A", 0, 90, SCREEN_MAXX);
        debriefPage->font = FONT_SMALL;
        drawStringCentered(debriefPage, "<Press a key when ready>", 0, 100, SCREEN_MAXX);
        debriefPage->font = FONT_NORMAL;
        gfx_flipPage();
        misc_getKey();
    }

    gfx_waitRetrace();
    closeFile(diskFilePtr);
    gfx_setFadeSteps(8);
    /* Decode the popup icon sheet into a sprite buffer image. */
    g_dbiconsBuf = gfx_allocSpriteBuf();
    loadPic("dbicons.spr", g_dbiconsBuf);

    spriteMapAreaDef.bufPtr = scenarioSeg;
    spriteStatusBarDef.bufPtr = scenarioSeg;
    spriteTargetDef.bufPtr = scenarioSeg;
    spriteTargetBlinkDef.bufPtr = scenarioSeg;
    spriteAircraftDef.bufPtr = scenarioSeg;
    spriteAircraftBlinkDef.bufPtr = scenarioSeg;
    spriteObjectDef.bufPtr = scenarioSeg;
    spriteObjectBlinkDef.bufPtr = scenarioSeg;
    spriteDotDef.bufPtr = scenarioSeg;
    spriteDotBlinkDef.bufPtr = scenarioSeg;

    gfx_waitRetrace();
    clearRect(debriefPage, 0, 0, SCREEN_MAXX, SCREEN_MAXY);
    gfx_blitSprite(spriteMapArea);
    pathExtent = 0; /* fresh map: no flight path revealed yet */
    eventPopupShown = 0;
    blinkMarker = 0;
    gfx_blitSprite(spriteStatusBar);

    debriefPage->color = COLOR_BLACK;
    drawStringAt(debriefPage, "  MISSION DEBRIEFING\0", 106, 1);
    debriefPage->color = COLOR_MENU_NORMAL;

    entryY = 150;
    for (entryIdx = 0; entryIdx < 2; entryIdx++) {
        drawStringAt(debriefPage, debriefMenuStrings[entryIdx], 236, entryY);
        entryY += 10;
    }
    menuLabelsReset(); /* labels just drawn in the unselected colour */

    itemNo = 0;
    doReplayRestart = 1;
    trackReplayPosition = 0;
    /* Present the initial map through debriefPresent so the HD theatre map (GL)
     * lands on the first frame too — the page-baked legacy blit above is the
     * backdrop it composites over (and the software fallback). */
    debriefPresent();
    setTimerIrqHandler();
    keepRunning = 1;

    do {
        debriefMenuItems[itemNo].state = MENUSTATE_INITIAL;
        initMenu(debriefMenuItems, 2, 250, itemNo * 10 + 151, debriefPage2);
        itemNo = (int16)selectMenuItem(debriefMenuItems, 2, cursorBoundsPtr, debriefPage2);

        switch (itemNo) {
        case 0:
            replayToNextEvent(debriefPage2);
            break;
        case 1:
            keepRunning = 0;
            break;
        }

        if (commonInfo->setupUseJoy == 1) {
            while (misc_readJoyButton(0));
            timerCounter = 0;
            while (timerCounter <= 5) timerYield();
            while (misc_readJoyButton(0));
        }
    } while (keepRunning);

    restoreTimerIrqHandler();
    gfx_waitRetrace();
    totalPoints = (int32)calcMissionScore(totalEvents);
    recordMissionResult(totalPoints);

    gfx_freeSpriteBuf(spriteSheetBufPtr);
    gfx_freeSpriteBuf(g_dbiconsBuf);
}
