#include "inttype.h"
#include "offsets.h"
#include "pointers.h"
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

int main(void) {
    char unusedK[6];
    int16 unusedI0;
    uint16 FAR *sharedPtr;
    int16 initialTheater;
    uint16 spritesSize;
    register bool isPcSpeaker;
    int16 unused, unusedF, unusedI;
    uint16 initialDifficulty;
    uint8 waitLoop;

    (void)unused;
    (void)unusedF;
    (void)unusedI;
    (void)unusedI0;
    (void)unusedK;

    log_set_app("start");
    FP_SEG(needSplash) = SEG_LOWMEM;
    FP_OFF(needSplash) = OFF_IACA_NEEDSPLASH;
    FP_SEG(gfxModeSetPtr) = SEG_LOWMEM;
    FP_OFF(gfxModeSetPtr) = OFF_IACA_FLAG2;
    FP_SEG(sharedPtr) = SEG_LOWMEM;
    FP_OFF(sharedPtr) = OFF_IACA_START;
    FP_SEG(commData) = *sharedPtr;
    FP_OFF(commData) = 0;
    FP_SEG(gameData) = *sharedPtr;
    FP_OFF(gameData) = COMM_GAMEDATA_OFFSET;
    installCBreakHandler();
    setupOverlaySlots(commData->miscOvlAddr);
    setupOverlaySlots(commData->gfxOvlAddr);
    setupOverlaySlots(commData->sndOvlAddr);
    gfx_storeBufPtr(commData->gfxInitResult, 2);
    hercFlag = commData->setupMono;
    initGraphics();
    audio_shutdown();
    audio_setup(0, 0);
#ifndef DEBUG_AUTOSTART
    if (*needSplash == 1) {
        gameData->campaignProgress = 1;
        gameData->difficulty = 0xffff;
        gameData->theater = 0xffff;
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
        if (commData->gfxModeNum >= GFX_MODE_EGA && (*MAKEFAR(uint8, SEG_BDA, OFF_BDA_EGASWITCH) & EGA_SWITCH_MASK) == EGA_SWITCH_VALUE) {
            if (commData->gfxModeNum != GFX_MODE_EGA) {
                setupOverlaySlots(loadOverlay("egraphic.exe"));
            }
            gfx_waitRetrace();
            showPic640("Title640.Pic");
        } else {
            gfx_setFadeSteps(1);
            gfx_waitRetrace();
            openShowPic("title16.pic", 0);
            gfx_commitPage();
            gfx_setDac(commData->gfxModeNum >= GFX_MODE_VGA ? 4 : 3);
        }
        waitMdaCgaStatus(4);
        isPcSpeaker = commData->sndOvlName[0] == 'I' || commData->sndOvlName[0] == 'i';
        if (isPcSpeaker != 0) restoreTimerIrqHandler();
        audio_playIntro();
        if (isPcSpeaker == 0) restoreTimerIrqHandler();
        if (commData->gfxModeNum >= GFX_MODE_EGA && (*MAKEFAR(uint8, SEG_BDA, OFF_BDA_EGASWITCH) & EGA_SWITCH_MASK) == EGA_SWITCH_VALUE) {
            gfx_setDac(2);
            getch();
            setupOverlaySlots(commData->gfxOvlAddr); /* restore temporarily shadowed overlay? */
            gfx_waitRetrace();
            gfx_setMode13(commData->setupMono);
        } else {
            gfx_setDac(0);
            getch();
        }
    }
#endif /* !DEBUG_AUTOSTART */

#ifdef DEBUG_AUTOSTART
    /* Auto-start: skip UI, set hardcoded difficulty/theater, go straight to egame */
    /* f15.com normally writes copy-protection magic into the COMM MCB; replicate here */
    *(int16 FAR *)((char FAR *)commData - 4) = COMM_MCB_VALUE_MAGIC1;
    *(int16 FAR *)((char FAR *)commData - 2) = COMM_MCB_VALUE_MAGIC2;
    gameData->difficulty = DIFFICULTY_ROOKIE; /* starts in the air */
    gameData->theater = THEATER_LIBYA;
    gameData->missionReady = 1;
    gameData->isCampaignMission = 0;
    gameData->campaignProgress = 0;
    gameData->rand = 12345;
    commData->startDone = 1;
    joyAxes[0] = joyAxes[1] = JOY_CENTER;
    srand(gameData->rand);
    missionGenerate();
#else
    initialDifficulty = gameData->difficulty;
    initialTheater = gameData->theater;
    if (commData->trainingFlag == 0 && gameData->campaignProgress == 0 && gameData->theater < NUM_THEATERS &&
        ++(gameData->theater) == NUM_THEATERS) {
        gameData->theater = THEATER_LIBYA;
        if (gameData->difficulty < MAX_DIFFICULTY) {
            gameData->difficulty++;
        }
    }

    clearKeybuf();
    if (commData->setupUseJoy == 1) {
        /*
            This data of length 0x14 is copied in su.exe at seg0001(683):d1 from dseg(692):eb4 to COMM:48, then later this copies it from there onto the stack (???)
            1CC2:0CDE     6D 01 6D 01 00 00 00 00 73 01 73 01 00 00 00 00  m.m.....s.s.....\n            1CC2:0CEE     6E 01 6E 01 00 00 00 00 01 00 01 00 00 00 00 00  n.n.............\n        */
        copyJoystickData(commData->joyData);
    } else {
        joyAxes[0] = joyAxes[1] = JOY_CENTER;
    }
    joyReady[0] = 1;
    spritesSize = gfx_getBufSize();
    menuSprites = allocBuffer(spritesSize);
    pilotSelect(*needSplash);
    missionSelect();
    gameData->missionReady = 1;
    gameData->isCampaignMission = 1;
    gameData->campaignProgress = 0;
    commData->startDone = 1;
    /* Check if same diff and thea picked as last time */
    if (gameData->difficulty == initialDifficulty && gameData->theater == initialTheater && missionPick == -1 && askRepeatMission() != 0)
        goto doSrand;
    gameData->rand = rand();
doSrand:
    srand(gameData->rand);
    missionDecode();
    missionGenerate();
#endif
#ifdef DEBUG_AUTOSTART
    /* Auto-start: skip ONLY the interactive screens (printMission briefing and
       the checkDiskA disk prompt). Everything else must run exactly as the
       normal path below -- in particular the f15.spr sprite-sheet load into
       commData->gfxInitResult, which egame reads as gfxBufPtr for the radar /
       tactical-map / HUD sprites. */
    exitCode[0] = 12;
    restoreCbreakHandler();
    *needSplash = 0;
    gfx_setFadeSteps(8);
    if (gfx_getVal() == 0) {
        openShowPic("f15.spr", 2);
    } else {
        loadPic("f15.spr", commData->gfxInitResult);
    }
    exportWorldToComm("temp.wld");
    commData->setupDone = 3;
    commData->continueFlag = 0;
    commData->restartFlag = 0;
    if (gameData->missionReady > 1) {
        commData->trainingFlag = 1;
    } else {
        commData->trainingFlag = 0;
    }
    misc_clearKeyFlags();
    clearRect(bufPtr, 0, 0, SCREEN_MAXX, SCREEN_MAXY);
    gfx_getCurPage(0);
    Log(("DEBUG_AUTOSTART - exiting with code %hd", exitCode[0]));
#ifdef DEBUG
    log_close();
#endif
    exit(exitCode[0]);
#else
    if (gameData->difficulty != DIFFICULTY_DEMO) {
        printMission();
    }
    checkDiskA();
    exitCode[0] = 12;
    restoreCbreakHandler();
    *needSplash = 0;
    gfx_setFadeSteps(8);
    if (gfx_getVal() == 0) {
        openShowPic("f15.spr", 2);
    } else {
        loadPic("f15.spr", commData->gfxInitResult);
    }
    exportWorldToComm("temp.wld");
    commData->setupDone = 3;
    commData->continueFlag = 0;
    commData->restartFlag = 0;
    if (gameData->missionReady > 1) {
        commData->trainingFlag = 1;
    } else {
        commData->trainingFlag = 0;
    }
    misc_clearKeyFlags();
    clearRect(bufPtr, 0, 0, SCREEN_MAXX, SCREEN_MAXY);
    gfx_getCurPage(0);
    Log(("exiting with code %hd", exitCode[0]));
#ifdef DEBUG
    log_close();
#endif
    exit(exitCode[0]);
#endif /* !DEBUG_AUTOSTART */
}

#ifndef NO_ASM
/* not used */
void checkQuitFlag(void) {
    if (cbreakHit != 0) {
        cleanup();
        restoreCbreakHandler();
        exit(0);
    }
}
#endif

void initGraphics() {
    /* unused stack data eliminated by compiler, but original binary has sub sp,0xe in preamble - ??? */
    uint8 unused[14];
    seedRandom();
    gfx_setPageN(0);
    gfx_allocPage(0);
    /* 0x4c4 - see f14 gmain.c InitGraphicPages() */
    gfx_storeBufPtr(page1Ptr = gfx_allocPage(1), 1); // 64k framebuffer @ 2cc0:0
    if (*gfxModeSetPtr == 0) {
        /* looks like arg is unused inside driver function, maybe it was in an older version of the overlay? */
        gfx_setMode13(commData->setupMono);
        /* 0x4f2, looks like a gfx mode set flag? */
        *gfxModeSetPtr = 1;
    }
    commData->gfxModeNum = gfx_getModecode();
    misc_clearKeyFlags();
}

void cleanup(void) {
    uint8 regs[0xe];
    if (timerHandlerInstalled == 1) {
        restoreTimerIrqHandler();
    }
    regs[1] = 0; // func 0
    regs[0] = 3; // mode 3 (80x25)
    intDispatch(IRQ_VIDEO, regs, regs);
    misc_clearKeyFlags();
}

#ifndef NO_ASM
/* These replace the library's, which would split the command line and copy the environment */
void _setargv(void) {
}

void _setenvp(void) {
}
#endif

void clearKeybuf() {
    while (misc_checkKeyBuf() == 0) {
        misc_getKey();
    }
}

void waitJoyKey(void) {
    while (joyOrKey() == 0) {}
}

int16 joyOrKey() {
    if (commData->setupUseJoy == 1) {
        if (misc_readJoystick(0) != 0) {
            return 1;
        }
    }
    if (cbreakHit != 0) {
        cleanup();
        restoreCbreakHandler();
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

void waitMdaCgaStatus(int16 iter) {
    while (iter-- != 0) {
        if (commData->setupMono != 0) {
            while ((inp(PORT_MDA_STATUS) & MDA_STATUS_RETRACE) == 0) {}
            while ((inp(PORT_MDA_STATUS) & MDA_STATUS_RETRACE) != 0) {}
        } else {
            while ((inp(PORT_CGA_STATUS) & CGA_STATUS_RETRACE) == 0) {}
            while ((inp(PORT_CGA_STATUS) & CGA_STATUS_RETRACE) != 0) {}
        }
    }
}

void drawLine(const int16 *pageNum, int16 x1, int16 y1, int16 x2, int16 y2, int16 color) {
    gfx_setPageN(*pageNum);
    gfx_setColor(color);
    lineX1 = x1;
    lineY1 = y1;
    lineX2 = x2;
    lineY2 = y2;
    drawLineWrapper();
    gfx_nop23();
}

void showPic640(const char *filename) {
    int16 fileHandle;
    intRegs[1] = INT_VID_MODESET;
    intRegs[0] = MODE_640_350;
    intDispatch(IRQ_VIDEO, intRegs, intRegs);
    gfx_setDac(4);
    fileHandle = openFileWrapper(filename, 0);
    picBlit(fileHandle, 0);
    closeFileWrapper(fileHandle);
}
