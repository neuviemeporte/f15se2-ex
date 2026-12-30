/* stmain.c - main() of start, waiting for input, and full screen pictures */
#include "inttype.h"
#include "comm.h"
#include "gfx.h"
#include "slot.h"
#include "const.h"
#include "log.h"
#include "stcode.h"
#include "stdata.h"
#include "stgen.h"
#include "stmain.h"
#include "stmissn.h"
#include "stpilot.h"
#include "sttypes.h"
#include "shared/common.h"

#include <dos.h>
#include <SDL3/SDL.h>

/* Private helpers for this translation unit. */
void advanceCampaign(int16 missionFlown);

/* The screen, as passed to the graphics overlay */
struct PageDesc bufPageDesc = {
    0,                    /* page */
    TEXTMODE_TRANSPARENT, /* textMode */
    COLOR_WHITE,          /* color */
    COLOR_BLACK,          /* bgColor */
    0, 0,                 /* x, y */
    FONT_NORMAL,          /* font */
    0, 0, 0, 0            /* clipTop, clipBottom, clipLeft, clipRight */
};
/* Aligned because macOS ld rejects a pointer at an offset that an odd-sized packed neighbour left. */
alignas(void *) struct PageDesc *bufPtr = &bufPageDesc;

/* A flown mission moves the pilot on to the next theater. After the last one the
 * tour starts over at a higher difficulty. */
void advanceCampaign(int16 missionFlown) {
    if (missionFlown != 0 && commonInfo->trainingFlag == 0 && gameVars->careerState == CAREER_ACTIVE && gameVars->theater < NUM_THEATERS &&
        ++(gameVars->theater) == NUM_THEATERS) {
        gameVars->theater = THEATER_LIBYA;
        if (gameVars->difficulty < MAX_DIFFICULTY) {
            gameVars->difficulty++;
        }
    }
}

int start_main(void) {
    int16 initialTheater;
    uint16 initialDifficulty;
    uint8 waitLoop;
    int16 titleFadeDac;
    int16 missionFlown = commonInfo->missionFlown;

    commonInfo->missionFlown = 0;

    initGraphics();
    audio_shutdown();
    audio_setup(0, 0);
#ifndef DEBUG_AUTOSTART
    if (commonInfo->needSplash == 1) {
        gfx_setFadeSteps(5);
        openShowPic("labs.pic", 0);
        gfx_commitPage();
        setTimerIrqHandler();
        for (timerCounter = 0; timerCounter < MPS_TIMEOUT;) {
            if (misc_checkKeyBuf() == 0) {
                misc_getKey();
                break;
            }
        }
        if (timerCounter >= MPS_TIMEOUT) { // key was not pressed, show adv.pic
            gfx_waitRetrace();
            gfx_setFadeSteps(15);
            openShowPic("adv.pic", 0);
            gfx_commitPage();
            gfx_flipPage();
            for (waitLoop = 0; waitLoop < 2; waitLoop++) {
                for (timerCounter = 0; timerCounter < ADV_TIMEOUT;) {
                    if (misc_checkKeyBuf() == 0) {
                        misc_getKey();
                        goto checkEga;
                    }
                }
            }
        }

    checkEga:
        /* Ask SDL for the hi-res title resolution; if it takes, show the 640x350
         * title, otherwise fall back to the 320x200 one. Either way we restore
         * the 320x200 game resolution afterwards. */
        if (video_setHiRes()) {
            showPic640("Title640.Pic");
            titleFadeDac = 2;
        } else {
            gfx_setFadeSteps(1);
            openShowPic("title16.pic", 0);
            gfx_commitPage();
            gfx_setDac(4);
            titleFadeDac = 0;
        }
        waitRetraces(4);
        audio_playIntro();
        restoreTimerIrqHandler();
        gfx_setDac(titleFadeDac);
        misc_getKey();
        gfx_waitRetrace();
        gfx_setMode13();
    }
#endif /* !DEBUG_AUTOSTART */

#ifdef DEBUG_AUTOSTART
    /* Auto-start: skip UI, set hardcoded difficulty/theater, go straight to egame */
    gameVars->difficulty = DIFFICULTY_ROOKIE; /* starts in the air */
    gameVars->theater = THEATER_LIBYA;
    gameVars->missionReady = 1;
    gameVars->isCampaignMission = 0;
    gameVars->careerState = CAREER_ACTIVE;
    gameVars->rand = 12345;
    joyAxes[0] = joyAxes[1] = JOY_CENTER;
    srand(gameVars->rand);
    if (!loadWorldAndGenerateMission()) return 0;
#else
    initialDifficulty = gameVars->difficulty;
    initialTheater = gameVars->theater;
    advanceCampaign(missionFlown);

    clearKeybuf();
    if (commonInfo->setupUseJoy != 1) {
        joyAxes[0] = joyAxes[1] = JOY_CENTER;
    }
    spriteBitmapSegment = (uint16)gfx_allocSpriteBuf();
    selectPilot(missionFlown);
selectMission:
    missionPick = HISTORICAL_NONE;
    selectMission();
    gameVars->missionReady = 1;
    gameVars->isCampaignMission = 1;
    gameVars->careerState = CAREER_ACTIVE;
    /* Check if same diff and thea picked as last time */
    if (gameVars->difficulty == initialDifficulty && gameVars->theater == initialTheater && missionPick == HISTORICAL_NONE && askRepeatMission() != 0) {
        /* Keep the seed, for the same mission. */
    } else {
        gameVars->rand = (int16)rand();
    }
    srand(gameVars->rand);
    showDecodingMessage();
    if (!loadWorldAndGenerateMission()) goto selectMission;
    if (gameVars->difficulty != DIFFICULTY_DEMO) {
        showMissionBriefing();
    }
    checkDiskA();
#endif
    exitCode = EXIT_MENU;
    commonInfo->needSplash = 0;
    gfx_setFadeSteps(8);
    /* egame takes the radar, map and HUD sprites from here */
    loadPic("f15.spr", commonInfo->gfxInitResult);
    if (gameVars->missionReady > 1) {
        commonInfo->trainingFlag = 1;
    } else {
        commonInfo->trainingFlag = 0;
    }
    briefingSceneEnd(); /* briefing board is done; stop the HD scene recorder + hook */
    gfx_freeSpriteBuf(spriteBitmapSegment);
    spriteBitmapSegment = 0;
    misc_clearKeyFlags();
    clearRect(bufPtr, 0, 0, SCREEN_MAXX, SCREEN_MAXY);
    return exitCode;
}

void initGraphics() {
    seedRandom();
    misc_clearKeyFlags();
}

void clearKeybuf() {
    while (misc_checkKeyBuf() == 0) {
        misc_getKey();
    }
}

void stWaitForKeyOrJoy(void) {
    while (pollKeyOrJoy() == 0) {}
}

int pollKeyOrJoy() {
    if (commonInfo->setupUseJoy == 1) {
        if (misc_readJoyButton(0) != 0) {
            return 1;
        }
    }
    if (cbreakHit != 0) {
        cleanup();
        exit(0);
    }
    if (misc_checkKeyBuf() != 0) {
        return 0;
    }
    // alt-q hit check
    if (misc_getKey() == KEYCODE_ALTQ) {
        cleanup();
        exit(0);
    }
    return 1;
}

void waitRetraces(int16 iter) {
    SDL_Delay(1000 * iter / 60);
}

void showPic640(const char *filename) {
    SDL_IOStream *fileHandle;
    gfx_setDac(0);
    fileHandle = openFileWrapper(filename, 0);
    picBlit(fileHandle, 0);
    closeFileWrapper(fileHandle);
}
