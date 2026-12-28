/* endbrui.c — debrief UI */
#include "gfx.h"
#include "r2d.h"
#include "slot.h"
#include "const.h"
#include "shared/common.h"
#include "endtypes.h"
#include "endata.h"
#include "endbrui.h"
#include "hdsprite.h"
#include <stdlib.h>
#include <string.h>

/* Menu input and its color animation */
static uint16 *colorStylesPtr;
static char inputChanged;
static int colorAnimIdx;
static int colorAnimEnabled;
static char spriteToggle;

/* What the pilot has hit: planes, structures of the map (EVENT_OBJECT_DESTROYED), and entries of
 * targetObjectTable (EVENT_TARGET_DESTROYED) */
int enemyPlanesDowned;
int ownPlanesDowned;
int enemyStructuresLost;
int ownStructuresLost;
int primaryHits;
int secondaryGoalBombed;
int enemyTargetBombedTotal;
int ownTargetBombedTotal;
int curDebriefItem;
char selectDone;
uint16 cursorTipPosX;
uint16 cursorTipPosY;
char eventPopupShown;
/* Where the event popup is on the screen */
int eventPicX;
int eventPicY;

/* Private helpers for this translation unit. */
int cellYToScreen(unsigned char mapCell);
int cellXToScreen(unsigned char mapCell);
void drawClippedLineEx(int x1, int y1, int x2, int y2, int clipLeft, int clipRight, int clipTop, int clipBottom);
void drawClippedLine(int x1, int y1, int x2, int y2);
int drawEventSprite(int recordIdx);
void drawMapPixel(int x, int y);
int isCursorOnItem(const struct MenuItem *p);
void toggleItemHighlight(MenuItem *item);
unsigned int countFlightRecords(void);
void showEventPopup(void);
void drawFlightLine(int x1, int y1, int x2, int y2);
char *formatFlightTime(int timeValue, char *buffer);
void plotMapPoint(int x, int y, int color);
void waitForMenuInput(const struct CursorBounds *cursorBounds, const MenuItem *menuItem);
void drawDebriefPanel(const MenuItem *items, unsigned int index, struct PageDesc *gfxPage);
static void drawEventBlinkSprite(int recordIdx);

/* Where the POPUP_PIC_* are in dbicons.spr */
extern const int popupSpriteY[] = {0, 0, 0, 0, 0, 0, 40, 40, 40, 40, 40, 40, 80, 80, 80, 80, 80, 80};
extern const int popupSpriteX[] = {0, 48, 96, 144, 192, 240, 0, 48, 96, 144, 192, 240, 0, 48, 96, 144, 192, 240};

/* Popup icon (index into popupSpriteX/Y) drawn by debriefPresent while
 * eventPopupShown; picked by showEventPopup. */
static int popupSpriteIdx;

/* Menu label geometry (matches the setup draw in runDebriefing). */
#define MENU_LABEL_X 236
#define MENU_LABEL_Y 150
#define MENU_LABEL_STEP 10
#define MENU_LABEL_COLOR COLOR_MENU_NORMAL /* unselected label colour */

/* Current colour of each debrief menu label. debriefPresent repaints the
 * labels in this colour every present; selection, blink and the colour-cycle
 * just update it — page pixels are never read back and recoloured. */
static uint8 menuLabelColor[2];

void menuLabelsReset(void) {
    menuLabelColor[0] = menuLabelColor[1] = MENU_LABEL_COLOR;
}

/* Colour-replace on a menu label rect: the label text is uniformly one
 * colour, so replacing colour `from` with `to` reduces to a state update. */
static void menuLabelSwitch(const MenuItem *item, int from, int to) {
    ptrdiff_t idx = item - debriefMenuItems;
    if (idx >= 0 && idx < 2 && menuLabelColor[idx] == from)
        menuLabelColor[idx] = (uint8)to;
}

void initMenu(MenuItem *items, int itemCount, int cursorStartX, int cursorStartY, struct PageDesc *gfxPage) {
    int idx;
    for (idx = 0; idx < itemCount; idx++) {
        if (items[idx].state == MENUSTATE_INITIAL) {
            curDebriefItem = idx;
            items[idx].state = MENUSTATE_NORMAL;
            toggleItemHighlight(&items[idx]);
            drawDebriefPanel(items, idx, gfxPage);
        } else if (items[idx].state != MENUSTATE_KEEP) {
            items[idx].state = MENUSTATE_NORMAL;
        }
    }
    cursorTipPosX = (uint16)cursorStartX;
    cursorTipPosY = (uint16)cursorStartY;
}

int selectMenuItem(MenuItem *items, int itemCount, const struct CursorBounds *cursorBounds, struct PageDesc *gfxPage) {
    int otherIdx, curIdx;
    debriefPresent();
    colorAnimEnabled = 0;
    curIdx = 0;
    while (curIdx < itemCount && isCursorOnItem(&items[curIdx]) == 0) {
        curIdx++;
    }
    joyRepeatFlag = 0;
    for (;;) {
        do {
            debriefPresent();
            if ((items[curIdx].flags & MENUITEM_ENABLED) == 0) {
                colorAnimEnabled = 1;
            }
            waitForMenuInput(cursorBounds, &items[curIdx]);
        } while (inputChanged == 0 && selectDone == 0);
        if (selectDone != 0) {
            if (curIdx != curDebriefItem) {
                curIdx = 0;
                while (curIdx < itemCount && isCursorOnItem(&items[curIdx]) == 0) {
                    curIdx++;
                }
            }
            if (items[curDebriefItem].colorTableIdx == 0) {
                /* the colour-cycle may have left the label on 0x0b/3/0x0d */
                menuLabelSwitch(&items[curDebriefItem], COLOR_LIGHTCYAN, COLOR_LIGHTBLUE);
                menuLabelSwitch(&items[curDebriefItem], COLOR_CYAN, COLOR_LIGHTBLUE);
                menuLabelSwitch(&items[curDebriefItem], COLOR_PANEL_TITLE, COLOR_LIGHTBLUE);
            }
            break;
        }
        curIdx = 0;
        while (curIdx < itemCount && isCursorOnItem(&items[curIdx]) == 0) {
            curIdx++;
        }
        if (curIdx != curDebriefItem) {
            if ((items[curIdx].flags & MENUITEM_SELECTABLE) != 0) {
                for (otherIdx = 0; otherIdx < itemCount; otherIdx++) {
                    if (items[otherIdx].state != MENUSTATE_NORMAL &&
                        items[curIdx].groupId == items[otherIdx].groupId) {
                        toggleItemHighlight(&items[otherIdx]);
                    }
                }
                if (items[curDebriefItem].colorTableIdx == 0) {
                    /* back to the unselected colour from any cycle colour */
                    menuLabelSwitch(&items[curDebriefItem], COLOR_LIGHTBLUE, COLOR_MENU_NORMAL);
                    menuLabelSwitch(&items[curDebriefItem], COLOR_CYAN, COLOR_MENU_NORMAL);
                    menuLabelSwitch(&items[curDebriefItem], COLOR_PANEL_TITLE, COLOR_MENU_NORMAL);
                    menuLabelSwitch(&items[curDebriefItem], COLOR_LIGHTCYAN, COLOR_MENU_NORMAL);
                }
                if (items[curDebriefItem].colorTableIdx == 1) {
                    menuLabelSwitch(&items[curDebriefItem], COLOR_DARKGRAY, COLOR_LIGHTGRAY);
                }
                toggleItemHighlight(&items[curIdx]);
            }
            curDebriefItem = curIdx;
            drawDebriefPanel(items, curIdx, gfxPage);
        }
    }
    return curIdx;
}

void toggleItemHighlight(MenuItem *item) {
    int toColor, fromColor;
    if (item->state == MENUSTATE_NORMAL) {
        item->state = MENUSTATE_HIGHLIGHTED;
        fromColor = (unsigned)item->colorPair >> 4;
        toColor = item->colorPair & 0xF;
        if (item->colorPair != 0) {
            menuLabelSwitch(item, fromColor, toColor);
        }
    } else {
        item->state = MENUSTATE_NORMAL;
        fromColor = item->colorPair & 0xF;
        toColor = (unsigned)item->colorPair >> 4;
    }
    if (item->colorPair != 0) {
        menuLabelSwitch(item, fromColor, toColor);
    }
}

int isCursorOnItem(const MenuItem *p) {
    if (p->hitX1 <= cursorTipPosX && p->hitX2 >= cursorTipPosX && p->hitY1 <= cursorTipPosY && p->hitY2 >= cursorTipPosY)
        return 1;
    else
        return 0;
}

void waitForMenuInput(const struct CursorBounds *cursorBounds, const MenuItem *menuItem) {
    int toColor, fromColor, joyBtn0, joyBtn1;
    char repeatActive;
    int keyPressed = 0; /* stays 0 when no key/joystick input matched → no-op keyPressed */

    colorStylesPtr = colorStyleTable[menuItem->colorTableIdx];
    blinkMarker = (menuItem->flags & MENUITEM_HAS_SPRITE) && (menuItem->flags & MENUITEM_SPRITE_BLINK);
    timerCounter3 = 0;
    joyBtn0 = joyBtn1 = 0;
    inputChanged = selectDone = repeatActive = 0;
    if (joyRepeatFlag == 1) {
        timerCounter = 0;
        repeatActive = 1;
    }

    /* pre-loop joystick read */
    if (commonInfo->setupUseJoy == 1) {
        joyBtn0 = misc_readJoyButton(0);
        joyBtn1 = misc_readJoyButton(1);
        pollJoystick();
    }

    /* main loop */
    while (((char)misc_checkKeyBuf() != 0 && joyBtn0 == 0 && joyBtn1 == 0 && joyAxes[0] >= JOY_DEADZONE_LO && joyAxes[0] <= JOY_DEADZONE_HI && joyAxes[1] >= JOY_DEADZONE_LO && joyAxes[1] <= JOY_DEADZONE_HI) || repeatActive == 1) {
        /* joystick repeat handling */
        if (joyRepeatFlag == 1) {
            if (timerCounter > 15) {
                repeatActive = 0;
                joyRepeatFlag = 0;
            }
        }

        /* re-read joystick */
        if (commonInfo->setupUseJoy == 1) {
            joyBtn0 = misc_readJoyButton(0);
            joyBtn1 = misc_readJoyButton(1);
            pollJoystick();
        }

        /* quit check */
        if (cbreakHit != 0) {
            cleanup();
            exit(0);
        }

        /* animation */
        if (colorAnimEnabled == 1) {
            if (timerCounter3 > 6) {
                timerCounter3 = 0;
                fromColor = colorStylesPtr[colorAnimIdx + 1] >> 4;
                toColor = colorStylesPtr[colorAnimIdx + 1] & 0xF;
                menuLabelSwitch(menuItem, fromColor, toColor);
                colorAnimIdx++;
                colorAnimIdx = (unsigned)colorAnimIdx % *colorStylesPtr;
            }
        }

        /* blink cadence for the current-event marker (drawn by debriefPresent) */
        if (blinkMarker && timerCounter4 > 18) {
            timerCounter4 = 0;
            spriteToggle = (spriteToggle == 0);
        }
        debriefPresent();
    }

    /* post-loop input handling */
    if ((char)misc_checkKeyBuf() == 0) {
        keyPressed = misc_getKey();
    } else {
        if (joyBtn0 == 1) {
            keyPressed = KEYCODE_ENTER;
        } else if (joyBtn1 == 1) {
            keyPressed = KEYCODE_ESC;
        } else if (joyAxes[0] < JOY_DEADZONE_LO) {
            keyPressed = KEYCODE_LEFTARROW;
            joyRepeatFlag = 1;
        } else if (joyAxes[0] > JOY_DEADZONE_HI) {
            keyPressed = KEYCODE_RIGHTARROW;
            joyRepeatFlag = 1;
        } else if (joyAxes[1] < JOY_DEADZONE_LO) {
            keyPressed = KEYCODE_UPARROW;
            joyRepeatFlag = 1;
        } else if (joyAxes[1] > JOY_DEADZONE_HI) {
            keyPressed = KEYCODE_DNARROW;
            joyRepeatFlag = 1;
        }
    }

    /* process key */
    if ((char)keyPressed == KEYCODE_ENTER) {
        selectDone = 1;
    }
    if (keyPressed == KEYCODE_ALTQ) {
        cbreakHit = 1;
        selectDone = 1;
    }
    if (keyPressed == KEYCODE_UPARROW) {
        cursorTipPosY = (uint16)(cursorTipPosY - cursorBounds->stepY);
        if (cursorBounds->minY > (int)cursorTipPosY) {
            cursorTipPosY = cursorBounds->minY;
        }
        inputChanged = 1;
    }
    if (keyPressed == KEYCODE_DNARROW) {
        cursorTipPosY = (uint16)(cursorTipPosY + cursorBounds->stepY);
        if (cursorTipPosY > cursorBounds->maxY) {
            cursorTipPosY = cursorBounds->maxY;
        }
        inputChanged = 1;
    }
    if (keyPressed == KEYCODE_RIGHTARROW) {
        cursorTipPosX = (uint16)(cursorTipPosX + cursorBounds->stepX);
        if (cursorTipPosX > cursorBounds->maxX) {
            cursorTipPosX = cursorBounds->maxX;
        }
        inputChanged = 1;
    }
    if (keyPressed == KEYCODE_LEFTARROW) {
        cursorTipPosX = (uint16)(cursorTipPosX - cursorBounds->stepX);
        if (cursorBounds->minX > (int)cursorTipPosX) {
            cursorTipPosX = cursorBounds->minX;
        }
        if (cursorBounds->minY > (int)cursorTipPosY) {
            cursorTipPosX = (uint16)(cursorTipPosX + cursorBounds->stepX);
        }
        inputChanged = 1;
    }
}

void drawDebriefPanel(const MenuItem *items, unsigned int index, struct PageDesc *gfxPage) {
    char blueCode[2];
    unsigned int unitId;
    char numBuf[22];
    blueCode[0] = (char)(TEXT_COLOR_CODE | COLOR_LIGHTBLUE);
    blueCode[1] = 0;
    if ((items[index].flags & MENUITEM_HAS_SPRITE) != 0) {
        if ((items[index].flags & MENUITEM_TYPE_MASK) == MENUITEM_TYPE_EXIT) {
            /* Section 1: mission complete display */
            clearRect(gfxPage, 235, 10, SCREEN_MAXX, 149);
            gfxPage->color = 0;
            strcpy(reportString, blueCode);
            strcat(reportString, "Press Selector to exit Debriefing");
            drawWrappedText(gfxPage, reportString, 80, 240, 130, 8);
            clearRect(gfxPage, 240, 100, 300, 126);
            eventPopupShown = 0;
            blinkMarker = 0;
            trackReplayPosition = 0;
            totalEvents = countFlightRecords();
            pathExtent = ALL_RECORDS; /* the summary shows the full path */
            totalPoints = (int32)calcMissionScore(totalEvents);
            strcpy(reportString, TEXT_PANEL_TITLE);
            strcat(reportString, "OVERALL");
            drawStringCentered(gfxPage, reportString, 232, 70, 87);
            strcpy(reportString, "MISSION RATING");
            drawStringCentered(gfxPage, reportString, 232, 78, 87);
            strcpy(reportString, TEXT_BLACK);
            formatLong(totalPoints, numBuf);
            strcat(reportString, numBuf);
            drawStringCentered(gfxPage, reportString, 232, 86, 87);
            if (commonInfo->trainingFlag != 0) {
                drawStringCentered(gfxPage, TEXT_RED "Training Score", 232, 96, 87);
                drawStringCentered(gfxPage, "NOT Recorded !", 232, 104, 87);
            } else {
                strcpy(reportString, TEXT_PANEL_TITLE);
                strcat(reportString, "CAREER TOTAL");
                drawStringCentered(gfxPage, reportString, 232, 108, 87);
                strcpy(reportString, TEXT_BLACK);
                formatLong(gameVars->totalScore + totalPoints, numBuf);
                strcat(reportString, numBuf);
                drawStringCentered(gfxPage, reportString, 232, 116, 87);
            }
            gfxPage->color = COLOR_PANEL_TITLE;
            strcpy(reportString, "MISSION SUMMARY");
            drawStringCentered(gfxPage, reportString, 232, 20, 87);
            gfxPage->color = 0;
            strcpy(reportString, "Pri/Sec Targets");
            drawStringAt(gfxPage, reportString, 240, 30);
            formatInt((int16)(primaryHits + secondaryGoalBombed), reportString);
            drawStringAt(gfxPage, reportString, 305, 30);
            strcpy(reportString, "Other Targets");
            drawStringAt(gfxPage, reportString, 240, 38);
            formatInt((int16)(enemyStructuresLost + enemyTargetBombedTotal - primaryHits - secondaryGoalBombed), reportString);
            drawStringAt(gfxPage, reportString, 305, 38);
            strcpy(reportString, "Enemy Planes");
            drawStringAt(gfxPage, reportString, 240, 46);
            formatInt((int16)enemyPlanesDowned, reportString);
            drawStringAt(gfxPage, reportString, 305, 46);
            strcpy(reportString, "Friendly Targets");
            drawStringAt(gfxPage, reportString, 240, 54);
            formatInt((int16)(ownStructuresLost + ownTargetBombedTotal + ownPlanesDowned), reportString);
            drawStringAt(gfxPage, reportString, 305, 54);
            doReplayRestart = 1;
        }
        if ((items[index].flags & MENUITEM_SPRITE_BLINK) == 0)
            return;
        if (doReplayRestart == 1) {
            doReplayRestart = 0;
            eventPopupShown = 0;
            pathExtent = 0; /* back to the takeoff record: no path revealed */
            trackReplayPosition = 0;
            clearRect(gfxPage, 235, 10, SCREEN_MAXX, 149);
            totalPoints = (int32)calcMissionScore(SCORE_ALL_EVENTS);
            strcpy(reportString, TEXT_PANEL_TITLE);
            strcat(reportString, "OVERALL");
            drawStringCentered(gfxPage, reportString, 232, 100, 87);
            strcpy(reportString, "MISSION RATING");
            drawStringCentered(gfxPage, reportString, 232, 108, 87);
            strcpy(reportString, TEXT_BLACK);
            formatLong(totalPoints, numBuf);
            strcat(reportString, numBuf);
            drawStringCentered(gfxPage, reportString, 232, 116, 87);
        }
        clearRect(gfxPage, 235, 10, SCREEN_MAXX, 99);
        gfxPage->color = COLOR_PANEL_TITLE;
        strcpy(reportString, "MISSION EVENT");
        drawStringCentered(gfxPage, reportString, 232, 20, 87);
        strcpy(reportString, "TIME: " TEXT_BLACK);
        strcat(reportString, formatFlightTime(missionTrackRecords[trackReplayPosition].tick, numBuf));
        drawStringAt(gfxPage, reportString, 240, 30);
        unitId = missionTrackRecords[trackReplayPosition].arg & UNIT_ID_MASK;
        switch (missionTrackRecords[trackReplayPosition].type & STATUS_TYPE_MASK) {
        case EVENT_TARGET_DESTROYED:
        case EVENT_UNARMED_TARGET_DESTROYED:
            if (targetObjectTable[unitId].placeIdx != 0) {
                strcpy(reportString, placeNames[targetObjectTable[unitId].placeIdx]);
                strcat(reportString, " ");
                strcat(reportString, placeNames[targetObjectTable[unitId].objectIdx & OBJECT_ID_MASK]);
                strcat(reportString, " destroyed");
            } else {
                strcpy(reportString, placeNames[targetObjectTable[unitId].objectIdx & OBJECT_ID_MASK]);
                strcat(reportString, " destroyed");
            }
            break;
        case EVENT_AIRCRAFT_SHOT_DOWN:
            strcpy(reportString, aircraftTypes[unitId].name);
            strcat(reportString, aircraftTypes[unitId].altName);
            strcat(reportString, " shot down");
            break;
        case EVENT_OBJECT_DESTROYED:
            strcpy(reportString, placeNames[unitId]);
            strcat(reportString, " destroyed");
            break;
        case EVENT_RESUPPLIED:
            if (targetObjectTable[unitId].placeIdx != 0) {
                strcpy(reportString, placeNames[targetObjectTable[unitId].placeIdx]);
                strcat(reportString, " ");
                strcat(reportString, placeNames[targetObjectTable[unitId].objectIdx & OBJECT_ID_MASK]);
                strcat(reportString, " - Rearmed/Refueled");
            } else {
                strcpy(reportString, placeNames[targetObjectTable[unitId].objectIdx & OBJECT_ID_MASK]);
                strcat(reportString, " - Rearmed/Refueled");
            }
            break;
        case EVENT_HIT_BY_MISSILE:
            strcpy(reportString, "Hit by ");
            strcat(reportString, weaponSpecs[unitId].name);
            strcat(reportString, " missile");
            break;
        case EVENT_MISSION_START_END:
            if (trackReplayPosition == 0) {
                strcpy(reportString, "Takeoff point:");
                if (targetObjectTable[targetData[0].baseIdx].placeIdx != 0) {
                    strcat(reportString, placeNames[targetObjectTable[targetData[0].baseIdx].placeIdx]);
                } else {
                    strcat(reportString, placeNames[(unsigned char)targetObjectTable[targetData[0].baseIdx].objectIdx]);
                }
            } else {
                strcpy(reportString, "Mission end:\n");
                switch (commonInfo->landingType) {
                case LANDING_CRASHED:
                    strcat(reportString, "Crashed");
                    break;
                case LANDING_EJECTED:
                    if (commonInfo->missionOutcome == OUTCOME_SURVIVED && endSide != 0) {
                        strcat(reportString, "Good Bailout");
                    } else if (commonInfo->missionOutcome == OUTCOME_SURVIVED && endSide == 0) {
                        strcat(reportString, "Captured");
                    } else {
                        strcat(reportString, "Bailed & Died");
                    }
                    break;
                case LANDING_SAFE:
                    strcat(reportString, "Good Landing");
                    break;
                }
            }
            break;
        }
        drawWrappedText(gfxPage, reportString, 80, 240, 38, 8);
        if (missionTrackRecords[trackReplayPosition].type & STATUS_PRIMARY_HIT) {
            strcpy(reportString, TEXT_LIGHTRED
                   "PRIMARY OBJECTIVE");
            drawStringCentered(gfxPage, reportString, 232, gfxPage->y, 87);
        }
        if (missionTrackRecords[trackReplayPosition].type & STATUS_SECONDARY_HIT) {
            strcpy(reportString, TEXT_LIGHTRED
                   "SECNDRY OBJECTIVE");
            drawStringCentered(gfxPage, reportString, 232, gfxPage->y, 87);
        }
        totalPoints = (int32)calcMissionScore(trackReplayPosition);
        strcpy(reportString, TEXT_PANEL_TITLE);
        strcat(reportString, "CUMULATIVE");
        drawStringCentered(gfxPage, reportString, 232, 70, 87);
        strcpy(reportString, "MISSION RATING");
        drawStringCentered(gfxPage, reportString, 232, 78, 87);
        strcpy(reportString, TEXT_BLACK);
        formatLong(totalPoints, numBuf);
        strcat(reportString, numBuf);
        drawStringCentered(gfxPage, reportString, 232, 86, 87);
        showEventPopup();
        strcpy(reportString, blueCode);
        strcat(reportString, "Press Selector for next mission event");
        drawWrappedText(gfxPage, reportString, 80, 240, 130, 8);
    }
}

int drawEventSprite(int recordIdx) {
    switch (missionTrackRecords[recordIdx].type & STATUS_TYPE_MASK) {
    case EVENT_TARGET_DESTROYED:
    case EVENT_UNARMED_TARGET_DESTROYED:
        spriteTarget->dstX = (int16)(cellXToScreen(missionTrackRecords[recordIdx].mapCellX) + mapViewX1 - 2);
        spriteTarget->dstY = (int16)(cellYToScreen(missionTrackRecords[recordIdx].mapCellY) + mapViewY1 - 2);
        if (targetObjectTable[missionTrackRecords[recordIdx].arg & UNIT_ID_MASK].flags & TARGETF_BOAT) {
            spriteTarget->srcX = 286;
        } else {
            spriteTarget->srcX = 301;
        }
        return gfx_blitSprite(spriteTarget);
    case EVENT_OBJECT_DESTROYED:
        spriteObject->dstX = (int16)(cellXToScreen(missionTrackRecords[recordIdx].mapCellX) + mapViewX1 - 2);
        spriteObject->dstY = (int16)(cellYToScreen(missionTrackRecords[recordIdx].mapCellY) + mapViewY1 - 2);
        return gfx_blitSprite(spriteObject);
    case EVENT_AIRCRAFT_SHOT_DOWN:
        spriteAircraft->dstX = (int16)(cellXToScreen(missionTrackRecords[recordIdx].mapCellX) + mapViewX1 - 2);
        spriteAircraft->dstY = (int16)(cellYToScreen(missionTrackRecords[recordIdx].mapCellY) + mapViewY1 - 2);
        return gfx_blitSprite(spriteAircraft);
    case EVENT_HIT_BY_MISSILE:
        spriteDot->dstX = (int16)(cellXToScreen(missionTrackRecords[recordIdx].mapCellX) + mapViewX1);
        spriteDot->dstY = (int16)(cellYToScreen(missionTrackRecords[recordIdx].mapCellY) + mapViewY1);
        return gfx_blitSprite(spriteDot);
    case EVENT_MISSION_START_END:
        spriteAircraft->dstX = (int16)(cellXToScreen(missionTrackRecords[recordIdx].mapCellX) + mapViewX1 - 2);
        spriteAircraft->dstY = (int16)(cellYToScreen(missionTrackRecords[recordIdx].mapCellY) + mapViewY1 - 2);
        return gfx_blitSprite(spriteAircraft);
    case EVENT_RESUPPLIED:
        spriteDot->dstX = (int16)(cellXToScreen(missionTrackRecords[recordIdx].mapCellX) + mapViewX1);
        spriteDot->dstY = (int16)(cellYToScreen(missionTrackRecords[recordIdx].mapCellY) + mapViewY1);
        return gfx_blitSprite(spriteDot);
    }
    return 0; /* status matched no event type: nothing drawn */
}

/* The bright blink frame of the event's map marker (drawEventSprite's counterpart
 * on the other half of the blink cadence). */
static void drawEventBlinkSprite(int recordIdx) {
    switch (missionTrackRecords[recordIdx].type & STATUS_TYPE_MASK) {
    case EVENT_TARGET_DESTROYED:
    case EVENT_UNARMED_TARGET_DESTROYED:
        spriteTargetBlink->dstX = (int16)(cellXToScreen(missionTrackRecords[recordIdx].mapCellX) + mapViewX1 - 2);
        spriteTargetBlink->dstY = (int16)(cellYToScreen(missionTrackRecords[recordIdx].mapCellY) + mapViewY1 - 2);
        if (targetObjectTable[missionTrackRecords[recordIdx].arg & UNIT_ID_MASK].flags & TARGETF_BOAT) {
            spriteTargetBlink->srcX = 286;
        } else {
            spriteTargetBlink->srcX = 301;
        }
        gfx_blitSprite(spriteTargetBlink);
        break;
    case EVENT_AIRCRAFT_SHOT_DOWN:
    case EVENT_MISSION_START_END:
        spriteAircraftBlink->dstX = (int16)(cellXToScreen(missionTrackRecords[recordIdx].mapCellX) + mapViewX1 - 2);
        spriteAircraftBlink->dstY = (int16)(cellYToScreen(missionTrackRecords[recordIdx].mapCellY) + mapViewY1 - 2);
        gfx_blitSprite(spriteAircraftBlink);
        break;
    case EVENT_OBJECT_DESTROYED:
        spriteObjectBlink->dstX = (int16)(cellXToScreen(missionTrackRecords[recordIdx].mapCellX) + mapViewX1 - 2);
        spriteObjectBlink->dstY = (int16)(cellYToScreen(missionTrackRecords[recordIdx].mapCellY) + mapViewY1 - 2);
        gfx_blitSprite(spriteObjectBlink);
        break;
    case EVENT_HIT_BY_MISSILE:
    case EVENT_RESUPPLIED:
        spriteDotBlink->dstX = (int16)(cellXToScreen(missionTrackRecords[recordIdx].mapCellX) + mapViewX1);
        spriteDotBlink->dstY = (int16)(cellYToScreen(missionTrackRecords[recordIdx].mapCellY) + mapViewY1);
        gfx_blitSprite(spriteDotBlink);
        break;
    }
}

/* The flight-path poly-line + start dot up to `maxRecord`: a line through the
 * start point and every record (timestamps AND events — every record is a vertex)
 * in path colour 0. */
static void drawFullPathLines(unsigned int maxRecord) {
    int currX, currY, prevX, prevY, recordIdx;
    prevX = prevY = 0;
    recordIdx = -1;
    while (++recordIdx, (missionTrackRecords[recordIdx].type & STATUS_TYPE_MASK) != 0 && (unsigned)recordIdx <= maxRecord) {
        gfx_setColor(COLOR_BLACK);
        if (recordIdx == 0) {
            plotMapPoint(missionTrackRecords[0].mapCellX, missionTrackRecords[0].mapCellY, 0);
            prevX = missionTrackRecords[0].mapCellX;
            prevY = missionTrackRecords[0].mapCellY;
        } else {
            currX = missionTrackRecords[recordIdx].mapCellX;
            currY = missionTrackRecords[recordIdx].mapCellY;
            drawFlightLine(currX, currY, prevX, prevY);
            prevX = currX;
            prevY = currY;
        }
    }
}

/* The event map markers for records up to maxRecord. */
static void drawPathSprites(unsigned int maxRecord) {
    int recordIdx = -1;
    while (++recordIdx, (missionTrackRecords[recordIdx].type & STATUS_TYPE_MASK) != 0 && (unsigned)recordIdx <= maxRecord) {
        if ((missionTrackRecords[recordIdx].type & STATUS_TYPE_MASK) != EVENT_TIMESTAMP)
            drawEventSprite(recordIdx);
    }
}

/* Compose and present the debrief map. Everything on the map is redrawn from
 * scratch every present, in paint order: map background, flight-path lines up to
 * pathExtent, event markers, the blinking current-event marker, then the event
 * popup on top. All of it goes through the r2d submission seam, so on GL the
 * whole stack replays as one ordered native-resolution overlay (crisp lines and
 * sprites) and on software it rasterizes into the page — the layering is the
 * submission order on both, with no retained page state to keep consistent. */
void debriefPresent(void) {
    /* Menu labels, repainted in their current selection/blink/cycle colour
     * (glyphs only write foreground pixels, so this recolours the same pixels
     * the old in-place colour-replace touched). Baked into the page BEFORE the
     * vector frame opens: on GL the page backdrop is composited under the immediate
     * overlay when the frame begins, so the labels must already be on the page. */
    {
        int16 savedColor = debriefPage->color;
        int i;
        for (i = 0; i < 2; i++) {
            debriefPage->color = menuLabelColor[i];
            drawStringAt(debriefPage, debriefMenuStrings[i], MENU_LABEL_X, (int16)(MENU_LABEL_Y + i * MENU_LABEL_STEP));
        }
        debriefPage->color = savedColor;
    }
    if (r2d_hasNativeOverlay())
        r2d_vectorBeginFrame(R2D_COMPOSE_PAGE); /* pure-2D screen: lay the page backdrop down first */

    /* Try to use HD theatre map; fall back to legacy SPR if unavailable. */
    if (!hdsprite_drawDebriefTheatreMap(gameVars->theater))
        gfx_blitSprite(spriteMapArea);

    if (pathExtent > 0) {
        drawFullPathLines((unsigned)pathExtent);
        drawPathSprites((unsigned)pathExtent);
    }
    if (blinkMarker) {
        if (spriteToggle)
            drawEventBlinkSprite(trackReplayPosition);
        else
            drawEventSprite(trackReplayPosition);
    }
    if (eventPopupShown)
        gfx_drawSpriteOpaque(g_dbiconsBuf, popupSpriteX[popupSpriteIdx], popupSpriteY[popupSpriteIdx],
                             0, eventPicX, eventPicY, POPUP_WIDTH, POPUP_HEIGHT);
    gfx_commitPage();
}

/* Animate the flight path from the current record forward, one timestamp step at
 * a time, stopping at the next mission event (or the end of the recording). Each
 * step just extends pathExtent and presents; debriefPresent draws the map. (The
 * original never presented per step — it relied on the visible-page write.) */
void replayToNextEvent(struct PageDesc *gfxPage) {
    char numBuf[22];

    eventPopupShown = 0;
    blinkMarker = 0;
    clearRect(gfxPage, 233, 30, SCREEN_MAXX, 69);
    drawStringAt(gfxPage, TEXT_BLACK "In-Flight",
                 240, 38);

    for (;;) {
        trackReplayPosition++;
        if ((missionTrackRecords[trackReplayPosition].type & STATUS_TYPE_MASK) != EVENT_TIMESTAMP)
            break; /* hit a mission event or the end of the recording */

        clearRect(gfxPage, 240, 30, SCREEN_MAXX, 37);
        strcpy(reportString, TEXT_PANEL_TITLE "TIME: " TEXT_BLACK);
        strcat(reportString, formatFlightTime(missionTrackRecords[trackReplayPosition].tick, numBuf));
        drawStringAt(gfxPage, reportString, 240, 30);

        totalPoints = (int32)calcMissionScore(trackReplayPosition);
        strcpy(reportString, TEXT_BLACK);
        formatLong(totalPoints, numBuf);
        strcat(reportString, numBuf);
        clearRect(gfxPage, 232, 86, SCREEN_MAXX, 94);
        drawStringCentered(gfxPage, reportString, 232, 86, 87);

        pathExtent = trackReplayPosition;
        debriefPresent();

        timerCounter = 0;
        while (timerCounter <= 5) timerYield();
    }

    if (!(missionTrackRecords[trackReplayPosition].type & STATUS_TYPE_MASK)) {
        trackReplayPosition--;
    }

    pathExtent = trackReplayPosition;
    debriefPresent();
}

/* Index of the last used flight record (drawing is debriefPresent's job). */
unsigned int countFlightRecords(void) {
    int recordIdx = 0;
    while ((missionTrackRecords[recordIdx].type & STATUS_TYPE_MASK) != 0)
        recordIdx++;
    return recordIdx - 1;
}

char *formatFlightTime(int timeValue, char *buffer) {
    int timeBits, hours, minutes, seconds;

    timeBits = targetData[0].missionNum + targetData[1].missionNum;
    enNightMode = ((char)timeBits & 3) == 0;
    if (targetData[0].missionType == MISSION_PHOTOGRAPH || targetData[1].missionType == MISSION_PHOTOGRAPH) {
        enNightMode = 0;
    }
    if (targetData[0].missionType == MISSION_LANDING || targetData[1].missionType == MISSION_LANDING) {
        enNightMode = 1;
    }
    timeValue += (timeBits & 0xF) << 8;
    strcpy(buffer, "00:00:00");
    hours = (unsigned)timeValue / 1800;
    buffer[0] = (char)(buffer[0] + (enNightMode + 1));
    buffer[1] = (char)(buffer[1] + (hours % 10));
    minutes = ((unsigned)timeValue / 30) % 60;
    buffer[3] = (char)(buffer[3] + (minutes / 10));
    buffer[4] = (char)(buffer[4] + (minutes % 10));
    seconds = ((unsigned)timeValue * 2) % 60;
    buffer[6] = (char)(buffer[6] + (seconds / 10));
    buffer[7] = (char)(buffer[7] + (seconds % 10));
    return buffer;
}

int cellXToScreen(unsigned char mapCell) {
    return ((unsigned int)mapCell << 7) / MAP_SCALE_X;
}

int cellYToScreen(unsigned char mapCell) {
    return ((unsigned int)mapCell << 7) / MAP_SCALE_Y;
}

void plotMapPoint(int x, int y, int color) {
    int sx, sy;
    sx = cellXToScreen((unsigned char)x);
    sy = cellYToScreen((unsigned char)y);
    if (color != -1 &&
        (unsigned)sx >= (unsigned)mapViewX1 &&
        (unsigned)sx < (unsigned)mapViewX2 &&
        (unsigned)sy >= (unsigned)mapViewY1 &&
        (unsigned)sy < (unsigned)mapViewY2) {
        drawMapPixel(sx, sy);
    }
}

void drawFlightLine(int x1, int y1, int x2, int y2) {
    drawClippedLineEx(cellXToScreen((unsigned char)x1), cellYToScreen((unsigned char)y1), cellXToScreen((unsigned char)x2), cellYToScreen((unsigned char)y2), mapViewX1, mapViewX2, mapViewY1, mapViewY2);
}

void drawClippedLine(int x1, int y1, int x2, int y2) {
    drawClippedLineEx(x1, y1, x2, y2, mapViewX1, mapViewX2, mapViewY1, mapViewY2);
}

void drawClippedLineEx(int x1, int y1, int x2, int y2, int clipLeft, int clipRight, int clipTop, int clipBottom) {
    int viewWidth, viewHeight;
    viewWidth = clipRight - clipLeft;
    viewHeight = clipBottom - clipTop;
    gfx_setBlitOffset(gfx_calcRowAddr(clipLeft, clipTop));
    clipMaxX = (int16)(viewWidth - 1);
    clipMaxY = (int16)(viewHeight - 1);
    lineX1 = (int16)x1;
    lineY1 = (int16)y1;
    lineX2 = (int16)x2;
    lineY2 = (int16)y2;
    drawClipLine();
    clipMaxX = SCREEN_MAXX;
    clipMaxY = SCREEN_MAXY;
    gfx_setBlitOffset(0);
}

void drawMapPixel(int x, int y) {
    drawClippedLine(x, y, x, y);
}

long calcMissionScore(int lastRecord) {
    int enemyThreatValue, missionEndSeen;
    int recordIdx;
    long score;
    int unitId, weaponLoadsUsed;

    enemyPlanesDowned = enemyStructuresLost = ownPlanesDowned = ownStructuresLost = enemyTargetBombedTotal = ownTargetBombedTotal = primaryHits = secondaryGoalBombed = missionEndSeen = 0;
    weaponLoadsUsed = 1;
    score = 0;

    enemyThreatValue = commonInfo->weaponCount[WEAPONCOUNT_THREAT_RATING];
    if (enemyThreatValue > 15) {
        enemyThreatValue = 15;
    }

    for (recordIdx = 0; (unsigned)recordIdx <= (unsigned)lastRecord && missionTrackRecords[recordIdx].type; recordIdx++) {
        unitId = missionTrackRecords[recordIdx].arg;
        switch (missionTrackRecords[recordIdx].type & STATUS_TYPE_MASK) {
        case EVENT_MISSION_START_END:
            if (recordIdx != 0) {
                missionEndSeen = 1;
            }
            break;
        case EVENT_TARGET_DESTROYED:
        case EVENT_UNARMED_TARGET_DESTROYED:
            if (missionTrackRecords[recordIdx].type & STATUS_PRIMARY_HIT) {
                primaryHits = 1;
                enemyTargetBombedTotal++;
            } else if (missionTrackRecords[recordIdx].type & STATUS_SECONDARY_HIT) {
                secondaryGoalBombed = 1;
                enemyTargetBombedTotal++;
                // BUGFIX: unitId is an index into targetObjectTable here, but unitSideTable goes by kind of object, so
                // the side of an unrelated object decides if the target is friendly. The index should be
                // targetObjectTable[unitId].objectIdx & OBJECT_ID_MASK.
            } else if (unitSideTable[unitId & UNIT_ID_MASK] & UNITSIDE_FRIENDLY) {
                ownTargetBombedTotal++;
            } else if (!(targetObjectTable[unitId & UNIT_ID_MASK].flags & (TARGETF_NEUTRAL | TARGETF_FRIENDLY))) {
                enemyTargetBombedTotal++;
            } else {
                ownTargetBombedTotal++;
            }
            break;
        case EVENT_AIRCRAFT_SHOT_DOWN:
            if (missionTrackRecords[recordIdx].type & STATUS_PRIMARY_HIT) {
                primaryHits = 1;
                enemyPlanesDowned++;
            } else if (missionTrackRecords[recordIdx].type & STATUS_SECONDARY_HIT) {
                secondaryGoalBombed = 1;
                enemyPlanesDowned++;
            } else if (aircraftTypes[unitId & UNIT_ID_MASK].radarType == -1) {
                ownPlanesDowned++;
            } else {
                enemyPlanesDowned++;
            }
            break;
        case EVENT_OBJECT_DESTROYED:
            if (missionTrackRecords[recordIdx].type & STATUS_PRIMARY_HIT) {
                primaryHits = 1;
                enemyStructuresLost++;
            } else if (missionTrackRecords[recordIdx].type & STATUS_SECONDARY_HIT) {
                secondaryGoalBombed = 1;
                enemyStructuresLost++;
            } else if (unitSideTable[unitId & UNIT_ID_MASK] & UNITSIDE_FRIENDLY) {
                ownStructuresLost++;
            } else {
                if (!(mapCellSides[missionTrackRecords[recordIdx].mapCellY >> 4][missionTrackRecords[recordIdx].mapCellX >> 4] & MAPCELL_SIDE_MASK)) {
                    enemyStructuresLost++;
                } else {
                    ownStructuresLost++;
                }
            }
            break;
        case EVENT_RESUPPLIED:
            weaponLoadsUsed++;
            break;
        }
    }

    score = (long)((enemyTargetBombedTotal - ownTargetBombedTotal * 2) * enemyThreatValue * 25) + (long)((enemyPlanesDowned - ownPlanesDowned * 2) * (gameVars->difficulty + 1) * 50) + (long)((enemyStructuresLost - ownStructuresLost * 2) * enemyThreatValue * 20) + (long)(enemyThreatValue * primaryHits * 200) + (long)(enemyThreatValue * secondaryGoalBombed * 100);

    score = score * 2 / (weaponLoadsUsed + 1);

    if (missionEndSeen != 0) {
        if (score < 0) {
            score = 0;
        }
        switch (commonInfo->landingType) {
        case LANDING_CRASHED:
            score /= 2;
            break;
        case LANDING_EJECTED:
            score = score * 3 / 4;
            break;
        }
    }

    return score;
}

void showEventPopup(void) {
    int spriteIdx;

    spriteIdx = missionTrackRecords[trackReplayPosition].type & STATUS_TYPE_MASK;
    switch (spriteIdx) {
    case EVENT_TARGET_DESTROYED:
        if (targetObjectTable[missionTrackRecords[trackReplayPosition].arg & UNIT_ID_MASK].flags & TARGETF_BOAT) {
            spriteIdx = POPUP_PIC_SHIP_DESTROYED;
        } else {
            spriteIdx = POPUP_PIC_RADAR_DESTROYED;
        }
        break;
    case EVENT_UNARMED_TARGET_DESTROYED:
        spriteIdx = POPUP_PIC_EXPLOSION;
        break;
    case EVENT_AIRCRAFT_SHOT_DOWN:
        spriteIdx = POPUP_PIC_PLANE_SHOT_DOWN;
        break;
    case EVENT_OBJECT_DESTROYED:
        spriteIdx = POPUP_PIC_EXPLOSION;
        break;
    case EVENT_HIT_BY_MISSILE:
        spriteIdx = POPUP_PIC_HIT_BY_MISSILE;
        break;
    case EVENT_MISSION_START_END:
        if (trackReplayPosition == 0) {
            spriteIdx = POPUP_PIC_TAKEOFF;
        } else {
            if (commonInfo->landingType == LANDING_SAFE) {
                doReplayRestart = 1;
                spriteIdx = POPUP_PIC_LANDING;
            } else if (commonInfo->landingType == LANDING_CRASHED) {
                doReplayRestart = 1;
                spriteIdx = POPUP_PIC_CRASHED;
            } else if (endSide == 0) {
                doReplayRestart = 1;
                spriteIdx = POPUP_PIC_CAPTURED;
            } else {
                doReplayRestart = 1;
                spriteIdx = POPUP_PIC_EJECTED;
            }
        }
        break;
    case EVENT_RESUPPLIED:
        spriteIdx = POPUP_PIC_REARMING;
        break;
    }
    if ((unsigned)(cellXToScreen(missionTrackRecords[trackReplayPosition].mapCellX) + mapViewX1) < 115 &&
        (unsigned)(cellYToScreen(missionTrackRecords[trackReplayPosition].mapCellY) + mapViewY1) < 89) {
        eventPicX = cellXToScreen(missionTrackRecords[trackReplayPosition].mapCellX) + mapViewX1 + 10;
        eventPicY = cellYToScreen(missionTrackRecords[trackReplayPosition].mapCellY) + mapViewY1 + 10;
    } else if ((unsigned)(cellXToScreen(missionTrackRecords[trackReplayPosition].mapCellX) + mapViewX1) >= 115 &&
               (unsigned)(cellYToScreen(missionTrackRecords[trackReplayPosition].mapCellY) + mapViewY1) < 89) {
        eventPicX = cellXToScreen(missionTrackRecords[trackReplayPosition].mapCellX) + mapViewX1 - 58;
        eventPicY = cellYToScreen(missionTrackRecords[trackReplayPosition].mapCellY) + mapViewY1 + 10;
    } else if ((unsigned)(cellXToScreen(missionTrackRecords[trackReplayPosition].mapCellX) + mapViewX1) >= 115 &&
               (unsigned)(cellYToScreen(missionTrackRecords[trackReplayPosition].mapCellY) + mapViewY1) >= 89) {
        eventPicX = cellXToScreen(missionTrackRecords[trackReplayPosition].mapCellX) + mapViewX1 - 58;
        eventPicY = cellYToScreen(missionTrackRecords[trackReplayPosition].mapCellY) + mapViewY1 - 40;
    } else {
        eventPicX = cellXToScreen(missionTrackRecords[trackReplayPosition].mapCellX) + mapViewX1 + 10;
        eventPicY = cellYToScreen(missionTrackRecords[trackReplayPosition].mapCellY) + mapViewY1 - 40;
    }
    popupSpriteIdx = spriteIdx;
    eventPopupShown = 1; /* debriefPresent draws the icon on top of the map each frame */
}
