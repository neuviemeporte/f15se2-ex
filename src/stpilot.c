/* Pilot selection and display */
#include "stcode.h"
#include "stdata.h"
#include "stgen.h"
#include "stmissn.h"
#include "stpilot.h"
#include "stsprit.h"
#include "sttypes.h"
#include "const.h"
#include "gfx.h"
#include "slot.h"
#include "comm.h"
#include "offsets.h"
#include "shared/common.h"
#include "log.h"

#include <stdio.h>
#include <dos.h>
#include <string.h>

/* Private helpers for this translation unit. */
int16 doFcbSearch();
void updateHallfame();
void displayPilots(void);
void printPilot(int);
void processPilotInput();
void gameDataToPilot(struct Pilot *pilot);
void pilotToGameData(const uint8 *pilotData);
void pilotNameInput(int16 *, int, int, int, struct Pilot *);
void loadHallfame(void);
void saveHallfame();
int getJoyKey();
int readInputKey();

/* The last save failed, so the roster only exists in memory. */
static bool rosterUnsaved = false;

void pilotSelect(int16 missionFlown) {
    gfx_waitRetrace();
    loadHallfame();
    if (missionFlown != 0) {
        updateHallfame();
    }
    gfx_setFadeSteps(4);
    loadPic("ArmPiece.Pic", menuSprites);
    gfx_setFadeSteps(7);
    openShowPic("HiScore.Pic", *screenBuf);
    displayPilots();
    gfx_setDac(1);
    gfx_flipPage();
    processPilotInput();
    pilotToGameData((uint8 *)&hallfameBuf[selectedPilotIdx]);
    screenBuf[3] = 0;
    clearRect(screenBuf, 0, 0, SCREEN_MAXX, SCREEN_MAXY);
}

void updateHallfame() {
    int shiftIdx;
    if (gameData->hallOfFameEligible != 0) {
        selectedPilotIdx = HALLFAME_SLOTS - 2;
        for (; selectedPilotIdx >= 0; selectedPilotIdx--) {
            if (hallfameBuf[selectedPilotIdx].total_score >= gameData->totalScore) break;
        }
        selectedPilotIdx++;
        for (shiftIdx = gameData->pilotIdx - 1; shiftIdx >= selectedPilotIdx; shiftIdx--) {
            hallfameBuf[shiftIdx + 1] = hallfameBuf[shiftIdx];
        }
    } else {
        selectedPilotIdx = gameData->pilotIdx;
    }
    gameDataToPilot(&hallfameBuf[selectedPilotIdx]);
    if (doFcbSearch() != 0) {
        saveHallfame();
        return;
    }
    screenBuf[3] = 0;
    clearRect(screenBuf, 0, 0, SCREEN_MAXX, SCREEN_MAXY);
    gfx_commitPage();
    screenBuf[2] = COLOR_WHITE;
    drawStringCentered(screenBuf, "Original Disk in drive.  Roster will not be saved.", 0, 100, 320);
    drawStringCentered(screenBuf, "Press a key to continue.", 0, 150, 320);
    screenBuf[2] = COLOR_LIGHTGRAY;
    gfx_flipPage();
    misc_getKey();
    gfx_waitRetrace();
}

void displayPilots(void) {
    int pilotIdx;
    screenBuf[3] = 0;
    pilotIdx = 0;
    do {
        printPilot(pilotIdx);
    } while (++pilotIdx < HALLFAME_SLOTS);
    if (rosterUnsaved) {
        screenDesc.color = COLOR_LIGHTRED;
        drawStringCentered(pageNumPtr, "Could not save the pilot roster!", 0, 192, 320);
    } else {
        screenDesc.color = COLOR_WHITE;
        drawStringCentered(pageNumPtr, "Use SELECTOR to choose pilot,  ESC to enter new pilot.", 0, 192, 320);
    }
    gfx_commitPage();
}

void printPilot(int pilotIdx) {
    struct Pilot *pilot;
    int xPos;
    int yPos;
    int medalIdx;
    int totalMedalWidth;
    pilot = &hallfameBuf[pilotIdx];
    xPos = (pilotIdx < PILOTS_PER_COLUMN) ? PILOT_COL_LEFT : PILOT_COL_RIGHT;
    yPos = ((pilotIdx & (PILOTS_PER_COLUMN - 1)) * PILOT_ROW_HEIGHT) + PILOT_TOP_MARGIN;
    clearRect(screenBuf, (int16)xPos, (int16)(yPos - 1), (int16)(xPos + PILOT_ENTRY_WIDTH), (int16)(yPos + 32));
    screenDesc.color = (pilotIdx == selectedPilotIdx) ? COLOR_WHITE : COLOR_LIGHTGRAY;
    mystrcpy(todayMissStrBuf, ranks[pilot->rank & 0xf]);
    mystrcat(todayMissStrBuf, pilot->name);
    drawStringCentered(screenBuf, todayMissStrBuf, (int16)xPos, (int16)yPos, 144);
    screenDesc.color = COLOR_LIGHTRED;
    screenDesc.font = 4;
    my_ltoa(pilot->total_score, todayMissStrBuf);
    mystrcat(todayMissStrBuf, " (");
    my_itoa(pilot->last_score, &todayMissStrBuf[mystrlen(todayMissStrBuf)]);
    mystrcat(todayMissStrBuf, ")");
    drawStringCentered(screenBuf, todayMissStrBuf, (int16)xPos, (int16)(yPos + 9), 144);
    screenDesc.font = 1;
    for (medalIdx = 0, totalMedalWidth = 0; medalIdx < 7; medalIdx++) {
        if ((pilot->medals & (1 << medalIdx)) == 0) continue;
        totalMedalWidth += medalWidth[medalIdx] + 4;
    }
    xPos += (144 - totalMedalWidth) / 2;
    yPos += 17;
    medalIdx = 0;
    // display medals
    do {
        if ((pilot->medals & (1 << medalIdx)) == 0) continue;
        showSprite(screenBuf[0], (int16)xPos, (int16)yPos, medalSpriteX[medalIdx], medalSpriteY[medalIdx], medalWidth[medalIdx], 16);
        xPos += medalWidth[medalIdx] + 4;
    } while (++medalIdx < 7);
}

/* ---- merged from stpinp.c ---- */
void processPilotInput() {
    int prevIdx;
    int xPos;
    int shiftIdx;
    int yPos;
    pilotSelectFlag = 1;
    setTimerIrqHandler();
    while (prevIdx = selectedPilotIdx, true) switch (pollMenuInput()) {
        case KEYCODE_ENTER:
            if ((hallfameBuf[selectedPilotIdx].medals & 0x60) == 0) {
                restoreTimerIrqHandler();
                pilotSelectFlag = 0;
                return;
            }
            putch(CHAR_BELL);
            continue;
        case KEYCODE_ESC:
            hallfameBuf[selectedPilotIdx].rank = 0;
            hallfameBuf[selectedPilotIdx].medals = 0;
            hallfameBuf[selectedPilotIdx].last_score = 0;
            hallfameBuf[selectedPilotIdx].total_score = 0;
            hallfameBuf[selectedPilotIdx].difficulty = 0;
            hallfameBuf[selectedPilotIdx].theater = 0;
            pilotNameInput(screenBuf, MAX_PILOT_NAME_LEN, PILOT_NAME_HEIGHT, PILOT_NAME_HEIGHT, &hallfameBuf[selectedPilotIdx]);
            pilotToGameData((uint8 *)&hallfameBuf[selectedPilotIdx]);
            shiftIdx = selectedPilotIdx;
            while (shiftIdx < HALLFAME_SLOTS - 1) {
                hallfameBuf[shiftIdx] = hallfameBuf[shiftIdx + 1];
                shiftIdx++;
            }
            gameDataToPilot(&hallfameBuf[HALLFAME_SLOTS - 1]);
            selectedPilotIdx = HALLFAME_SLOTS - 1;
            if (doFcbSearch() != 0) {
                saveHallfame();
            }
            displayPilots();
            continue;
        case KEYCODE_UPARROW:
            selectedPilotIdx--;
            goto handleArrow;
        case KEYCODE_DNARROW:
            selectedPilotIdx++;
            goto handleArrow;
        case KEYCODE_LEFTARROW:
            selectedPilotIdx -= PILOTS_PER_COLUMN;
            goto handleArrow;
        case KEYCODE_RIGHTARROW:
            selectedPilotIdx += PILOTS_PER_COLUMN;
        handleArrow:
            selectedPilotIdx &= HALLFAME_SLOTS - 1;
            xPos = (prevIdx < PILOTS_PER_COLUMN) ? PILOT_COL_LEFT : PILOT_COL_RIGHT;
            yPos = ((prevIdx & (PILOTS_PER_COLUMN - 1)) * PILOT_ROW_HEIGHT) + PILOT_TOP_MARGIN;
            // looks like ChangeColor() from library.h?
            gfx_switchColor(screenBuf, xPos, yPos, xPos + PILOT_ENTRY_WIDTH, yPos + PILOT_NAME_HEIGHT, COLOR_WHITE, COLOR_LIGHTGRAY);
            xPos = (selectedPilotIdx < PILOTS_PER_COLUMN) ? PILOT_COL_LEFT : PILOT_COL_RIGHT;
            yPos = ((selectedPilotIdx & (PILOTS_PER_COLUMN - 1)) * PILOT_ROW_HEIGHT) + PILOT_TOP_MARGIN;
            gfx_switchColor(screenBuf, xPos, yPos, xPos + PILOT_ENTRY_WIDTH, yPos + PILOT_NAME_HEIGHT, COLOR_LIGHTGRAY, COLOR_WHITE);
        }
}

void blinkPilot() {
    int16 xPos, yPos;
    if (pilotSelectFlag == 0) return;
    waitMdaCgaStatus(6);
    xPos = selectedPilotIdx < PILOTS_PER_COLUMN ? PILOT_COL_LEFT : PILOT_COL_RIGHT;
    yPos = (int16)(((selectedPilotIdx & (PILOTS_PER_COLUMN - 1)) * PILOT_ROW_HEIGHT) + PILOT_TOP_MARGIN);
    gfx_switchColor(screenBuf, xPos, yPos, xPos + PILOT_ENTRY_WIDTH, yPos + PILOT_NAME_HEIGHT, blinkColors[blinkColorIdx], blinkColors[blinkColorIdx ^ 1]);
    blinkColorIdx ^= 1;
    gfx_commitPage();
}

void gameDataToPilot(struct Pilot *pilot) {
    // uint16 var_4;
    int charIdx;
    for (charIdx = 0; (pilot->name[charIdx] = gameData->pilotName[charIdx]); charIdx++) {
    }
    pilot->total_score = gameData->totalScore;
    pilot->last_score = gameData->lastScore;
    pilot->theater = (int8)gameData->theater;
    pilot->difficulty = (int8)gameData->difficulty;
    pilot->rank = (int8)((gameData->rankHigh * 64) + gameData->rank);
    pilot->medals = (uint8)((uint8)((gameData->campaignProgress == 2) ? 0x20 : 0) + (uint8)((gameData->campaignProgress == 1) ? 0x40 : 0) + gameData->medals);
}

// TODO: change argument to struct Pilot
void pilotToGameData(const uint8 *pilotData) {
    int charIdx;
    for (charIdx = 0; 1; charIdx++) {
        if ((gameData->pilotName[charIdx] = pilotData[charIdx]) == '\0') break;
    }
    gameData->totalScore = rdU32(pilotData + ROSTER_SCORE_LO);
    gameData->lastScore = rdU16(pilotData + ROSTER_LASTSCORE);
    gameData->theater = *(pilotData + ROSTER_THEATER);
    gameData->difficulty = *(pilotData + ROSTER_DIFFICULTY);
    gameData->rank = *(pilotData + ROSTER_UNK1) & 0xf;
    gameData->medals = *(pilotData + ROSTER_UNK2) & 0x1f;
    gameData->rankHigh = *(pilotData + ROSTER_UNK1) >> 6;
    gameData->campaignProgress = 0;
    gameData->pilotIdx = (uint16)selectedPilotIdx;
}

void pilotNameInput(int16 *page, int a, int b, int c, struct Pilot *pilot) {
    int blinkToggle;
    int xPos, yPos;
    int nameLen;
    uint16 keyCode;
    int rankWidth;
    blinkToggle = 0;
    xPos = (selectedPilotIdx < PILOTS_PER_COLUMN) ? PILOT_COL_LEFT : PILOT_COL_RIGHT;
    yPos = ((selectedPilotIdx & (PILOTS_PER_COLUMN - 1)) * PILOT_ROW_HEIGHT) + PILOT_TOP_MARGIN;
    clearRect(page, (int16)xPos, (int16)yPos, (int16)(xPos + PILOT_ENTRY_WIDTH), (int16)(yPos + 35));
    drawStringAt(page, ranks[0], (int16)xPos, (int16)yPos);
    xPos += (rankWidth = stringWidth(page, ranks[0]));
    rankWidth = PILOT_ENTRY_WIDTH - rankWidth;
    screenBuf[3] = 0;
    clearRect(page, 15, 192, 303, 197);
    drawStringCentered(pageNumPtr, "\214ENTER YOUR NAME !", 15, 192, 289);
    misc_clearKeyFlags();
    keyCode = KEYCODE_CTRLX;
    do {
        switch (keyCode) {
        case KEYCODE_CTRLX:
            nameLen = 0;
            pilot->name[0] = '\0';
            clearRect(page, (int16)xPos, (int16)yPos, (int16)(xPos + rankWidth), (int16)(yPos + c));
            drawStringAt(page, pilot->name, (int16)xPos, (int16)yPos);
            break;
        case 8: // backspace
            if (nameLen > 0) {
                nameLen--;
                pilot->name[nameLen] = '\0';
                // 2403 - duplicate code block coalesced with above
                clearRect(page, (int16)xPos, (int16)yPos, (int16)(xPos + rankWidth), (int16)(yPos + c));
                drawStringAt(page, pilot->name, (int16)xPos, (int16)yPos);
            }
            break;
        default:
            if (keyCode >= 0x20 && keyCode <= 0x7f && nameLen < a && stringWidth(page, pilot->name) <= 144) {
                pilot->name[nameLen++] = (char)keyCode;
                pilot->name[nameLen] = '\0';
                clearRect(page, (int16)xPos, (int16)yPos, (int16)(xPos + rankWidth), (int16)(yPos + c));
                drawStringAt(page, pilot->name, (int16)xPos, (int16)yPos);
            }
            break;
        }
        gfx_commitPage();
        while (getJoyKey() == 0) {
            waitMdaCgaStatus(3);
            gfx_switchColor(page, xPos, yPos - 1, xPos + rankWidth, yPos + c,
                            pilotNameInputColors[blinkToggle], pilotNameInputColors[blinkToggle ^ 1]);
            blinkToggle ^= 1;
            page[3] = pilotNameInputColors[blinkToggle];
            gfx_commitPage();
        }
        keyCode = (uint16)readInputKey();
        if ((keyCode & 0xff) != 0) {
            keyCode &= 0xff;
        }
        if (keyCode == KEYCODE_ENTER) {
            screenBuf[3] = 0;
            clearRect(page, 15, 192, 303, 197);
            return;
        }
    } while (true);
}

/* File layout: the selected slot as a 16-bit word, then the eight pilot records. */
static bool readRoster(bool fromGameDir) {
    uint8 data[HALLFAME_FILESZ];
    struct Pilot pilots[HALLFAME_SLOTS];
    int slotIdx;
    if (!readSaveFile("HallFame", data, sizeof(data), fromGameDir)) return false;
    memcpy(pilots, data + 2, sizeof(pilots));
    bool valid = rdU16(data) < HALLFAME_SLOTS;
    for (slotIdx = 0; slotIdx < HALLFAME_SLOTS; slotIdx++) {
        if (!memchr(pilots[slotIdx].name, '\0', PILOTNAMELEN)) valid = false;
        if ((pilots[slotIdx].rank & 0xf) >= NUM_RANKS) valid = false;
    }
    if (!valid) {
        LogWarn(("The pilot roster in the %s directory is damaged", fromGameDir ? "game" : "save"));
        return false;
    }
    selectedPilotIdx = rdU16(data);
    memcpy(hallfameBuf, pilots, sizeof(pilots));
    return true;
}

void loadHallfame(void) {
    /* The file is older than the roster in memory, and gameData->pilotIdx refers to
     * the slots in memory. */
    if (rosterUnsaved) return;
    if (!readRoster(false) && !readRoster(true)) {
        LogWarn(("No usable pilot roster found"));
    }
}

void saveHallfame() {
    uint8 data[HALLFAME_FILESZ];
    const uint16 selected = (uint16)selectedPilotIdx;
    memcpy(data, &selected, 2);
    memcpy(data + 2, hallfameBuf, HALLFAME_SLOTS * HALLFAME_RECORDSZ);
    rosterUnsaved = !writeSaveFile("HallFame", data, sizeof(data));
}

int getJoyKey() {
    if (commData->setupUseJoy == 1) {
        if (misc_readJoystick(0) != 0) return 1;
    }
    if (cbreakHit != 0) {
        cleanup();
        restoreCbreakHandler();
        exit(0);
    }
    return misc_checkKeyBuf() == 0;
}

/* ---- merged from stinkey.c ---- */
int readInputKey() {
    int key;
    if (commData->setupUseJoy == 1) {
        do {
            if (misc_checkKeyBuf() == 0) break;
        } while (misc_readJoystick(0) == 0);
        if (misc_checkKeyBuf() != 0) {
            key = KEYCODE_ENTER;
            goto checkKey;
        }
    }
    key = misc_getKey();
checkKey:
    if (key == KEYCODE_ALTQ || cbreakHit != 0) {
        cleanup();
        if (cbreakHit != 0) restoreCbreakHandler();
        exit(0);
    }
    return key;
}
