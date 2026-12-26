#include "SDL3/SDL_oldnames.h"
#include "inttype.h"
#include "offsets.h"
#include "comm.h"
#include "gfx.h"
#include "slot.h"
#include "const.h"
#include "log.h"
#include "stalloc.h"
#include "stcode.h"
#include "stdata.h"
#include "stgen.h"
#include "stinit.h"
#include "stmissn.h"
#include "stpilot.h"
#include "sttypes.h"
#include "shared/common.h"

#include <dos.h>

/* Private helpers for this translation unit. */
void advanceCampaign(int16 missionFlown);

/* A flown mission moves the pilot on to the next theater. After the last one the
 * tour starts over at a higher difficulty. */
void advanceCampaign(int16 missionFlown) {
    if (missionFlown != 0 && commData->trainingFlag == 0 && gameData->campaignProgress == 0 && gameData->theater < NUM_THEATERS &&
        ++(gameData->theater) == NUM_THEATERS) {
        gameData->theater = THEATER_LIBYA;
        if (gameData->difficulty < MAX_DIFFICULTY) {
            gameData->difficulty++;
        }
    }
}

int start_main(void) {
    uint8 introStage;
    uint16 difficulty;
    int16 theater;
    int16 titleFadeDac;
    int16 missionFlown = commData->missionFlown;

    commData->missionFlown = 0;

    installCBreakHandler();
    /* gfx/misc/sound are called directly in the merged build — no overlay
     * slot trampolines to populate. */
    initGraphics();
    audio_shutdown();
    audio_setup(0, 0);
#ifndef DEBUG_AUTOSTART
    if (commData->needSplash == 1) {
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
            for (introStage = 0; introStage < 2; introStage++) {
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
        waitMdaCgaStatus(4);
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
    gameData->difficulty = DIFFICULTY_ROOKIE; /* starts in the air */
    gameData->theater = THEATER_LIBYA;
    gameData->missionReady = 1;
    gameData->isCampaignMission = 0;
    gameData->campaignProgress = 0;
    gameData->rand = 12345;
    joyAxes[0] = joyAxes[1] = JOY_CENTER;
    srand(gameData->rand);
    if (!missionGenerate()) return 0;
#else
    difficulty = gameData->difficulty;
    theater = gameData->theater;
    advanceCampaign(missionFlown);

    clearKeybuf();
    if (commData->setupUseJoy == 1) {
        /*
            This data of length 0x14 is copied by su.exe into the COMM block, then later this copies it from there onto the stack (???)
            1CC2:0CDE     6D 01 6D 01 00 00 00 00 73 01 73 01 00 00 00 00  m.m.....s.s.....\n            1CC2:0CEE     6E 01 6E 01 00 00 00 00 01 00 01 00 00 00 00 00  n.n.............\n        */
        copyJoystickData(commData->joyData);
    } else {
        joyAxes[0] = joyAxes[1] = JOY_CENTER;
    }
    joyReady[0] = 1;
    menuSprites = (uint16)gfx_allocSpriteBuf();
    pilotSelect(missionFlown);
selectMission:
    missionPick = -1;
    missionSelect();
    gameData->missionReady = 1;
    gameData->isCampaignMission = 1;
    gameData->campaignProgress = 0;
    /* Check if same diff and thea picked as last time */
    if (gameData->difficulty == difficulty && gameData->theater == theater && missionPick == -1 && askRepeatMission() != 0)
        goto doSrand;
    gameData->rand = (int16)rand();
doSrand:
    srand(gameData->rand);
    missionDecode();
    if (!missionGenerate()) goto selectMission;
#endif
#ifdef DEBUG_AUTOSTART
    /* Auto-start: skip ONLY the interactive screens (printMission briefing and
       the checkDiskA disk prompt). Everything else must run exactly as the
       normal path below -- in particular the f15.spr sprite-sheet load into
       commData->gfxInitResult, which egame reads as gfxBufPtr for the radar /
       tactical-map / HUD sprites. */
    exitCode = 12;
    restoreCbreakHandler();
    commData->needSplash = 0;
    gfx_setFadeSteps(8);
    /* Decode the F15.SPR sprite sheet into its sprite-buffer image. gfxInitResult
     * is the buffer handle from game_init, which egame reads as gfxBufPtr. */
    loadPic("f15.spr", commData->gfxInitResult);
    if (gameData->missionReady > 1) {
        commData->trainingFlag = 1;
    } else {
        commData->trainingFlag = 0;
    }
#else
    if (gameData->difficulty != DIFFICULTY_DEMO) {
        printMission();
    }
    checkDiskA();
    exitCode = 12;
    restoreCbreakHandler();
    commData->needSplash = 0;
    gfx_setFadeSteps(8);
    /* Decode the F15.SPR sprite sheet into its sprite-buffer image. gfxInitResult
     * is the buffer handle from game_init, which egame reads as gfxBufPtr. */
    loadPic("f15.spr", commData->gfxInitResult);
    if (gameData->missionReady > 1) {
        commData->trainingFlag = 1;
    } else {
        commData->trainingFlag = 0;
    }
#endif /* !DEBUG_AUTOSTART */
    briefingSceneEnd(); /* briefing board is done; stop the HD scene recorder + hook */
    misc_clearKeyFlags();
    clearRect(bufPtr, 0, 0, SCREEN_MAXX, SCREEN_MAXY);
    return exitCode;
}
