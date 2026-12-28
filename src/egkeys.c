/* egkeys.c - handling the keys, sounds, and the speed of the game */
#include "egcode.h"
#include "egcombat.h"
#include "egdata.h"
#include "egframe.h"
#include "egkeys.h"
#include "egmath.h"
#include "egmsg.h"
#include "egdraw.h"
#include "egtacmap.h"
#include "egtypes.h"
#include "log.h"
#include "gfx.h"
#include "slot.h"
#include "const.h"
#include "comm.h"

#include <dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Private helpers for this translation unit. */
void showSelectedWeapon();

/* How far the keys move the stick, 0 to 2 */
int16 kbdSensitivity = 2;
int16 fireCooldown = 0;
/* A key pressed in place of joystick button 0 or 1, see readButton(). */
int16 buttonKeys[2] = {0, 0};
/* How far the sound is turned down, 0 to 3. */
int16 soundReduction = 0;

void handleControls(uint16 scanCode) {
    buttonKeys[0] = buttonKeys[1] = 0;

    if (scanCode != 0) {
        switch (scanCode) {
        case SCAN_R:
            radarScopeRange++;
            if (radarScopeRange > 2)
                radarScopeRange = 0;
            switch (radarScopeRange) {
            case 0:
                msgSet("Long");
                break;
            case 1:
                msgSet("Medium");
                break;
            case 2:
                msgSet("Short");
                break;
            }
            msgAdd(" range radar");
            showTopMessage(stringBuffer);
            break;
        case SCAN_Z:
            zoomIn();
            break;
        case SCAN_X:
            zoomOut();
            break;
        case SCAN_F:
            releaseDecoy(DECOY_FLARE);
            break;
        case SCAN_C:
            releaseDecoy(DECOY_CHAFF);
            break;
        case SCAN_L:
            if (scaledAltitude != surfaceGroundHeight) {
                ownAircraftFlags ^= PLAYERF_GEAR_UP;
                gearAutoRaiseArmed = 0;
                makeSound(SOUND_GEAR, 2);
            }
            if (!(ownAircraftFlags & PLAYERF_GEAR_UP)) {
                exitTimeAccel();
            }
            break;
        case SCAN_ALT_D:
            graphicsDetails--;
            if (graphicsDetails < DETAIL_LOW) {
                /* Level 4 is the modern "extended" detail: full LOD detail plus the
                   long-range terrain/object draw distance (eg3dproj dense walk). */
                graphicsDetails = gfx_getModecode() == GFX_MODE_VGA ? 4 : DETAIL_HIGH;
            }
            msgSet("Detail Level ");
            msgAddInt(graphicsDetails);
            showTopMessage(stringBuffer);
            setupLodDistances();
            break;
        case SCAN_ALT_K:
            kbdSensitivity++;
            if (kbdSensitivity > 2)
                kbdSensitivity = 0;
            msgSet("Kybd Sensitivity");
            msgAddInt(kbdSensitivity + 1);
            showTopMessage(stringBuffer);
            break;
        case SCAN_ALT_M:
            msgSet("Memory Available:");
            msgAddInt(allocSize);
            showTopMessage(stringBuffer);
            break;
        case SCAN_ALT_F:
            msgSet("Jiffies/Frame ");
            msgAddInt(ticksOfFrame);
            showTopMessage(stringBuffer);
            break;
        case SCAN_ALT_A:
            /* ALT+A: toggle ACCEL (the "ACCEL" HUD tag, egtacmap.c). Originally this
             * halved framesPerSecond so each render-locked frame covered ~2x the
             * game-time. Render/sim decoupled (egsys.c): framesPerSecond is now
             * fixed physics precision, so ACCEL instead doubles the wall-clock sim
             * step rate via timeAccelMode in simStepNsNow(). */
            if (timeAccelMode == 1) {
                timeAccelMode = 2;
            } else {
                exitTimeAccel();
            }
            break;
        case SCAN_ALT_V:
            /* Original pre-increments in place (`inc [mem]`); the well-defined
             * equivalent stores the same final value, (old+1)&3. */
            soundReduction = (soundReduction + 1) & 3;
            msgSet("Sounds ");
            msgAddInt(3 - soundReduction);
            showTopMessage(stringBuffer);
            updateEngineSound();
            break;
        case SCAN_ALT_N:
            nightMode ^= 1;
            if (dacSupported != 0)
                setupDac();
            break;
        case SCAN_ALT_T:
            ownAircraftFlags ^= PLAYERF_TRAINING;
            if (ownAircraftFlags & PLAYERF_TRAINING) {
                commonInfo->trainingFlag |= 1;
            }
            break;
        case SCAN_S:
            weaponSlotIndex = 0;
            if (curCombatMode != WEAPONTYPE_AIR_TO_AIR)
                trackedTargetIsKilled = 0;
            curCombatMode = WEAPONTYPE_AIR_TO_AIR;
            showSelectedWeapon();
            break;
        case SCAN_M:
            weaponSlotIndex = 1;
            if (curCombatMode != WEAPONTYPE_AIR_TO_AIR)
                trackedTargetIsKilled = 0;
            curCombatMode = WEAPONTYPE_AIR_TO_AIR;
            showSelectedWeapon();
            break;
        case SCAN_G:
            weaponSlotIndex = 2;
            if (curCombatMode != WEAPONTYPE_AIR_TO_GROUND)
                trackedTargetIsKilled = 0;
            curCombatMode = WEAPONTYPE_AIR_TO_GROUND;
            showSelectedWeapon();
            break;
        case SCAN_D:
            directorMode++;
            if (directorMode > 2)
                directorMode = 0;
            msgSet("Director ");
            if (directorMode != 0) {
                msgAddInt(directorMode);
            } else {
                msgAdd("off");
            }
            showTopMessage(stringBuffer);
            break;
        case SCAN_W:
            waypointIndex++;
            if (waypointIndex > WAYPT_BASE)
                waypointIndex = WAYPT_PRIMARY;
            switch (waypointIndex) {
            case WAYPT_PRIMARY:
                showTopMessage("Waypoint: Primary Target");
                break;
            case WAYPT_SECONDARY:
                showTopMessage("Waypoint: Secondary Target");
                break;
            case WAYPT_BASE:
                showTopMessage("Waypoint: Friendly Airbase");
                targetData[1].baseIdx = landingBaseIndex;
                break;
            }
            break;
        case SCAN_P:
            if (autopilotAltitude != 0) {
                autopilotAltitude = 0;
                showTopMessage("Autopilot off");
            } else {
                autopilotAltitude = scaledAltitude < 1000 ? 1000 : scaledAltitude;
                showTopMessage("Autopilot on");
            }
            break;
        case SCAN_T:
            /* T designates the next target: air targets when an A2A missile is
               selected, ground/map targets otherwise. */
            if (curCombatMode == WEAPONTYPE_AIR_TO_AIR)
                airTargetLock |= TARGETLOCK_NEXT;
            else
                groundTargetLock |= TARGETLOCK_NEXT;
            break;
        case SCAN_BACKSPACE:
            buttonKeys[0] = 1;
            break;
        case SCAN_ENTER:
            buttonKeys[1] = 1;
            break;
        case SCAN_SPACEBAR:
            curViewNo = VIEW_COCKPIT;
            break;
        case SCAN_F1:
            curViewNo = VIEW_FORWARD;
            break;
        case SCAN_F2:
            curViewNo = VIEW_LEFT;
            break;
        case SCAN_F3:
            curViewNo = VIEW_RIGHT;
            break;
        case SCAN_F4:
            curViewNo = VIEW_REAR;
            break;
        case SCAN_F5:
            curViewNo = VIEW_EXT_FOLLOW;
            break;
        case SCAN_F6:
            curViewNo = VIEW_EXT_DYNAMIC;
            break;
        case SCAN_F7:
            curViewNo = VIEW_EXT_SIDE;
            break;
        case SCAN_F8:
            curViewNo = VIEW_MISSILE;
            break;
        case SCAN_F9:
            curViewNo = VIEW_EXT_TARGET;
            break;
        case SCAN_F10:
            curViewNo = VIEW_TARGET;
            break;
        case SCAN_ESCAPE:
            // First escape hit enables ejection, 2nd performs it - prevent accidental ejects
            if (!g_ejectPending) {
                showTopMessage("Eject -- Eject");
                g_ejectPending = 1;
                break;
            }
            if (ejected == 0) {
                makeSound(SOUND_EXPLOSION, 2);
                makeSound(SOUND_EJECT, 2);
                if ((abs(ourRoll) >> 5) + (abs(ourPitch) >> 5) + currentSpeedKnots > randomRange(500) + 500) {
                    /* landingType becomes LANDING_CRASHED, so the debriefing says "Crashed" and can never show its
                     * "Bailed & Died". */
                    finalizeMission(OUTCOME_EJECTION_FATAL);
                } else {
                    commonInfo->landingType = LANDING_EJECTED;
                }
                ejected = 1;
                pilotViewXMap = jetCoarsePosX;
                pilotViewYMap = jetCoarsePosY;
                pilotViewZMap = scaledAltitude + 8;
            }
            break;
        }

        if (ownAircraftFlags & PLAYERF_TRAINING) {
            switch (scanCode) {
            case SCAN_ALT_R:
                resupplyAircraft();
                break;
            case SCAN_ALT_S:
                playerJetFinePosY = (int32)(playerJetFinePosY + (0x20000L >> mapZoomLevel));
                break;
            case SCAN_ALT_X:
                playerJetFinePosY = (int32)(playerJetFinePosY - (0x20000L >> mapZoomLevel));
                break;
            case SCAN_ALT_Z:
                playerJetFinePosX = (int32)(playerJetFinePosX - (0x20000L >> mapZoomLevel));
                break;
            case SCAN_ALT_C:
                playerJetFinePosX = (int32)(playerJetFinePosX + (0x20000L >> mapZoomLevel));
                break;
            }
        }

        if (ejected != 0) {
            curViewNo = VIEW_EJECT;
        }
    }

    if (fireCooldown > 0)
        fireCooldown--;

    if (readButton(1) != 0 && fireCooldown == 0) {
        fireWeapon();
        fireCooldown = 4;
    }

    switchIndicatorColor(LAMP_GEAR, (ownAircraftFlags & PLAYERF_GEAR_UP) ? COLOR_RED
                                    : (currentSpeedKnots < 250 || (frameTick & 1))   ? COLOR_GREEN
                                    : COLOR_LIGHTGREEN);

    switchIndicatorColor(LAMP_BRAKES, (ownAircraftFlags & PLAYERF_BRAKES) ? COLOR_YELLOW : COLOR_GREEN);
}

/* By VOICECUE_*: voiceDataSize has to be larger than this for the cue to be played. The original has three entries, so
 * VOICECUE_SAFE_LANDING reads past the end; its 0 here always enables that cue. */
extern const int16 voiceCueThresholds[5] = {0x31F3, 0x4796, 0x5C92, 0, 0};

void showSelectedWeapon() {
    msgSet(playerWeapons[weaponSlots[weaponSlotIndex].weaponIdx].longName);
    msgAdd(weaponSlots[weaponSlotIndex].ammo == 0 ? " not available" : " armed");
    drawWeaponSelectMarker(weaponSlotIndex);
    showTopMessage(stringBuffer);
}

void makeSound(int soundId, int priority) {
    if (priority >= soundReduction && (ejected == 0 || priority > 1)) {
        audio_playSound(soundId);
    }
    updateEngineSound();
}

void playVoiceCue(int cue) {
    if (soundReduction < 2 && ejected == 0 &&
        (unsigned)voiceCueThresholds[cue] < (unsigned)voiceDataSize) {
        audio_playSample(cue);
    }
}

void updateEngineSound(void) {
    if (soundReduction != 0 || ejected != 0) {
        audio_engineDroneOff();
    } else {
        audio_engineDroneOn();
    }
}

void recalcTimeScale(void) {
    framesPerSecond = clampRange(framesPerSecond, 4 - timeAccelMode, 15);
    bulletEntryCount = clampRange((int16)(framesPerSecond << 1), 3, 16);
    alertStateFrames = 250 * framesPerSecond;
    escortsAlertTimerFloor = 200 * framesPerSecond;
}

void setupLodDistances(void) {
    int lod;
    /* Detail level 4 ("extended"): every object keeps its finest model and is
       never distance-culled, so the long-range terrain still resolves fully.
       Levels 0-3 use the original per-LOD distance thresholds. */
    int extended = graphicsDetails >= 4;
    for (lod = 0; lod < 6; lod++) {
        lodDistances[lod] =
            (int16)(extended ? 0x7fff : (0x20 << ((char)lod + (char)(graphicsDetails > DETAIL_HIGH ? DETAIL_HIGH : graphicsDetails))));
    }
    lodDistances[6] = (int16)(extended ? 0x7fff : lodDistances[5] + lodDistances[4]);
    lodDistances[7] = (int16)(extended ? 0x7fff : clampRange((int16)(lodDistances[5] << 1), 0x1000, 9999));
    /* Object-cull distance: how far an object is drawn at all (eg3drast.c
       transformAndCullObject). Level 4 lifts it together with the LOD table —
       otherwise distant planes/buildings/mountains are culled before the LOD
       pick runs, so the long-range terrain detail would have no visible effect. */
    cullDistances[0] =
        (int16)(extended ? 0x7fff : ((graphicsDetails > DETAIL_HIGH ? DETAIL_HIGH : graphicsDetails) * 3333 + 3333));
}

void exitTimeAccel() {
    if (timeAccelMode == 2) {
        timeAccelMode = 1;
    }
}
