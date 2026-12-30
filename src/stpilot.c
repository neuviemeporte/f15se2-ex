/* stpilot.c - the pilot roster: selecting, naming, loading and saving pilots */
#include "stcode.h"
#include "stdata.h"
#include "stmain.h"
#include "stmissn.h"
#include "stpilot.h"
#include "stsprit.h"
#include "sttypes.h"
#include "const.h"
#include "gfx.h"
#include "slot.h"
#include "comm.h"
#include "shared/common.h"
#include "log.h"

#include <stdio.h>
#include <dos.h>
#include <string.h>

int selectedPilotNo;
struct Pilot hallOfFame[8];

/* Private helpers for this translation unit. */
void updateHallfame();
void drawPilotRoster(void);
void drawPilotEntry(int);
void processPilotInput();
void gameDataToPilot(struct Pilot *pilot);
void pilotToGameData(const struct Pilot *pilot);
void inputPilotName(struct PageDesc *page, int maxLength, int height, struct Pilot *pilot);
void loadHallfame(void);
void saveHallfame();
int isKeyOrJoyPending();
int readKeyOrJoy();

uint8 pilotSelectFlag = 0;
/* The last save failed, so the roster only exists in memory. */
static bool rosterUnsaved = false;

/* The screen, and the same with the font of the line at the bottom */
struct PageDesc screenDesc = {
    0,                    /* page */
    TEXTMODE_TRANSPARENT, /* textMode */
    COLOR_LIGHTGRAY,      /* color */
    COLOR_BLACK,          /* bgColor */
    0, 0,                 /* x, y */
    FONT_NORMAL,          /* font */
    0, 0, 0, 0            /* clipTop, clipBottom, clipLeft, clipRight */
};
alignas(void *) struct PageDesc *screenBuf = &screenDesc;
struct PageDesc pageNumPageDesc = {
    0,                    /* page */
    TEXTMODE_TRANSPARENT, /* textMode */
    COLOR_LIGHTRED,       /* color */
    COLOR_BLACK,          /* bgColor */
    0, 0,                 /* x, y */
    FONT_TINY,            /* font */
    0, 0, 0, 0            /* clipTop, clipBottom, clipLeft, clipRight */
};
alignas(void *) struct PageDesc *pageNumPtr = &pageNumPageDesc;

const char *ranks[] = {"2nd Lt. ", "1st Lt. ", "Capt. ", "Major ", "Lt Col. ", "Colonel ", "Gen. "};

/* Where the seven medals are in the sprites, they are all 16 high */
extern const uint8 medalSpriteX[] = {130, 113, 129, 112, 111, 161, 159};
extern const uint8 medalSpriteY[] = {128, 128, 179, 179, 145, 145, 162};
extern const uint8 medalWidth[] = {9, 11, 11, 13, 47, 11, 15};

void selectPilot(int16 missionFlown) {
    gfx_waitRetrace();
    loadHallfame();
    if (missionFlown != 0) {
        updateHallfame();
    }
    gfx_setFadeSteps(4);
    loadPic("ArmPiece.Pic", spriteBitmapSegment);
    gfx_setFadeSteps(7);
    openShowPic("HiScore.Pic", screenBuf->page);
    drawPilotRoster();
    gfx_setDac(1);
    gfx_flipPage();
    processPilotInput();
    pilotToGameData(&hallOfFame[selectedPilotNo]);
    screenBuf->bgColor = 0;
    clearRect(screenBuf, 0, 0, SCREEN_MAXX, SCREEN_MAXY);
}

void updateHallfame() {
    int shiftIdx;
    if (gameVars->missionScore != 0) {
        for (selectedPilotNo = HALLFAME_SLOTS - 2; selectedPilotNo >= 0; selectedPilotNo--) {
            if (hallOfFame[selectedPilotNo].totalScore >= gameVars->totalScore) break;
        }
        selectedPilotNo++;
        for (shiftIdx = gameVars->pilotIdx - 1; shiftIdx >= selectedPilotNo; shiftIdx--) {
            hallOfFame[shiftIdx + 1] = hallOfFame[shiftIdx];
        }
    } else {
        selectedPilotNo = gameVars->pilotIdx;
    }
    gameDataToPilot(&hallOfFame[selectedPilotNo]);
    if (checkDiskALabel() != 0) {
        saveHallfame();
        return;
    }
    screenBuf->bgColor = 0;
    clearRect(screenBuf, 0, 0, SCREEN_MAXX, SCREEN_MAXY);
    gfx_commitPage();
    screenBuf->color = COLOR_WHITE;
    drawStringCentered(screenBuf, "Original Disk in drive.  Roster will not be saved.", 0, 100, SCREEN_WIDTH);
    drawStringCentered(screenBuf, "Press a key to continue.", 0, 150, SCREEN_WIDTH);
    screenBuf->color = COLOR_LIGHTGRAY;
    gfx_flipPage();
    misc_getKey();
    gfx_waitRetrace();
}

void drawPilotRoster(void) {
    int pilotIdx;
    screenBuf->bgColor = 0;
    for (pilotIdx = 0; pilotIdx < HALLFAME_SLOTS; pilotIdx++) {
        drawPilotEntry(pilotIdx);
    }
    if (rosterUnsaved) {
        screenDesc.color = COLOR_LIGHTRED;
        drawStringCentered(pageNumPtr, "Could not save the pilot roster!", 0, 192, SCREEN_WIDTH);
    } else {
        screenDesc.color = COLOR_WHITE;
        drawStringCentered(pageNumPtr, "Use SELECTOR to choose pilot,  ESC to enter new pilot.", 0, 192, SCREEN_WIDTH);
    }
    gfx_commitPage();
}

void drawPilotEntry(int pilotIdx) {
    struct Pilot *pilot;
    int xPos, yPos, medalIndex, medalsExtent;
    pilot = &hallOfFame[pilotIdx];
    xPos = (pilotIdx < PILOTS_PER_COLUMN) ? PILOT_COL_LEFT : PILOT_COL_RIGHT;
    yPos = ((pilotIdx & (PILOTS_PER_COLUMN - 1)) * PILOT_ROW_HEIGHT) + PILOT_TOP_MARGIN;
    clearRect(screenBuf, (int16)xPos, (int16)(yPos - 1), (int16)(xPos + PILOT_ENTRY_WIDTH), (int16)(yPos + 32));
    screenDesc.color = (pilotIdx == selectedPilotNo) ? COLOR_WHITE : COLOR_LIGHTGRAY;
    strcpy(stStringBuffer, ranks[pilot->rank & 0xf]);
    strcat(stStringBuffer, pilot->name);
    drawStringCentered(screenBuf, stStringBuffer, (int16)xPos, (int16)yPos, 144);
    screenDesc.color = COLOR_LIGHTRED;
    screenDesc.font = FONT_SMALL;
    formatLong(pilot->totalScore, stStringBuffer);
    strcat(stStringBuffer, " (");
    formatInt(pilot->bestScore, &stStringBuffer[strlen(stStringBuffer)]);
    strcat(stStringBuffer, ")");
    drawStringCentered(screenBuf, stStringBuffer, (int16)xPos, (int16)(yPos + 9), 144);
    screenDesc.font = FONT_NORMAL;
    for (medalIndex = 0, medalsExtent = 0; medalIndex < 7; medalIndex++) {
        if ((pilot->medals & (1 << medalIndex)) != 0) {
            medalsExtent += medalWidth[medalIndex] + 4;
        }
    }
    xPos += (144 - medalsExtent) / 2;
    yPos += 17;
    // display medals
    for (medalIndex = 0; medalIndex < 7; medalIndex++) {
        if ((pilot->medals & (1 << medalIndex)) != 0) {
            showSprite(screenBuf->page, (int16)xPos, (int16)yPos, medalSpriteX[medalIndex], medalSpriteY[medalIndex], medalWidth[medalIndex], 16);
            xPos += medalWidth[medalIndex] + 4;
        }
    }
}

void processPilotInput() {
    int prevIdx, pilotSlot, yPos, xPos;
    pilotSelectFlag = 1;
    setTimerIrqHandler();
    for (;;) {
        prevIdx = selectedPilotNo;
        switch (readMenuInput()) {
        case KEYCODE_ENTER:
            if ((hallOfFame[selectedPilotNo].medals & PILOT_CAREER_OVER) == 0) {
                restoreTimerIrqHandler();
                pilotSelectFlag = 0;
                return;
            }
            continue;
        case KEYCODE_ESC:
            hallOfFame[selectedPilotNo].rank = 0;
            hallOfFame[selectedPilotNo].medals = 0;
            hallOfFame[selectedPilotNo].bestScore = 0;
            hallOfFame[selectedPilotNo].totalScore = 0;
            hallOfFame[selectedPilotNo].difficulty = 0;
            hallOfFame[selectedPilotNo].theater = 0;
            inputPilotName(screenBuf, MAX_PILOT_NAME_LEN, PILOT_NAME_HEIGHT, &hallOfFame[selectedPilotNo]);
            pilotToGameData(&hallOfFame[selectedPilotNo]);
            for (pilotSlot = selectedPilotNo; pilotSlot < HALLFAME_SLOTS - 1; pilotSlot++) {
                hallOfFame[pilotSlot] = hallOfFame[pilotSlot + 1];
            }
            gameDataToPilot(&hallOfFame[HALLFAME_SLOTS - 1]);
            selectedPilotNo = HALLFAME_SLOTS - 1;
            if (checkDiskALabel() != 0) {
                saveHallfame();
            }
            drawPilotRoster();
            continue;
        case KEYCODE_UPARROW:
            selectedPilotNo--;
            goto handleArrow;
        case KEYCODE_DNARROW:
            selectedPilotNo++;
            goto handleArrow;
        case KEYCODE_LEFTARROW:
            selectedPilotNo -= PILOTS_PER_COLUMN;
            goto handleArrow;
        case KEYCODE_RIGHTARROW:
            selectedPilotNo += PILOTS_PER_COLUMN;
        handleArrow:
            selectedPilotNo &= HALLFAME_SLOTS - 1;
            xPos = (prevIdx < PILOTS_PER_COLUMN) ? PILOT_COL_LEFT : PILOT_COL_RIGHT;
            yPos = ((prevIdx & (PILOTS_PER_COLUMN - 1)) * PILOT_ROW_HEIGHT) + PILOT_TOP_MARGIN;
            gfx_switchColor(screenBuf, xPos, yPos, xPos + PILOT_ENTRY_WIDTH, yPos + PILOT_NAME_HEIGHT, COLOR_WHITE, COLOR_LIGHTGRAY);
            xPos = (selectedPilotNo < PILOTS_PER_COLUMN) ? PILOT_COL_LEFT : PILOT_COL_RIGHT;
            yPos = ((selectedPilotNo & (PILOTS_PER_COLUMN - 1)) * PILOT_ROW_HEIGHT) + PILOT_TOP_MARGIN;
            gfx_switchColor(screenBuf, xPos, yPos, xPos + PILOT_ENTRY_WIDTH, yPos + PILOT_NAME_HEIGHT, COLOR_LIGHTGRAY, COLOR_WHITE);
        }
    }
}

/* The name of the selected pilot changes between these */
extern const int16 blinkColors[] = {COLOR_LIGHTGRAY, COLOR_WHITE};
int16 blinkColorIdx = 0;

void blinkPilot() {
    int16 xPos, yPos;
    if (pilotSelectFlag == 0) return;
    waitRetraces(6);
    xPos = selectedPilotNo < PILOTS_PER_COLUMN ? PILOT_COL_LEFT : PILOT_COL_RIGHT;
    yPos = (int16)(((selectedPilotNo & (PILOTS_PER_COLUMN - 1)) * PILOT_ROW_HEIGHT) + PILOT_TOP_MARGIN);
    gfx_switchColor(screenBuf, xPos, yPos, xPos + PILOT_ENTRY_WIDTH, yPos + PILOT_NAME_HEIGHT, blinkColors[blinkColorIdx], blinkColors[blinkColorIdx ^ 1]);
    blinkColorIdx ^= 1;
    gfx_commitPage();
}

void gameDataToPilot(struct Pilot *pilot) {
    int charIdx;
    for (charIdx = 0; (pilot->name[charIdx] = gameVars->pilotName[charIdx]); charIdx++) {
    }
    pilot->totalScore = gameVars->totalScore;
    pilot->bestScore = gameVars->bestScore;
    pilot->theater = (uint8)gameVars->theater;
    pilot->difficulty = (uint8)gameVars->difficulty;
    pilot->rank = (uint8)((gameVars->timesEjected * 64) + gameVars->rank);
    pilot->medals = (uint8)((uint8)((gameVars->careerState == CAREER_DEAD) ? PILOT_DEAD : 0) + (uint8)((gameVars->careerState == CAREER_DESK_JOB) ? PILOT_DESK_JOB : 0) + gameVars->medals);
}

void pilotToGameData(const struct Pilot *pilot) {
    int charIdx;
    for (charIdx = 0; (gameVars->pilotName[charIdx] = pilot->name[charIdx]) != '\0'; charIdx++) {
    }
    gameVars->totalScore = pilot->totalScore;
    gameVars->bestScore = pilot->bestScore;
    gameVars->theater = pilot->theater;
    gameVars->difficulty = pilot->difficulty;
    gameVars->rank = pilot->rank & 0xf;
    gameVars->medals = pilot->medals & 0x1f;
    gameVars->timesEjected = pilot->rank >> 6;
    gameVars->careerState = CAREER_ACTIVE;
    gameVars->pilotIdx = (uint16)selectedPilotNo;
}

/* The cursor changes between these */
extern const int16 pilotNameInputColors[] = {COLOR_BLACK, COLOR_DARKGRAY};

void inputPilotName(struct PageDesc *page, int maxLength, int height, struct Pilot *pilot) {
    int yPos, xPos, cursorOn, nameSize;
    uint16 keyCode;
    int nameWidth;
    cursorOn = 0;
    xPos = (selectedPilotNo < PILOTS_PER_COLUMN) ? PILOT_COL_LEFT : PILOT_COL_RIGHT;
    yPos = ((selectedPilotNo & (PILOTS_PER_COLUMN - 1)) * PILOT_ROW_HEIGHT) + PILOT_TOP_MARGIN;
    clearRect(page, (int16)xPos, (int16)yPos, (int16)(xPos + PILOT_ENTRY_WIDTH), (int16)(yPos + 35));
    drawStringAt(page, ranks[0], (int16)xPos, (int16)yPos);
    xPos += (nameWidth = stringWidth(page, ranks[0]));
    nameWidth = PILOT_ENTRY_WIDTH - nameWidth;
    screenBuf->bgColor = 0;
    clearRect(page, 15, 192, 303, 197);
    drawStringCentered(pageNumPtr, TEXT_LIGHTRED "ENTER YOUR NAME !", 15, 192, 289);
    misc_clearKeyFlags();
    keyCode = KEYCODE_CTRLX;
    while (keyCode != KEYCODE_ENTER) {
        switch (keyCode) {
        case KEYCODE_CTRLX:
            nameSize = 0;
            pilot->name[0] = '\0';
            clearRect(page, (int16)xPos, (int16)yPos, (int16)(xPos + nameWidth), (int16)(yPos + height));
            drawStringAt(page, pilot->name, (int16)xPos, (int16)yPos);
            break;
        case KEYCODE_BACKSPACE:
            if (nameSize > 0) {
                nameSize--;
                pilot->name[nameSize] = '\0';
                clearRect(page, (int16)xPos, (int16)yPos, (int16)(xPos + nameWidth), (int16)(yPos + height));
                drawStringAt(page, pilot->name, (int16)xPos, (int16)yPos);
            }
            break;
        default:
            if (keyCode >= 0x20 && keyCode <= 0x7f && nameSize < maxLength && stringWidth(page, pilot->name) <= 144) {
                pilot->name[nameSize++] = (char)keyCode;
                pilot->name[nameSize] = '\0';
                clearRect(page, (int16)xPos, (int16)yPos, (int16)(xPos + nameWidth), (int16)(yPos + height));
                drawStringAt(page, pilot->name, (int16)xPos, (int16)yPos);
            }
            break;
        }
        gfx_commitPage();
        while (isKeyOrJoyPending() == 0) {
            waitRetraces(3);
            gfx_switchColor(page, xPos, yPos - 1, xPos + nameWidth, yPos + height,
                            pilotNameInputColors[cursorOn], pilotNameInputColors[cursorOn ^ 1]);
            cursorOn ^= 1;
            page->bgColor = pilotNameInputColors[cursorOn];
            gfx_commitPage();
        }
        keyCode = (uint16)readKeyOrJoy();
        if ((keyCode & 0xff) != 0) {
            keyCode &= 0xff;
        }
    }
    screenBuf->bgColor = 0;
    clearRect(page, 15, 192, 303, 197);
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
        if (!memchr(pilots[slotIdx].name, '\0', PILOT_NAME_SIZE)) valid = false;
        if ((pilots[slotIdx].rank & 0xf) >= NUM_RANKS) valid = false;
    }
    if (!valid) {
        LogWarn(("The pilot roster in the %s directory is damaged", fromGameDir ? "game" : "save"));
        return false;
    }
    selectedPilotNo = rdU16(data);
    memcpy(hallOfFame, pilots, sizeof(pilots));
    return true;
}

void loadHallfame(void) {
    /* The file is older than the roster in memory, and gameVars->pilotIdx refers to
     * the slots in memory. */
    if (rosterUnsaved) return;
    if (!readRoster(false) && !readRoster(true)) {
        LogWarn(("No usable pilot roster found"));
    }
}

void saveHallfame() {
    uint8 data[HALLFAME_FILESZ];
    const uint16 selected = (uint16)selectedPilotNo;
    memcpy(data, &selected, 2);
    memcpy(data + 2, hallOfFame, HALLFAME_SLOTS * HALLFAME_RECORDSZ);
    rosterUnsaved = !writeSaveFile("HallFame", data, sizeof(data));
}

int isKeyOrJoyPending() {
    if (commonInfo->setupUseJoy == 1) {
        if (misc_readJoyButton(0) != 0) return 1;
    }
    if (cbreakHit != 0) {
        cleanup();
        exit(0);
    }
    return misc_checkKeyBuf() == 0;
}

int readKeyOrJoy() {
    int key;
    if (commonInfo->setupUseJoy == 1) {
        while (misc_checkKeyBuf() != 0 && misc_readJoyButton(0) == 0) {
        }
        if (misc_checkKeyBuf() != 0) {
            key = KEYCODE_ENTER;
        } else {
            key = misc_getKey();
        }
    } else {
        key = misc_getKey();
    }
    if (key == KEYCODE_ALTQ || cbreakHit != 0) {
        cleanup();
        exit(0);
    }
    return key;
}
