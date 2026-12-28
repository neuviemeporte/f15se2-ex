/* stmissn.c - the mission menus and the briefing */
#include "inttype.h"
#include "comm.h"
#include "shared/common.h"
#include "gfx.h"
#include "slot.h"
#include "const.h"

#include "log.h"
#include "stdata.h"
#include "stgen.h"
#include "stmain.h"
#include "stmissn.h"
#include "stpilot.h"
#include "stsprit.h"
#include "sttypes.h"
#include "hdsprite.h"
#include "r2d.h"

#include <SDL3/SDL.h>
#include <dos.h>
#include <string.h>

/* Set for the rows of the mission menu that are not shown */
char menuRowMissing[5];

/* Private helpers for this translation unit. */
void drawLine(const struct PageDesc *page, int x1, int y1, int x2, int y2, int color);
int selectMissionMenuItem(const char **names, const char **desc, const char *title, int s);
void animateArm(int from, int to);
void clearBriefing(void);
static void briefingRepaint(void);
static void briefingScenePresent(void);
static void briefingSceneBegin(void);

/* --- Briefing scene: a recorded 2D draw list, replayed layered each present -----
 *
 * On a native-overlay backend with the HD briefing wall present, the board is a
 * per-frame layered scene: HD room backdrop -> menu text -> row highlight -> pointer
 * arm, drawn in that order every present. The menu text can no longer bake into the
 * page (the opaque HD room would cover it), so every string/line issued while the
 * board is built is recorded here and re-issued INSIDE the vector frame, where
 * drawStringCore submits each glyph as a native-resolution point on top of the room.
 * The screen is thus a pure function of (recorded board + armPosition + highlight),
 * so the repaint hook reproduces it on expose/focus with no save-under.
 *
 * Without the HD wall (software backend, or no asset present) the recorder is inert
 * and the legacy page path runs unchanged — byte-identical to upstream. */
typedef struct {
    char text[72];
    int16 x, y, color, font;
} BriefStr;
typedef struct {
    int16 x1, y1, x2, y2, color;
} BriefLine;
#define BRIEF_MAX_STR 64
#define BRIEF_MAX_LINE 8
static BriefStr g_briefStr[BRIEF_MAX_STR];
static BriefLine g_briefLine[BRIEF_MAX_LINE];
static int g_briefStrN, g_briefLineN;
static int g_briefRecording; /* the board is being recorded for HD replay */

/* What the menus are drawn on */
struct PageDesc page1Desc = {
    1,                    /* page */
    TEXTMODE_TRANSPARENT, /* textMode */
    COLOR_BLACK,          /* color */
    COLOR_LIGHTCYAN,      /* bgColor */
    0, 0,                 /* x, y */
    FONT_NORMAL,          /* font */
    0, 0, 0, 0            /* clipTop, clipBottom, clipLeft, clipRight */
};
/* Aligned because macOS ld rejects a pointer at an offset that an odd-sized packed neighbour left. */
alignas(void *) struct PageDesc *page1NumPtr = &page1Desc;

/* The rows of the mission menus and what is below them */
const char *missTheaNames[] = {"Libya", "Persian Gulf", "Vietnam", "Middle East", "Other Areas"};
const char *missTheaDesc[] = {"Across the \"Line of Death\"", "Keeping the Sea Lanes Open", "America's Longest Air War", "Eagles vs MiGs", "Insert your scenario disk"};
const char *missDiffLevels[] = {"Rookie", "Pilot", "Veteran", "Ace", "Demo"};
const char *missDiffDesc[] = {"Get off to a good start", "For the casual player", "For more serious players", "The Ultimate Challenge", "Let's see what this thing can do"};
const char *scenarioCodePtr[] = {"nc", "ce", "jp", "na"};
const char *missScenarioNames[] = {"North Cape", "Central Europe", "Desert Storm", "North Atlantic", "Other Areas"};
const char *missScenarioDesc[] = {"Into the Soviet's Backyard", "Red Storm Raging", "The Fight for Kuwait", "Defending the Iceland-UK Gap", "Select a built-in area"};
const char *missTypeNames[] = {"Historical Missions", "General Air Strikes", "", "", ""};
const char *missTypeDesc[] = {"Reenact history", "The core of the Air Campaign", "", "", ""};
const char *missHistorical1Names[] = {"Saddam's Eyes", "Command and Control", "Scud Busting", "No Nukes", "more historical missions"};
const char *missHistorical1Desc[] = {"Iraq's Early Warning Radar", "Iraqi Defense Nerve Center", "Stop Saddam's Terror Weapon", "Nuclear Research Facility", ""};
const char *missHistorical2Names[] = {"'Baby Milk Factory'", "Stop the Spill", "Bridges to Nowhere", "Republican Guards", "more historical missions"};
// BUGFIX: the texts of "Bridges to Nowhere" and "Republican Guards" are swapped.
const char *missHistorical2Desc[] = {"Chemical/Biological Weapons Plant", "Sever the Oil Pumping Manifold", "Saddam's Elite Armored Units", "Cut the Supply Lines", ""};
const char *missionStr = "MISSION";

/* Arm animation sprite tables (8 entries each) */
extern const int16 armSrcX[] = {1, 83, 217, 164, 1, 1, 191, 266};
extern const int16 armSrcY[] = {0, 0, 0, 46, 62, 124, 106, 83};
extern const int16 armBlitX[] = {62, 62, 61, 62, 62, 62, 63, 62};
extern const int16 armBlitY[] = {28, 47, 53, 54, 55, 56, 57, 56};
extern const int16 armBlitW[] = {82, 93, 102, 102, 104, 92, 75, 53};
extern const int16 armBlitH[] = {62, 46, 37, 45, 62, 75, 93, 116};
int16 enableHighlight = 1;
/* Scenario to look for, its first two letters are filled in */
char placeholder_3d3[] = "xx.3d3";
char *plh3d3Ptr = placeholder_3d3;
int16 missionPick = HISTORICAL_NONE;
extern const int16 armSpriteIndex[] = {1, 2, 3, 4, 5, 6, 7};

/* Where the arm points, and what it covers */
static int armPosition;
static int prevArmX;
static int prevArmY;
static int prevArmWidth;
static int prevArmHeight;

/* Registered as g_textRecorder while a briefing screen is up (HD path only). */
static void briefRecordString(const char *s, int x, int y, int color, int font) {
    BriefStr *c;
    if (!g_briefRecording || g_briefStrN >= BRIEF_MAX_STR || !s) return;
    c = &g_briefStr[g_briefStrN++];
    SDL_strlcpy(c->text, s, sizeof(c->text));
    c->x = (int16)x;
    c->y = (int16)y;
    c->color = (int16)color;
    c->font = (int16)font;
}

void briefingSceneEnd(void) {
    g_briefRecording = 0;
    g_textRecorder = NULL;
    gfx_setRepaintHook(NULL);
}

static void briefingSceneBegin(void) {
    g_briefStrN = 0;
    g_briefLineN = 0;
    /* Record + layer only when the HD room is available; otherwise the legacy page
     * path handles everything and recording would be dead work. */
    g_briefRecording = hdsprite_hasBriefingWall();
    g_textRecorder = g_briefRecording ? briefRecordString : NULL;
    gfx_setRepaintHook(briefingRepaint);
}

/* Rebuild and present the whole HD briefing board: room backdrop, then the recorded
 * menu text (native-res points on top of the room, the selected row's description
 * recoloured to the highlight), then the pointer arm for the current position. */
static void briefingScenePresent(void) {
    int i, hlRow;
    hlRow = (enableHighlight != 0 && armPosition >= 0 && armPosition < 5) ? armPosition : -1;
    r2d_vectorBeginFrame(R2D_COMPOSE_SELF);
    hdsprite_drawBriefingWall();
    for (i = 0; i < g_briefLineN; i++)
        r2d_submitLine(g_briefLine[i].x1, g_briefLine[i].y1,
                       g_briefLine[i].x2, g_briefLine[i].y2, g_briefLine[i].color);
    for (i = 0; i < g_briefStrN; i++) {
        int color = g_briefStr[i].color;
        /* Highlight = the selected row's description (drawn NORMAL in the
         * [row*21+34 .. +42] band) recoloured, matching the legacy gfx_switchColor. */
        if (hlRow >= 0 && color == COLOR_BRIEF_DESC_NORMAL &&
            g_briefStr[i].y >= hlRow * 21 + 34 && g_briefStr[i].y <= hlRow * 21 + 42)
            color = COLOR_BRIEF_DESC_HL;
        page1NumPtr->color = (int16)color;
        page1NumPtr->font = g_briefStr[i].font;
        /* Call the glyph engine directly (not drawStringAt) so the replay does not
         * feed the recorder; a vector frame is active, so it submits native points. */
        page1NumPtr->x = g_briefStr[i].x;
        page1NumPtr->y = g_briefStr[i].y;
        gfx_drawString(page1NumPtr, g_briefStr[i].text);
    }
    if (armPosition >= 0 && armPosition <= 6)
        hdsprite_drawBriefingArm(armPosition);
    gfx_commitPage();
}

void drawLine(const struct PageDesc *page, int x1, int y1, int x2, int y2, int color) {
    (void)page; /* there is a single back buffer */
    if (g_briefRecording && g_briefLineN < BRIEF_MAX_LINE) {
        BriefLine *l = &g_briefLine[g_briefLineN++];
        l->x1 = (int16)x1;
        l->y1 = (int16)y1;
        l->x2 = (int16)x2;
        l->y2 = (int16)y2;
        l->color = (int16)color;
    }
    gfx_setColor(color);
    lineX1 = (int16)x1;
    lineY1 = (int16)y1;
    lineX2 = (int16)x2;
    lineY2 = (int16)y2;
    drawClipLine();
}

void selectMission() {
    int index, count;
    gfx_setDac(1);
    gfx_setFadeSteps(0);
    openShowPic("Wall.Pic", page1NumPtr->page);
    briefingSceneBegin(); /* start recording the board so it can be layered over the HD room */
    clearBriefing();
    memset(menuRowMissing, 0, sizeof(menuRowMissing));
    gameVars->difficulty = (int16)selectMissionMenuItem(missDiffLevels, missDiffDesc, "DIFFICULTY", gameVars->difficulty);
selectTheater:
    if (gameVars->theater > THEATER_OTHER)
        gameVars->theater = THEATER_OTHER;
    checkDiskA();
    memset(menuRowMissing, 0, sizeof(menuRowMissing));
    gameVars->theater = (uint16)selectMissionMenuItem(missTheaNames, missTheaDesc, "THEATER", gameVars->theater);
    if (gameVars->theater == THEATER_OTHER) {            // other scenario selected
        for (count = 4, index = 0; index < 4; index++) { // find extra scenarios
            plh3d3Ptr[0] = *scenarioCodePtr[index];
            plh3d3Ptr[1] = *(scenarioCodePtr[index] + 1);

            if ((menuRowMissing[index] = ((diskFilePtr = openFile(plh3d3Ptr, 0)) == NULL))) count--;
            closeFile(diskFilePtr);
        }
        if (count == 0) { // no scenarios found, print message and go back to previous screen
            clearBriefing();
            drawStringCentered(page1NumPtr, "No scenario files found", BOARD_LEFT, 60, BOARD_WIDTH);
            drawStringCentered(page1NumPtr, "See Technical Supplement", BOARD_LEFT, 72, BOARD_WIDTH);
            enableHighlight = 0;
            timerCounter3 = 6;
            animateArm(armPosition, armPosition);
            stWaitForKeyOrJoy();
            goto selectTheater;
        }
        gameVars->theater = (uint16)(selectMissionMenuItem(missScenarioNames, missScenarioDesc, "THEATER", 0) + THEATER_NORTH_CAPE);
        if (gameVars->theater == THEATER_OTHER_BACK) {
            goto selectTheater;
        }
    }

    // show mission type dialog for desert storm
    if (gameVars->theater == THEATER_DESERT_STORM && gameVars->difficulty != DIFFICULTY_DEMO) {
        menuRowMissing[0] = menuRowMissing[1] = 0;
        menuRowMissing[2] = menuRowMissing[3] = menuRowMissing[4] = 1;
        if (selectMissionMenuItem(missTypeNames, missTypeDesc, "MISSION TYPE", 0) == 0) {
            memset(menuRowMissing, 0, sizeof(menuRowMissing));

            do {
                missionPick = (int16)selectMissionMenuItem(missHistorical1Names, missHistorical1Desc, missionStr, 4);
                if (missionPick != 4) break;
                missionPick = (int16)(selectMissionMenuItem(missHistorical2Names, missHistorical2Desc, missionStr, 4) + 4);
            } while (missionPick == 8);
        }
    }
    /* The board (and its recorder + repaint hook) stays live through the mission
     * printout and disk prompt; start_main ends the scene once START is done. */
}

int selectMissionMenuItem(const char **names, const char **desc, const char *title, int selection) {
    int yPos, row, input;
    enableHighlight = 1;
    page1Desc.color = COLOR_BLUE;
    drawStringCentered(page1NumPtr, title, BOARD_LEFT, 14, BOARD_WIDTH);
    drawLine(page1NumPtr, 173, 22, 235, 22, 1);
    yPos = 26;
    for (row = 0; row < 5; row++) {
        if (menuRowMissing[row] == 0) {
            page1Desc.color = COLOR_BLUE;
            drawStringCentered(page1NumPtr, names[row], BOARD_LEFT, (int16)yPos, BOARD_WIDTH);
            page1Desc.font = FONT_SMALL;
            page1Desc.color = COLOR_BRIEF_DESC_NORMAL;
            drawStringCentered(page1NumPtr, desc[row], BOARD_LEFT, (int16)(yPos + 8), BOARD_WIDTH);
            page1Desc.font = FONT_NORMAL;
        }
        yPos += 21;
    }
    setTimerIrqHandler();
    timerCounter3 = 6;
    animateArm(-1, 6);
    for (row = 5; row >= selection; row--) {
        animateArm(row + 1, row);
    }
    do {
        while ((input = readMenuInput()) != KEYCODE_ENTER) {
            if (input == KEYCODE_UPARROW) {
                if (selection > 0) {
                    timerCounter3 = 6;
                    animateArm(selection, selection - 1);
                    selection--;
                }
            } else if (input == KEYCODE_DNARROW && selection < 4) {
                timerCounter3 = 6;
                animateArm(selection, selection + 1);
                selection++;
            }
        }
    } while (menuRowMissing[selection] != 0);
    timerCounter3 = 6;
    // animation to lower the arm after accepting?
    for (row = selection + 1; row <= 6; row++) {
        animateArm(row - 1, row);
    }
    restoreTimerIrqHandler();
    clearBriefing();
    return selection;
}

/* Reproduce the briefing's current frame on an expose/focus repaint (registered as
 * the gfx repaint hook while a mission-select screen is up). On the HD path the whole
 * board is a per-frame scene, so just rebuild it. On the legacy page path animateArm
 * leaves the page holding the clean board (the arm is a transient draw), so redraw
 * the current arm pose over it without advancing any state. */
static void briefingRepaint(void) {
    int pose = armPosition, spriteIdx;
    if (hdsprite_hasBriefingWall()) {
        briefingScenePresent();
        return;
    }
    if (pose < 0 || pose > 6) {
        gfx_commitPage();
        return;
    }
    spriteIdx = armSpriteIndex[pose];
    showSprite(page1NumPtr->page, armBlitX[spriteIdx], armBlitY[spriteIdx], armSrcX[spriteIdx], armSrcY[spriteIdx], armBlitW[spriteIdx], armBlitH[spriteIdx]);
    gfx_commitPage();
    gfx_restoreFromImage(g_stBacking, page1NumPtr->page, armBlitX[spriteIdx], armBlitY[spriteIdx], armBlitX[spriteIdx], armBlitY[spriteIdx], armBlitW[spriteIdx], armBlitH[spriteIdx]);
}

void animateArm(int from, int to) {
    int spriteIdx;
    while (timerCounter3 < 6) timerYield();
    timerCounter3 = 0;
    armPosition = to;
    if (hdsprite_hasBriefingWall()) {
        /* HD path: rebuild the whole board each present (room -> text -> highlight
         * -> arm). No page save-under and no page highlight recolour — the scene is
         * from pure function of the recorded board + armPosition + enableHighlight. */
        (void)from;
        briefingScenePresent();
        return;
    }
    /* Legacy page path (software / no HD art) — byte-identical to upstream. */
    spriteIdx = armSpriteIndex[to];
    if (from == -1) {
        /* Snapshot the clean briefing into the save-under backing image. The
         * arm-cursor erase below restores from here. */
        if (!g_stBacking) g_stBacking = gfx_allocImage(SCREEN_WIDTH, SCREEN_HEIGHT);
        gfx_captureToImage(g_stBacking, page1NumPtr->page, 0, 0, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    }
    if (to != -1) {
        if (to < 5 && enableHighlight != 0) {
            gfx_switchColor(page1NumPtr, BOARD_LEFT, to * 21 + 34, BOARD_RIGHT, to * 21 + 42, COLOR_BRIEF_DESC_NORMAL, COLOR_BRIEF_DESC_HL);
        }
        showSprite(page1NumPtr->page, armBlitX[spriteIdx], armBlitY[spriteIdx], armSrcX[spriteIdx], armSrcY[spriteIdx], armBlitW[spriteIdx], armBlitH[spriteIdx]);
    }
    gfx_commitPage();
    prevArmX = armBlitX[spriteIdx];
    prevArmY = armBlitY[spriteIdx];
    prevArmWidth = armBlitW[spriteIdx];
    prevArmHeight = armBlitH[spriteIdx];
    gfx_restoreFromImage(g_stBacking, page1NumPtr->page, prevArmX, prevArmY, prevArmX, prevArmY, prevArmWidth, prevArmHeight);
    if (to < 5 && enableHighlight != 0) {
        gfx_switchColor(page1NumPtr, BOARD_LEFT, to * 21 + 34, BOARD_RIGHT, to * 21 + 42, COLOR_BRIEF_DESC_HL, COLOR_BRIEF_DESC_NORMAL);
    }
}

int16 askRepeatMission() {
    char keycode;
    page1Desc.color = COLOR_BRIEF_DESC_HL;
    drawStringCentered(page1NumPtr, "Repeat last mission ? (y/n)", BOARD_LEFT, 66, BOARD_WIDTH);
    enableHighlight = 0;
    timerCounter3 = 6;
    animateArm(armPosition, armPosition);
    clearBriefing();
    keycode = (char)misc_getKey();
    if (keycode == 'Y' || keycode == 'y') {
        return 1;
    }
    return 0;
}

void checkDiskA() {
    while ((diskFilePtr = openFile("F15.spr", 0)) == NULL) {
        clearBriefing();
        drawStringCentered(page1NumPtr, "Please reinsert F15 Disk A", BOARD_LEFT, 61, BOARD_WIDTH);
        page1NumPtr->font = FONT_SMALL;
        drawStringCentered(page1NumPtr, "<Press selector when ready>", BOARD_LEFT, 73, BOARD_WIDTH);
        page1NumPtr->font = FONT_NORMAL;
        enableHighlight = 0;
        timerCounter3 = 6;
        animateArm(armPosition, armPosition);
        stWaitForKeyOrJoy();
    }
    closeFile(diskFilePtr);
    clearBriefing();
}

void showDecodingMessage() {
    page1Desc.color = COLOR_BRIEF_DESC_NORMAL;
    drawStringCentered(page1NumPtr, "decoding mission...", BOARD_LEFT, 66, BOARD_WIDTH);
    enableHighlight = 0;
    timerCounter3 = 6;
    animateArm(armPosition, armPosition);
}

void showMissionError(const char *msg) {
    LogError(("%s", msg));
    clearBriefing();
    page1Desc.color = COLOR_BRIEF_DESC_HL;
    drawStringCentered(page1NumPtr, "Cannot load this mission", BOARD_LEFT, 60, BOARD_WIDTH);
    drawStringCentered(page1NumPtr, msg, BOARD_LEFT, 72, BOARD_WIDTH);
    enableHighlight = 0;
    timerCounter3 = 6;
    animateArm(armPosition, armPosition);
    clearKeybuf();
    stWaitForKeyOrJoy();
    clearBriefing();
}

void showMissionBriefing() {
    int armStep;
    clearBriefing();
    page1Desc.color = COLOR_BLUE;
    drawStringCentered(page1NumPtr, "TODAY'S MISSION", BOARD_LEFT, 14, BOARD_WIDTH);
    drawLine(page1NumPtr, 160, 22, 249, 22, 1);
    drawStringAt(page1NumPtr, "Takeoff from:", 130, 32);
    page1Desc.color = COLOR_BRIEF_DESC_HL;
    stBuildTargetLabel(targetData[0].baseIdx);
    drawStringCentered(page1NumPtr, stStringBuffer, BOARD_LEFT, 42, BOARD_WIDTH);
    strcpy(stStringBuffer, "ONC ");
    strcat(stStringBuffer, getTargetCoordStr(targetData[0].baseIdx));
    page1Desc.font = FONT_SMALL;
    page1Desc.color = COLOR_CYAN;
    drawStringCentered(page1NumPtr, stStringBuffer, BOARD_LEFT, 52, BOARD_WIDTH);
    page1Desc.font = FONT_NORMAL;
    page1Desc.color = COLOR_BLUE;
    drawStringAt(page1NumPtr, "Primary Target:", 130, 64);
    page1Desc.color = COLOR_BRIEF_DESC_HL;
    stBuildTargetLabel(targetData[0].targetIdx);
    drawStringCentered(page1NumPtr, stStringBuffer, BOARD_LEFT, 74, BOARD_WIDTH);
    page1Desc.font = FONT_SMALL;
    page1Desc.color = COLOR_CYAN;
    strcpy(stStringBuffer, "ONC ");
    strcat(stStringBuffer, targetData[0].coord);
    drawStringCentered(page1NumPtr, stStringBuffer, BOARD_LEFT, 84, BOARD_WIDTH);
    page1Desc.font = FONT_NORMAL;
    page1Desc.color = COLOR_BLUE;
    drawStringAt(page1NumPtr, "Secondary Target:", 130, 96);
    page1Desc.color = COLOR_BRIEF_DESC_HL;
    stBuildTargetLabel(targetData[1].targetIdx);
    drawStringCentered(page1NumPtr, stStringBuffer, BOARD_LEFT, 106, BOARD_WIDTH);
    page1Desc.font = FONT_SMALL;
    page1Desc.color = COLOR_CYAN;
    strcpy(stStringBuffer, "ONC ");
    strcat(stStringBuffer, targetData[1].coord);
    drawStringCentered(page1NumPtr, stStringBuffer, BOARD_LEFT, 116, BOARD_WIDTH);
    page1Desc.font = FONT_NORMAL;
    enableHighlight = 0;
    setTimerIrqHandler();
    timerCounter3 = 6;
    animateArm(-1, 6);
    for (armStep = 5; armStep >= 0; armStep--) {
        animateArm(armStep + 1, armStep);
    }
    timerCounter = 0;
    armStep++;
    while (pollKeyOrJoy() == 0) {
        if (timerCounter >= PRINTMISS_TIMESTEP) {
            timerCounter = 0;
            if (armStep < 5) {
                animateArm(armStep, armStep + 1);
                if (++armStep != 3) {
                    animateArm(armStep, armStep + 1);
                }
                armStep++;
            }
        }
    }
    for (; armStep <= 5; armStep++) {
        animateArm(armStep, armStep + 1);
    }

    restoreTimerIrqHandler();
    enableHighlight = 1;
}

uint8 joyRepeatFlag = 0;

int16 readMenuInput() {
    uint16 key = 0;
    int joy1, joy0;
    char repeatHold;

    joy0 = joy1 = 0;
    repeatHold = 0;
    if (joyRepeatFlag == 1) {
        timerCounter = 0;
        repeatHold = 1;
    }
    if (commonInfo->setupUseJoy == 1) {
        joy0 = misc_readJoyButton(0);
        joy1 = misc_readJoyButton(1);
        pollJoystick();
    }
    while ((misc_checkKeyBuf() != 0 && joy0 == 0 && joy1 == 0 && joyAxes[0] >= JOY_DEADZONE_LO && joyAxes[0] <= JOY_DEADZONE_HI && joyAxes[1] >= JOY_DEADZONE_LO && joyAxes[1] <= JOY_DEADZONE_HI) || repeatHold == 1) {
        if ((joyRepeatFlag == 1) && (15 < timerCounter)) {
            repeatHold = 0;
            joyRepeatFlag = 0;
        }
        if (commonInfo->setupUseJoy == 1) {
            joy0 = misc_readJoyButton(0);
            joy1 = misc_readJoyButton(1);
            pollJoystick();
        }
        if (cbreakHit != 0) {
            cleanup();
            exit(0);
        }
        // blink cursor on top of current pilot selection
        blinkPilot();
    }
    if (misc_checkKeyBuf() == 0) {
        key = (uint16)misc_getKey();
    } else if (joy0 == 1) {
        key = KEYCODE_ENTER;
    } else if (joy1 == 1) {
        key = KEYCODE_ESC;
    } else if (joyAxes[1] < JOY_DEADZONE_LO) {
        key = KEYCODE_UPARROW;
        joyRepeatFlag = 1;
    } else if (joyAxes[1] > JOY_DEADZONE_HI) {
        key = KEYCODE_DNARROW;
        joyRepeatFlag = 1;
    } else if (joyAxes[0] < JOY_DEADZONE_LO) {
        key = KEYCODE_LEFTARROW;
        joyRepeatFlag = 1;
    } else if (joyAxes[0] > JOY_DEADZONE_HI) {
        key = KEYCODE_RIGHTARROW;
        joyRepeatFlag = 1;
    }
    if (key & 0xff) {
        key = key & 0xff;
    }
    if (key == KEYCODE_ALTQ) {
        cleanup();
        exit(0);
    }
    return key;
}

void clearBriefing(void) {
    // clear briefing board
    if (g_briefRecording) { /* wiping the board also empties the recorded scene */
        g_briefStrN = 0;
        g_briefLineN = 0;
    }
    clearRect(page1NumPtr, BOARD_LEFT, 13, BOARD_RIGHT, 126);
}
