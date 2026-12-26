#include "eg3dview.h"
#include "egcode.h"
#include "egdata.h"
#include "egflight.h"
#include "egframe.h"
#include "egkeys.h"
#include "egmath.h"
#include "egpic.h"
#include "egtacmap.h"
#include "egthreat.h"
#include "egtypes.h"
#include "egui.h"
#include "offsets.h"
#include "log.h"
#include "gfx.h"
#include "r2d.h"
#include "slot.h"
#include "const.h"
#include "comm.h"
#include "eginput.h"
#include "input.h"

#include <dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Private helpers for this translation unit. */
void stepFlightModel();
void applyRotationDelta(const int16 *matA, const int16 *matB);
void computeAttitudeAngles(void);
void rebuildOrientation();
uint16 signedRatio16(int16, int16);
int valueToAngle(int value);
int complementAngle(int value);
void renderFrame();
void drawVectorShape(const int16 *shapeData);
void waitForKeyPress(void);

/* Put the aircraft on the ground, engine off, facing down the runway. */
static void initFlightState(void) {
    g_thrust = 0;
    g_setThrust = 0;
    g_velocity = 0;
    g_altitude = 0;
    g_playerViewAlt = 0;
    g_ourRoll = 0;
    g_ourPitch = 0;

    if (gameData->difficulty == DIFFICULTY_ROOKIE) {

        g_ourHead = (int16)(((g_playerMapY - (waypoints[1].mapY)) < 0x8000) ? 0 : 0x8000);
    } else {
        g_ourHead = (int16)((gameData->theater == THEATER_DESERT_STORM)
                                ? 0                                       // If true, the result is 0
                                : ((gameData->theater & 1) ? 0 : 0x8000)); // Else, evaluate the second condition
    }

    if (g_mapTargets[g_targetSlots[0].viewIndex].flags & TARGETF_CARRIER) {
        *((uint8 *)&g_ourHead + 1) += 4;
    }

    rebuildOrientation();
    UpdateThrottleState();
    g_initPhase = 1;
}

/* Read one key per step into keyScancode and act on the flight and system keys. */
static void handleFlightKeys(void) {
    keyScancode = 0;
    if (kbhit()) {
        keyScancode = (uint16)egReadKey();
        if (g_autopilotEngaged == 1) {
            g_directorMode = 0;
            g_autopilotEngaged = 0;
            g_viewMode = (ViewMode)0;
        }
    }

    while (kbhit()) {
        egReadKey(); // Flush keyboard buffer
    }

    // Main key dispatch logic
    switch ((uint16)keyScancode) {
    case SCAN_MINUS:
        g_setThrust = clampRange(g_setThrust - 10, 0, 100);
        UpdateThrottleState();
        break;
    case SCAN_EQUAL:
        g_setThrust = clampRange((int16)(g_setThrust + ((g_setThrust < 10) ? 5 : 10)), 0, 100);
        UpdateThrottleState();
        *((uint8 *)&g_playerPlaneFlags) &= ~PLAYERF_BRAKES;
        break;
    case SCAN_A:
        g_setThrust = 0x90;
        UpdateThrottleState();
        *((uint8 *)&g_playerPlaneFlags) &= ~PLAYERF_BRAKES;
        break;
    case SCAN_SHIFT_EQUAL:
        g_setThrust = 100;
        UpdateThrottleState();
        *((uint8 *)&g_playerPlaneFlags) &= ~PLAYERF_BRAKES;
        goto post_key_B_check;
    case SCAN_SHIFT_MINUS:
        g_setThrust = 0;
        makeSound(SOUND_ENGINE_STOP, 0);
        UpdateThrottleState();
        break;
    case SCAN_B:
        *((uint8 *)&g_playerPlaneFlags) ^= PLAYERF_BRAKES;
    post_key_B_check:
        if (!(*((uint8 *)&g_playerPlaneFlags) & PLAYERF_BRAKES) && g_groundAltitude != 0 && g_setThrust == 100) {
            g_velocity = 1350;
            makeSound(SOUND_CATAPULT, 2);
        }
        break;
    case SCAN_ALT_J:
        if (g_joyCalibTimer == 0) {
            initJoystickCalibration();
            g_joyCalibTimer = 40;
        }
        break;
    case SCAN_ALT_Q:
        finalizeMission(1);
        exitCode = 0;
        break;
    case SCAN_ALT_B:
        if (g_hudVisible != 0) {
            gfx_captureToImage(g_eg2dBacking, *g_pageFront, 0, 97, 0, 97, 320, 103);
        }
        setDrawColor(COLOR_BLACK);
        fillRectBoth(0, 0, 319, 199);
        blitSprite(0, 0, 113, 55, 12, 7, 0);
        waitForKeyPress();
        if (g_hudVisible != 0) {
            gfx_restoreFromImage(g_eg2dBacking, *g_pageFront, 0, 97, 0, 97, 320, 103);
            UpdateThrottleState();
        }
        break;
    case SCAN_ALT_P:
        waitForKeyPress();
        break;
    }
}

/* Turn the stick position into g_rollInput and g_pitchInput. */
static void readStickInput(void) {
    if (g_inputDisabled != 0) {
        joyAxes[0] = 0;
        joyAxes[1] = 0;
    } else {
        if (input_preferGamepad()) {
            readCalibratedJoystick();
        } else {

            // temp_si = g_kbdSensitivity + 1;
            joyAxes[0] = (uint8)(((int16)((uint8)g_joyRawX - 0x80) * (g_kbdSensitivity + 1)) / 3) - 0x80;

            joyAxes[1] = (uint8)(((int16)((uint8)g_joyRawY - 0x80) * (g_kbdSensitivity + 1)) / 3) - 0x80;
        }
    }

    g_rollInput = ((uint16)joyAxes[0] >> 4) - 8;
    if (g_rollInput < 0) g_rollInput++;

    g_pitchInput = ((uint16)joyAxes[1] >> 4) - 8;
    if (g_pitchInput < 0) g_pitchInput++;

    g_rollInput = -((abs(g_rollInput) + 2) * g_rollInput) * 2;
    g_pitchInput *= 6;
    if (g_pitchInput < 0) {
        g_pitchInput /= 2;
    }

    if (g_groundAltitude == g_playerViewAlt && g_pitchInput < 0 && g_ourPitch <= 0) {
        g_pitchInput = 0;
    }
}

/* Raise a forgotten gear at speed, and brake when parked with the engine off. */
static void updateGearAndBrakes(void) {
    if (g_knots > 350 && !(*((uint8 *)&g_playerPlaneFlags) & PLAYERF_GEAR_UP) && g_gearDownArmed != 0) {
        g_gearDownArmed = 0;
        *((uint8 *)&g_playerPlaneFlags) |= PLAYERF_GEAR_UP;
        hudMessage("Landing gear raised");
        makeSound(SOUND_GEAR, 2);
    }

    if (g_groundAltitude == g_playerViewAlt && g_setThrust == 0 && !(*((uint8 *)&g_playerPlaneFlags) & PLAYERF_BRAKES)) {
        *((uint8 *)&g_playerPlaneFlags) |= PLAYERF_BRAKES;
        hudMessage("Brakes on");
    }
}

/* Autopilot steering to waypoint 3, the landing base: lines up with the runway,
 * then controls the descent, throttle, brakes and gear. */
static void flyLandingApproach(void) {
    int16 tgtIdx, bearing;
    int16 tmpVal, headingErr;
    int16 dx, dy;
    int16 knotsScale;
    int16 nsSign;

    nsSign = g_takeoffNorthDir;
    tgtIdx = g_targetSlots[1].viewIndex;

    dx = (int16)(g_mapTargets[tgtIdx].mapX - g_playerMapX);
    dy = (int16)(g_mapTargets[tgtIdx].mapY - g_playerMapY);

    if (!(g_mapTargets[tgtIdx].flags & TARGETF_CARRIER)) {
        nsSign = (int16)(-signOf(dy));
    }

    dy = (int16)(dy + (((g_mapTargets[tgtIdx].flags & TARGETF_CARRIER) ? 30 : 0x40) * nsSign));

    headingErr = (int16)abs((int16)g_ourHead);
    if (nsSign == -1) {
        dx = (int16)(-dx);
        dy = (int16)(-dy);
        headingErr = (int16)abs((int16)(g_ourHead - 0x8000));
    }

    tmpVal = clampRange((int16)((abs(dx) + abs(dy)) * 2 + headingErr / 32), 50, 0x1000);
    if (tmpVal < 0x1000) {
        exitSlowMotion();
    }

    if (g_mapTargets[tgtIdx].flags & TARGETF_CARRIER) {
        tmpVal += 100;
    }

    if (g_inLandingCorridor != 0 && abs(headingErr) < 0x200) {
        tmpVal = -20;
    }

    dy = (int16)(g_mapTargets[tgtIdx].mapY + (((g_mapTargets[tgtIdx].flags & TARGETF_CARRIER) ? 28 : 56) * nsSign));

    dy = (int16)(dy + clampRange((int16)((abs(dx) * 4) + (headingErr / 16)), 0, 0xC00) * nsSign);

    *((uint8 *)&g_playerPlaneFlags) &= ~PLAYERF_BRAKES;

    if (headingErr > 0x4000) {
        dx = g_mapTargets[tgtIdx].mapX;
        tmpVal = 0x1000;
    } else {
        dx = (int16)(g_mapTargets[tgtIdx].mapX + (nsSign * dx * 2));
        if (g_setThrust * 80 < g_knots) {
            *((uint8 *)&g_playerPlaneFlags) |= PLAYERF_BRAKES;
        }
    }

    bearing = computeBearing(dx - g_playerMapX, g_playerMapY - dy);
    knotsScale = g_knots / 16;

    headingErr = (int16)(egClampValue((int16)(bearing - g_ourHead), (-knotsScale) << 8, knotsScale << 8) * 2);

    if (g_inLandingCorridor != 0) {
        headingErr = 0;
    }

    g_rollInput = -clampRange((int16)(headingErr - g_ourRoll) >> 6, -32, 32);

    g_setThrust = clampRange((int16)((abs(headingErr) / 256) + (tmpVal / 64)), 35, 80);
    UpdateThrottleState();

    tmpVal = (int16)egClampValue(((tmpVal - g_playerViewAlt) >> 3) + (g_rollPitchTrim >> 7), -24, 24);

    g_pitchInput = clampRange(tmpVal - (g_ourPitch >> 7), -16, 16);

    if (g_knots < 350) {
        *((uint8 *)&g_playerPlaneFlags) &= ~PLAYERF_GEAR_UP;
    }

    if (g_groundAltitude == g_playerViewAlt) {
        g_setThrust = 0;
        g_rollInput = 0;
        g_playerPlaneFlags |= PLAYERF_BRAKES;
        g_pitchInput = 0;
    }
}

/* Steer to the waypoint at g_autopilotAltitude. */
static void flyAutopilot(void) {
    int16 headingErr, tmpVal;

    headingErr = (g_autopilotEngaged != 0) ? (int16)(((g_missionTick & 0xF) << 8) - 0x800)
                                           : 0;

    headingErr = (int16)(egClampValue((int16)(headingErr - g_ourHead + g_waypointBearing), -5120, 0x1400) * 2);

    g_rollInput = -clampRange((int16)(headingErr - g_ourRoll) >> 6, -24, 24);

    tmpVal = (int16)egClampValue(((g_autopilotAltitude - g_playerViewAlt) << 4) - g_rollPitchTrim, -5120, 0xC00);

    g_pitchInput = clampRange((int16)((tmpVal - g_ourPitch) >> 7), -8, 8);

    if (waypointIndex == 3) {
        flyLandingApproach();
    }
}

/* Shake the controls at speed near the ground, or with the gear down. */
static void applyTurbulence(void) {
    int16 turbulence;

    if (gameData->flightRealism != 0) {
        turbulence = (int16)(((int32)g_knots * (1000 - g_playerViewAlt)) >> 15);
    } else {
        turbulence = 0;
    }

    if (!(g_playerPlaneFlags & PLAYERF_GEAR_UP)) {
        turbulence += clampRange((int16)((g_knots - 200) >> 5), 0, 32);
    }

    if (turbulence > 0 && ((uint16)g_groundAltitude) < ((uint16)g_playerViewAlt)) {
        g_rollInput += randomRange(turbulence) - (turbulence >> 1);
        g_pitchInput = (int16)(g_pitchInput + ((randomRange(turbulence) - (turbulence >> 1)) >> 1));
    }
}

/* Below the hardest realism, pull the nose up when the aircraft gets too low. */
static void assistPullUp(void) {
    int16 tmpVal;

    if ((g_playerPlaneFlags & PLAYERF_GEAR_UP) && g_pitchInput <= 0 && ((uint16)g_stallSpeed) < ((uint16)g_velocity) && gameData->flightRealism < 2 && abs((int16)g_ourRoll) < 0x3000 && g_gunFiredFlag == 0) {
        tmpVal = (int16)(((((g_rollPitchTrim) - (g_ourPitch)) >> 2) - g_playerViewAlt + 300) >> 2);
        if (tmpVal > 0) {
            g_pitchInput = clampRange(tmpVal, 0, 32);
        }
    }
}

/* After ejecting: tumble the empty aircraft and move the pilot's seat. */
static void updateEjection(void) {
    int16 idx;

    g_rollInput = 0x40;

    g_pitchInput = (abs((int16)g_ourRoll) > 0x4000) ? 0x10 : -8; // pitch_input_modifier

    // g_ejectState++;
    g_crashCamZ += clampRange(
        (int16)(-(++g_ejectState - 0x20)),
        (int16)((int16)0xFF00 / g_frameRateScaling),
        (int16)(0x80 / g_frameRateScaling));
    // g_crashCamZ += stall_decay_effect;

    if (g_crashCamZ < 0) {
        g_crashCamZ = 0;
        if ((g_missionTick & 7) == 0) {
            finalizeMission(0);
        }
    }

    if (g_playerViewAlt == 0 && g_smokeSourceIdx == -1) {
        g_smokeSourceIdx = 0;
        g_mapTargets[0].mapX = g_playerMapX;
        g_mapTargets[0].mapY = g_playerMapY;
        g_hitMapX = g_playerMapX;
        g_hitMapY = g_playerMapY;
        g_hitAlt = 0;
        g_hitEffectTimer = -8;
        makeSound(SOUND_EXPLOSION, 2);
        g_velocity =
            g_setThrust = 0;
    }

    if ((g_ejectState & 0xFFFC) == 0x10 && (frameTick & 3) == 1) {
        g_smokeSourceIdx = -1;

        idx = ((uint16)frameTick / 2) & 7;

        g_particles[idx].posX = g_playerMapX;
        g_particles[idx].posY = g_playerMapY;
        g_particles[idx].alt = g_playerViewAlt;

        g_particles[idx].spin = (int16)(randomRange(0x20) << 11);

        g_smokeParticleSlot = idx;
        g_hitMapX = g_playerMapX;
        g_hitMapY = g_playerMapY;
        g_hitAlt = g_playerViewAlt;
        g_hitEffectTimer = -8;
        makeSound(SOUND_BIG_EXPLOSION, 2);

        g_ourPitch = -0x4000;
        g_orientationDirty = 1;
    }
}

/* Limit the thrust by battle damage, spool the engine and burn fuel. */
static void updateEngine(void) {
    if (g_gunHits != 0) {
        if (g_setThrust > -((g_gunHits * 4) - 0x90)) {
            g_setThrust = (int16)(-((g_gunHits * 4) - 0x90));
            if (g_setThrust < 0)
                g_setThrust = 0;
            UpdateThrottleState();
        }
    }

    g_thrust = (int16)(g_thrust + (((g_setThrust - g_thrust) / 4) / g_frameRateScaling));
    if (g_setThrust > g_thrust) g_thrust++;
    if (g_setThrust < g_thrust) g_thrust = g_setThrust;

    if ((((uint16)frameTick) % ((uint16)(g_frameRateScaling << 1))) == 0 && g_setThrust != 0 && g_autopilotEngaged == 0) {
        g_fuelRemaining = (int16)(g_fuelRemaining - (((g_setThrust * g_setThrust) / 750) + 2));
        drawFuelGauge();
    }

    if (g_fuelRemaining <= 0) {
        g_thrust = 0;
        g_fuelRemaining = 0;
    }
}

/* G load from bank and pull, limited to 8 G, and its HUD readout. */
static void updateGees(void) {
    g_gees = g_rollGeeTable[(abs((int16)g_ourRoll) >> 8) & 0x7f];
    if (((uint16)g_groundAltitude) < ((uint16)g_playerViewAlt)) {
        g_gees += g_pitchInput / 2;
    }

    if (g_gees > 0x80) {
        g_gees = 0x80;
        g_pitchInput = clampRange(0x80 - g_rollGeeTable[(abs((int16)g_ourRoll) >> 8) & 0x7f], 0, g_pitchInput);
    }

    strcpy(g_geeStringBuf, itoa(g_gees / 16, strBuf, 10));
    strcat(g_geeStringBuf, ".");

    strcat(g_geeStringBuf, itoa((abs(g_gees) & 0xF) >> 1, strBuf, 10));
    strcat(g_geeStringBuf, "G");
}

/* Speed from thrust, climb, altitude, fuel weight and drag, with the stall speed
 * and the nose-up trim that go with it. */
static void updateAirspeed(void) {
    int16 targetVel, speedCalc;

    speedCalc = (int16)(((int32)(g_thrust - sinMul(g_ourPitch, 80)) * 800L) / 100L);

    g_cornerSpeed = 100;
    speedCalc = (int16)(((((uint16)g_playerViewAlt >> 7) + 0x0400) * (int32)(speedCalc & speedCalc)) >> 10); // speedCalc & speedCalc folds to a plain load but ranks the operand "heavy", so the shift-expr is evaluated/pushed first like the ref

    g_cornerSpeed = (int16)(((int32)100 * (uint32)((g_altitude >> 6) + 0x0400)) >> 10);

    speedCalc = (int16)(((int32)speedCalc) * ((int32)(-((g_fuelRemaining >> 9) - 100))) / (int32)90);

    speedCalc = (int16)((((int32)speedCalc) * ((int32)(128 - g_gees))) >> 7);

    g_cornerSpeed = (int16)(((int32)isqrt((int16)(g_gees * 4)) * (int32)g_cornerSpeed) >> 3);
    g_cornerSpeed = (int16)abs(g_cornerSpeed);

    if (!(*((uint8 *)&g_playerPlaneFlags) & PLAYERF_GEAR_UP)) {
        speedCalc = (int16)(speedCalc - (speedCalc >> 3));
    }

    g_stallSpeed = g_cornerSpeed * 27;
    targetVel = clampRange(speedCalc, 0, 899) * 27;

    g_velocity += ((((int32)targetVel - g_velocity) / 16) / (int32)g_frameRateScaling);

    g_liftForce = (int16)(((int32)g_stallSpeed * 3072) / (abs(g_velocity) + 1));
    if ((uint16)g_liftForce > 0x2000) g_liftForce = 0x2000;

    g_rollPitchTrim = cosMul(g_ourRoll, g_liftForce - 0x300);

    if (*((uint8 *)&g_playerPlaneFlags) & PLAYERF_BRAKES) {
        if (g_groundAltitude == g_playerViewAlt) {
            g_velocity -= (-((gameData->flightRealism * 8) - 32) * 27) / g_frameRateScaling;
            if (g_groundAltitude != 0 && (uint16)g_velocity < 0x1B0) {
                g_velocity = 0;
            }
        } else {
            g_velocity -= ((uint16)g_velocity >> 4) / g_frameRateScaling;
        }
    }

    if ((uint16)g_velocity > 0xAFC8) g_velocity = 0;
}

/* Rotate the aircraft by the roll and pitch input and the turn from banking. */
static void applyControls(void) {
    int16 yaw, yawAngle;
    int16 pitchAngle, rollAngle;

    yaw = (int16)((((int32)sinMul(g_ourRoll, (int16)(g_gees << 4))) << 7) / ((int32)((int16)((uint16)g_velocity >> 9) + 0x20)));

    yaw = cosMul(g_ourPitch, yaw);

    if (g_groundAltitude == g_playerViewAlt) {
        yaw = (int16)((g_rollInput * -1) << 6);
        g_rollInput = 0;
        if (g_knots < g_cornerSpeed) {
            g_pitchInput = 0;
        }
    }

    if (g_autoCrashDive != 0) {
        g_pitchInput = -0x400 - g_ourPitch;
        g_velocity = 0;
        g_setThrust = 0;
    }

    rollAngle = (int16)((((int32)g_rollInput) << 7) / ((int32)g_frameRateScaling));
    if (rollAngle != 0) {
        g_rollMatrix[0] = g_rollMatrix[4] = cosine(rollAngle);
        g_rollMatrix[1] = sine(rollAngle);
        g_rollMatrix[3] = (int16)(-g_rollMatrix[1]);
        applyRotationDelta(g_orientMatrix, g_rollMatrix);
    }

    pitchAngle = (int16)((int16)((int32)g_pitchInput << 7) / g_frameRateScaling);
    if (pitchAngle != 0) {
        g_pitchMatrix[4] = g_pitchMatrix[8] = cosine(pitchAngle);
        g_pitchMatrix[7] = sine(pitchAngle);
        g_pitchMatrix[5] = (int16)(-g_pitchMatrix[7]);
        applyRotationDelta(g_orientMatrix, g_pitchMatrix);
    }

    yawAngle = (int16)(yaw / g_frameRateScaling);
    if (yawAngle != 0) {
        g_yawMatrix[0] = g_yawMatrix[8] = cosine(yawAngle);
        g_yawMatrix[2] = sine(yawAngle);
        g_yawMatrix[6] = (int16)(-g_yawMatrix[2]);
        applyRotationDelta(g_yawMatrix, g_orientMatrix);
    }

    computeAttitudeAngles();
}

/* Drop the nose while flying below the stall speed. */
static void applyStall(void) {
    if ((uint16)g_stallSpeed > (uint16)g_velocity && (uint16)g_groundAltitude < (uint16)g_playerViewAlt) {
        g_ourPitch = (int16)(g_ourPitch - (((uint16)g_stallSpeed - (uint16)g_velocity) >> ((gameData->flightRealism == 2 || g_gunHits > 8) ? 1 : 2)));
        g_orientationDirty = 1;
        if (g_ourPitch < 0 || (uint16)g_playerViewAlt < 200) {
            makeSound(SOUND_STALL, 1);
        }
    }
}

/* Keep the wings level and the nose up while on the ground. */
static void levelOnGround(void) {
    if (g_groundAltitude == g_playerViewAlt) {
        if (g_ourRoll != 0) {
            g_ourRoll = 0;
            g_orientationDirty = 1;
        }
        if (g_ourPitch < 0 || (g_ourPitch > 0 && g_knots < g_cornerSpeed)) {
            if (g_autoCrashDive == 0) {
                g_ourPitch = 0;
            }
            g_orientationDirty = 1;
        }
    }
}

/* Advance the position by one step. g_playerViewAlt is g_altitude compressed at height. */
static void moveAircraft(int16 horizVel) {
    g_climbRate = (int16)fixedMulQ14((((uint16)g_velocity) / 10), sine(g_ourPitch - g_rollPitchTrim));

    if (g_autoLandingActive == 0) {
        g_altitude += (g_climbRate / g_frameRateScaling);

        g_playerWorldX += fixedMulQ14(horizVel, sine(g_ourHead)) / 10 / g_frameRateScaling;

        g_playerWorldY += fixedMulQ14(horizVel, cosine(g_ourHead)) / 10 / g_frameRateScaling;
    }

    if ((uint16)g_altitude > 0xf230 || (uint16)g_altitude < (uint16)g_groundAltitude) {
        g_altitude = g_groundAltitude;
    }
    if (g_altitude > 0xEA60) g_altitude = 0xEA60;

    if (g_altitude < 0x2000) {
        g_playerViewAlt = (int16)g_altitude;
    } else if (g_altitude < 0x4000) {
        g_playerViewAlt = (int16)(((g_altitude - 0x2000) >> 1) + 0x2000);
    } else {
        g_playerViewAlt = (int16)(((g_altitude - 0x4000) >> 2) + 0x3000);
    }
}

/* Contact with the ground: a hard, gear-up or banked landing is a crash. */
static void checkTouchdown(int16 prevAlt) {
    if (g_groundAltitude == g_playerViewAlt) {
        if (prevAlt > g_groundAltitude && g_inLandingCorridor != 0) {
            makeSound(SOUND_TOUCHDOWN, 2);
            // temp_bx = g_landingBaseIndex << 4;

            if (((((g_mapTargets[g_landingBaseIndex].flags & TARGETF_CARRIER) ? 0x100 : 0x80) < ((int16)(-g_climbRate * g_difficulty) / 2))) ||
                ((gameData->flightRealism != 0 &&
                  (((g_playerPlaneFlags & PLAYERF_GEAR_UP) != 0) ||
                   (((int16)abs(g_ourRoll)) > (int16)((0x30 / (g_difficulty + 1)) << 8)))))) {
                makeSound(SOUND_BIG_EXPLOSION, 2);
                waitFrameSync(60);
                finalizeMission(5);
            }
        }
        g_climbRate = 0;
    }
}

/* Keep the last 16 steps for the delayed cameras and the seeker. */
static void recordViewSnapshot(void) {
    int16 idx;

    idx = frameTick & 0xF;
    g_viewSnapshotRing[idx].heading = g_ourHead;
    g_viewSnapshotRing[idx].pitch = g_ourPitch;
    g_viewSnapshotRing[idx].roll = g_ourRoll;
    *(int32 *)&g_viewSnapshotRing[idx].worldX = g_playerWorldX;
    *(int32 *)&g_viewSnapshotRing[idx].worldY = g_playerWorldY;
    g_viewSnapshotRing[idx].alt = g_playerViewAlt;
}

/* Offset the air-to-air seeker by how far the aircraft turned during the missile's
 * flight time to the locked target. */
static void updateAamSeeker(void) {
    int16 idx, headingErr, tmpVal;

    if (g_airTargetLock >= 0) {
        idx = clampRange((int16)((rangeApprox(g_playerMapX - g_simObjects[g_airTargetLock].posX, g_playerMapY - g_simObjects[g_airTargetLock].posY) * g_frameRateScaling) >> 8), 0, 12);

    } else {
        idx = g_frameRateScaling - 1;
    }

    idx = (frameTick - idx) & 0xF;

    headingErr = g_ourHead - g_viewSnapshotRing[idx].heading;
    tmpVal = g_ourPitch - g_viewSnapshotRing[idx].pitch;

    g_aamSeekerX = cosMul(g_ourRoll, (int16)((-headingErr) >> 2)) + sinMul(g_ourRoll, (tmpVal >> 2));

    g_aamSeekerY = sinMul(g_ourRoll, (headingErr >> 2)) + cosMul(g_ourRoll, (tmpVal >> 1));
}

void stepFlightModel(void) {
    int16 prevAlt, horizVel;

    if (g_initPhase == 0) {
        initFlightState();
    }

    handleFlightKeys();

    if (g_joyCalibTimer != 0) {
        g_joyCalibTimer--;
    }

    if (g_setThrust != 0 && g_thrust == 0) {
        makeSound(SOUND_ENGINE_START, 2);
    }

    readStickInput();
    updateGearAndBrakes();

    if (g_rollInput != 0 || g_pitchInput != 0) {
        g_autopilotAltitude = 0;
    }

    if (g_autopilotAltitude != 0) {
        flyAutopilot();
    }
    applyTurbulence();
    assistPullUp();

    if (g_ejectState != 0) {
        updateEjection();
    }

    updateEngine();
    updateGees();
    updateAirspeed();

    horizVel = cosMul(g_ourPitch, (int16)g_velocity);
    g_knots = (uint16)g_velocity / 27;

    audio_setEnginePitch(g_knots, g_thrust);

    applyControls();
    applyStall();
    levelOnGround();

    g_autoCrashDive = 0;

    g_highGeeFlag[0] = ((abs(g_ourPitch)) - (abs((int16)g_ourRoll) / 2) > 0x1000) ? 1 : 0;

    if (g_orientationDirty) {
        rebuildOrientation();
    }

    prevAlt = (int16)g_altitude;
    moveAircraft(horizVel);
    checkTouchdown(prevAlt);
    recordViewSnapshot();

    if (g_currentWeaponType == WEAPONTYPE_AIR_TO_AIR) {
        updateAamSeeker();
    }
}

void applyRotationDelta(const int16 *matA, const int16 *matB) {
    g_rotationCounter++;
    if (!(*(char *)&g_rotationCounter & 7)) {
        g_orientationDirty = 1;
    }
    multiplyMatrix3x3Far(matA, matB, g_matrixScratch);
    memcpy(g_orientMatrix, g_matrixScratch, 18);
}

/* Q15 length of the 2D vector (x, y). */
static int q15Length(int x, int y) {
    uint32 square = (uint32)(x * x) + (uint32)(y * y);
    uint32 root = 0, bit;
    for (bit = 0x8000; bit != 0; bit >>= 1) {
        if ((root + bit) * (root + bit) <= square) root += bit;
    }
    return root > 0x7fff ? 0x7fff : (int)root;
}

/* Full-circle angle whose sine and cosine are sinTerm/length and cosTerm/length.
 * Diverges from the original where it returned the opposite direction: a cosine
 * of exactly 0 with a negative sine (due west, or rolled -90deg), and a ratio of
 * exactly 1.0, whose Q15 word 0x8000 reads as negative. */
static int16 angleFromSinCos(int sinTerm, int cosTerm, int length, int useSine) {
    int angle;
    uint16 ratio = signedRatio16((int16)abs(useSine ? sinTerm : cosTerm), (int16)length);
    if (ratio > 0x7fff) ratio = 0x7fff;
    angle = useSine ? valueToAngle(ratio) : complementAngle(ratio);
    if (cosTerm < 0) angle = 0x8000 - angle;
    if (sinTerm < 0) angle = -angle;
    return (int16)angle;
}

void computeAttitudeAngles(void) {
    enum { Q15_SIN_45 = 0x5a81 };
    const int16 *m = g_orientMatrix;

    if (abs(m[5]) < Q15_SIN_45) {
        int cosPitch;
        g_ourPitch = (int16)valueToAngle(-m[5]);
        cosPitch = cosine(g_ourPitch);
        g_ourHead = angleFromSinCos(m[2], m[8], cosPitch, abs(m[2]) < Q15_SIN_45);
        g_ourRoll = angleFromSinCos(m[3], m[4], cosPitch, abs(m[3]) < Q15_SIN_45);
    } else {
        /* Diverges from the original, which divided by a near-zero cosPitch here
         * and lost or mirrored the attitude around the vertical. The horizontal
         * part of the nose vector still resolves small tilts, and the roll is
         * read relative to the chosen heading, so an imprecise heading cancels
         * out. Exactly vertical, any heading is valid: keep the current one. */
        int length = q15Length(m[2], m[8]);
        int sinHead, cosHead, sinRoll, cosRoll;
        g_ourPitch = (int16)complementAngle(length);
        if (m[5] > 0) g_ourPitch = (int16)(-g_ourPitch);
        if (length != 0) {
            g_ourHead = angleFromSinCos(m[2], m[8], length, abs(m[2]) < abs(m[8]));
        }
        sinHead = sine(g_ourHead);
        cosHead = cosine(g_ourHead);
        sinRoll = (sinHead * m[7] - cosHead * m[1]) / 0x8000;
        cosRoll = (cosHead * m[0] - sinHead * m[6]) / 0x8000;
        length = q15Length(sinRoll, cosRoll);
        g_ourRoll = length == 0 ? 0 : angleFromSinCos(sinRoll, cosRoll, length, abs(sinRoll) < abs(cosRoll));
    }
    if (g_ourPitch > 0x38e3 && g_ourPitch < 0x4001) {
        g_orientationDirty = 1;
    }
    if (g_ourPitch < (int16)0xc71d && g_ourPitch > (int16)0xbfff) {
        g_orientationDirty = 1;
    }
    if (g_rollWasNonzero != 0 && g_ourRoll == 0) {
        g_orientationDirty = 1;
    }
}

void rebuildOrientation() {
    buildRotationMatrixFar(g_orientMatrix, g_ourHead, g_ourPitch, g_ourRoll);
    g_orientationDirty = 0;
    g_rotationCounter = 0;
}

uint16 signedRatio16(int16 numerator, int16 denominator) { /* Original: IntDiv(A,B). Divide two signed 15-bit fractions. */
    /* Plain char is unsigned on Android ARM; sign factors must preserve -1. */
    int numeratorSign = 1;
    int denominatorSign = 1;
    int32 absNumerator;
    int32 absDenominator;

    /* Divide two signed 15-bit fractions, then restore the combined sign. */
    if (numerator < 0) numeratorSign = -1;
    if (denominator < 0) denominatorSign = -1;
    absNumerator = (int32)(numerator < 0 ? -numerator : numerator);
    absDenominator = (int32)(denominator < 0 ? -denominator : denominator);
    /* Original callers consume the 16-bit quotient word, including wraparound
     * after applying the sign. Keep the DOS word pattern instead of returning a
     * host-width signed arithmetic result. */
    return (uint16)((uint16)((((uint32)(uint16)absNumerator) << 16) / (uint32)absDenominator >> 1) *
                    (int)numeratorSign * (int)denominatorSign);
done:;
}

#define ASIN_TABLE_SHIFT 9
#define WORD_DEGREE_STEP 256

int valueToAngle(int value) { /* Original: Iasin(A). Return 16-bit word-degree arcsin by table interpolation. */
    int angle = 0, magnitude, tableIndex, tableSpan;

    if (value == (int)0x8000) return (int)0xc000;
    magnitude = abs(value);
    tableIndex = (magnitude >> ASIN_TABLE_SHIFT) + 1;
    for (; tableIndex >= 0; tableIndex--) {
        if (g_angleLut[tableIndex] <= magnitude) {
            tableSpan = g_angleLut[tableIndex + 1] - g_angleLut[tableIndex];
            angle = (int)((long)(magnitude - g_angleLut[tableIndex]) * WORD_DEGREE_STEP / (long)tableSpan) + tableIndex * WORD_DEGREE_STEP;
            break;
        }
    }
    if (value < 0) {
        angle = -angle;
    }
    return angle;
}

int complementAngle(int value) { /* Original: Iacos(A). Return 16-bit word-degree arccos as quarter-turn minus arcsin. */
    enum { WORD_DEGREES_QUARTER_TURN = 0x4000 };
    return WORD_DEGREES_QUARTER_TURN - valueToAngle(value);
}

int16 isqrt(int16 value) { /* Original: Sqrt(N). Return integer square root using Newton iteration. */
    int16 quotient, guess;
    /* Integer square root using Newton iteration seeded from value >> 2. */
    value = (int16)abs16Compat(value);
    if (value < 4) {
        return 1;
    }
    guess = value >> 2;
    do {
        quotient = (int16)(value / guess);
        guess = (int16)((guess + quotient) >> 1);
    } while (abs16Compat(guess - quotient) > 1);
    return guess;
}

/* Q12 shortest-arc tween that snaps across the 0x8000 gimbal flip (see lerpAngle
 * in egsys.c) rather than sweeping the view 180deg for one frame. */
static int lerpViewAngle(int a0, int a1, int alpha) {
    int16 d = (int16)(a1 - a0);
    if (d >= 0x4000 || d <= -0x4000)
        return a1;
    return a0 + ((d * alpha) >> 12);
}

/* A gimbal flip rewrites the whole head/pitch/roll triple (see lerpPose in
 * egsys.c): if any component snaps, take the full new pose instead of mixing a
 * snapped component with still-tweening ones. */
static int poseSnapsQ12(const struct ViewSnapshot *s0, const struct ViewSnapshot *s1) {
    int16 dh = (int16)(s1->heading - s0->heading);
    int16 dp = (int16)(s1->pitch - s0->pitch);
    int16 dr = (int16)(s1->roll - s0->roll);
    return dh >= 0x4000 || dh <= -0x4000 || dp >= 0x4000 || dp <= -0x4000 ||
           dr >= 0x4000 || dr <= -0x4000;
}

/* split a Q8 fixed-point eye coordinate into the integer part + [0,255] frac */
static int32 eyeFromQ8(long q8, int16 *frac) {
    *frac = (int16)(q8 & 0xff);
    return (int32)(q8 >> 8);
}

void computeTrackingCameraAngles(int32 targetX, int32 targetY, int16 targetAlt,
                                 int32 viewX, int32 viewY, int16 viewAlt,
                                 int16 *heading, int16 *pitch) {
    enum { WORLD_Y_EXTENT = 0x100000 };
    int32 dx = targetX - viewX;
    /* Target Y is a world coordinate, while viewY is the renderer's inverted
     * coordinate. Convert them to the same space before taking the delta. */
    int32 dy = targetY - (WORLD_Y_EXTENT - viewY);
    int32 range = rangeApprox32(dx, dy);

    /* Fine world deltas exceed int16 on normal maps. computeBearing32 scales
     * both components equally, preserving the angle without truncation. */
    *heading = computeBearing32(dx, -dy);
    *pitch = (int16)(-computeBearing32((int32)targetAlt - viewAlt, range));
}

int16 followCameraHeading(int16 current, int16 target, int maxStep) {
    int delta = (int16)(target - current);
    if (delta > maxStep) delta = maxStep;
    if (delta < -maxStep) delta = -maxStep;
    return (int16)(current + delta);
}

int16 nearestSideHeading(int16 current, int16 aircraftHeading) {
    int16 side = (int16)(aircraftHeading - 0x4000);
    if (abs((int16)(side - current)) > 0x4000) side = (int16)(side + 0x8000);
    return side;
}

int sideCameraTurnLimit(int maxStep, int16 pitch) {
    enum { FULL_TURN_PITCH = 0x2000, HOLD_PITCH = 0x2aab };
    int steepness = abs(pitch);
    if (steepness <= FULL_TURN_PITCH) return maxStep;
    if (steepness >= HOLD_PITCH) return 0;
    return maxStep * (HOLD_PITCH - steepness) / (HOLD_PITCH - FULL_TURN_PITCH);
}

/* Heading for the chase and side views. The aircraft heading reverses when the
 * nose passes vertical in a loop; following it directly, as the original did,
 * throws the camera to the opposite side of the aircraft. The side view keeps
 * the side it is on, and holds still near vertical, where the heading spins
 * without the aircraft turning. The chase view swings round. Entering a view
 * snaps. */
static ViewMode s_externalCamMode = VIEW_COCKPIT; /* view the followed heading belongs to */

static int16 externalCameraHeading(void) {
    enum { TURN_PER_SECOND = 0x8000, MAX_FRAME_MS = 100 }; /* 180deg/s, above any flown turn rate */
    static int16 heading;
    static uint64 lastNs;
    uint64 nowNs = timerNowNs();
    uint64 frameNs = nowNs - lastNs;
    int side = g_viewMode == VIEW_EXT_SIDE;
    int turn;

    lastNs = nowNs;
    if (g_viewMode != s_externalCamMode) {
        s_externalCamMode = g_viewMode;
        heading = side ? (int16)(g_ourHead - 0x4000) : g_ourHead;
    } else {
        if (frameNs > MAX_FRAME_MS * 1000000ULL) frameNs = MAX_FRAME_MS * 1000000ULL;
        turn = (int)(frameNs * TURN_PER_SECOND / 1000000000ULL);
        heading = side ? followCameraHeading(heading, nearestSideHeading(heading, g_ourHead),
                                             sideCameraTurnLimit(turn, g_ourPitch))
                       : followCameraHeading(heading, g_ourHead, turn);
    }
    return heading;
}

/* Place the camera for the current view: eye, angles and rotation matrix. */
void computeCamera(void) {
    int16 camDist, savedCamDist, camOffset, tmp;

    g_camEyeX = g_viewTargetX = g_playerWorldX;
    g_camEyeY = g_playerWorldY;
    g_viewTargetY = 0x100000 - g_playerWorldY;
    g_camEyeZ = g_playerViewAlt + 0x18;
    g_camEyeFracX = g_camEyeFracY = g_camEyeFracZ = 0;
    g_viewTargetAlt = g_playerViewAlt;
    camDist = g_externalCamDist = clampRange(g_externalCamDist, 2, 8);
    if (g_viewMode != s_externalCamMode) s_externalCamMode = VIEW_COCKPIT;
    switch (g_viewMode) {
    case VIEW_COCKPIT:
    case VIEW_FORWARD:
        g_viewHeading = g_ourHead;
        g_viewPitch = g_ourPitch;
        g_viewRoll = g_ourRoll;
        break;
    case VIEW_REAR:
        g_viewHeading = (int16)(g_ourHead + 0x8000);
        g_viewPitch = (int16)(-g_ourPitch);
        g_viewRoll = (int16)(-g_ourRoll);
        break;
    case VIEW_RIGHT:
        g_viewHeading = g_ourHead + 0x4000;
        g_viewPitch = (int16)(-g_ourRoll);
        g_viewRoll = g_ourPitch;
        break;
    case VIEW_LEFT:
        g_viewHeading = g_ourHead - 0x4000;
        g_viewPitch = g_ourRoll;
        g_viewRoll = (int16)(-g_ourPitch);
        break;
    case VIEW_EXT_DYNAMIC: {
        /* The trailing replay camera reads a pose from the per-sim-step history
         * ring; interpolate between the two samples bracketing the delayed view
         * time (render alpha, Q12) so it tracks smoothly instead of stepping at
         * the sim rate. */
        int r1, a = g_renderAlphaQ12;
        struct ViewSnapshot *s0, *s1;
        tmp = (frameTick - ((g_frameRateScaling + 1) / 2) - 1) & 0xf;
        r1 = (tmp + 1) & 0xf;
        s0 = &g_viewSnapshotRing[tmp];
        s1 = &g_viewSnapshotRing[r1];
        if (poseSnapsQ12(s0, s1)) {
            g_viewHeading = s1->heading;
            g_viewPitch = s1->pitch;
            g_viewRoll = s1->roll;
        } else {
            g_viewHeading = (int16)lerpViewAngle(s0->heading, s1->heading, a);
            g_viewPitch = (int16)lerpViewAngle(s0->pitch, s1->pitch, a);
            g_viewRoll = (int16)lerpViewAngle(s0->roll, s1->roll, a);
        }
        g_camEyeX = s0->worldX + (int32)(((int64)(s1->worldX - s0->worldX) * a) >> 12);
        g_camEyeY = s0->worldY + (int32)(((int64)(s1->worldY - s0->worldY) * a) >> 12);
        g_camEyeZ = (int16)(s0->alt + (((int32)(s1->alt - s0->alt) * a) >> 12));
        break;
    }
    case VIEW_EXT_SIDE:
        g_viewHeading = externalCameraHeading();
        g_viewPitch = 0;
        g_viewRoll = 0;
        /* Q8 eye: a whole-fine-unit eye position lurches visibly at close cam
         * distance as the offset rotates with the (smoothly interpolated) heading. */
        g_camEyeX = eyeFromQ8(sinMulQ8(g_viewHeading + 0x8000, 0x18 << camDist) + ((long)g_playerWorldX << 8), &g_camEyeFracX);
        g_camEyeY = eyeFromQ8(cosMulQ8(g_viewHeading + 0x8000, 0x18 << camDist) + ((long)g_playerWorldY << 8), &g_camEyeFracY);
        break;
    case VIEW_EXT_UNUSED:
        g_viewHeading = (int16)0x8000;
        g_viewPitch = 0;
        g_viewRoll = 0;
        g_camEyeY = (0x18 << camDist) + g_playerWorldY;
        break;
    case VIEW_EXT_FOLLOW:
        g_viewHeading = externalCameraHeading();
        g_viewPitch = 0;
        g_viewRoll = 0;
        g_camEyeX = eyeFromQ8(sinMulQ8(g_viewHeading + 0x8000, 0x18 << camDist) + ((long)g_playerWorldX << 8), &g_camEyeFracX);
        g_camEyeY = eyeFromQ8(cosMulQ8(g_viewHeading + 0x8000, 0x18 << camDist) + ((long)g_playerWorldY << 8), &g_camEyeFracY);
        g_camEyeZ = (int16)((4 << camDist) + g_playerViewAlt);
        break;
    case VIEW_EXT_TARGET:
    case VIEW_MISSILE:
    case VIEW_TARGET:
        if (g_viewMode != VIEW_MISSILE) {
            if (g_currentWeaponType == WEAPONTYPE_AIR_TO_AIR) {
                // XXX: test byte ptr g_airTargetLock, 80h -> check which byte is tested, other byte ptr instructions in this routine
                if (!(g_airTargetLock & 0x80)) g_viewTargetObj = g_airTargetLock + VIEWOBJ_AIRCRAFT;
            } else {
                if (!(g_groundTargetLock & 0x80)) g_viewTargetObj = g_groundTargetLock + VIEWOBJ_TARGET;
            }
        } else {
            if (g_directorMode == 0) g_viewTargetObj = g_lastMissileSlot;
        }
        savedCamDist = camDist;
        if (!(g_viewTargetObj & VIEWOBJ_TARGET)) {
            if (!(g_viewTargetObj & VIEWOBJ_AIRCRAFT)) {
                if (g_projectiles[g_viewTargetObj].ttl != 0) {
                    /* Fine (sub-mapX-unit) interpolated position so the tracking
                     * camera doesn't lurch in 32-unit steps (the "earthquake"). */
                    g_viewTargetX = (uint32)g_projInterpX[g_viewTargetObj];
                    g_viewTargetY = (uint32)g_projInterpY[g_viewTargetObj];
                    g_viewTargetAlt = g_projectiles[g_viewTargetObj].alt;
                } else {
                    g_projectiles[g_viewTargetObj].heading = g_ourHead;
                    g_projectiles[g_viewTargetObj].pitch = g_ourPitch;
                    if (g_directorMode != 0) g_viewMode = VIEW_EXT_FOLLOW;
                }
                camDist = 5;
            } else {
                g_viewTargetX = g_simObjects[g_viewTargetObj & VIEWOBJ_AIRCRAFT_MASK].worldX;
                g_viewTargetY = g_simObjects[g_viewTargetObj & VIEWOBJ_AIRCRAFT_MASK].worldY;
                g_viewTargetAlt = g_simObjects[g_viewTargetObj & VIEWOBJ_AIRCRAFT_MASK].alt;
                camDist = 5;
            }
        } else {
            g_viewTargetX = (uint32)g_mapTargets[g_viewTargetObj & VIEWOBJ_TARGET_MASK].mapX << 5;
            g_viewTargetY = (uint32)g_mapTargets[g_viewTargetObj & VIEWOBJ_TARGET_MASK].mapY << 5;
            g_viewTargetAlt = g_mapTargets[g_viewTargetObj & VIEWOBJ_TARGET_MASK].flags & TARGETF_CARRIER ? 200 : 50;
            camDist = 7;
            if (g_autopilotEngaged != 0 && g_directorEventDeadline == -1) camDist = 6;
        }
        if (g_directorMode == 0) camDist = savedCamDist;
        computeTrackingCameraAngles((int32)g_viewTargetX, (int32)g_viewTargetY,
                                    g_viewTargetAlt, g_playerWorldX, g_playerWorldY, g_playerViewAlt,
                                    &g_viewHeading, &g_viewPitch);
        g_viewRoll = 0;
        camOffset = cosMul(g_viewPitch, (int16)(0x18 << camDist));
        if (g_viewTargetObj & 0x60 || g_directorMode != 0) {
            if (g_viewMode == VIEW_EXT_TARGET) {
                g_camEyeX = eyeFromQ8(sinMulQ8(g_viewHeading + 0x8000, camOffset) + ((long)g_playerWorldX << 8), &g_camEyeFracX);
                g_camEyeY = eyeFromQ8(cosMulQ8(g_viewHeading + 0x8000, camOffset) + ((long)g_playerWorldY << 8), &g_camEyeFracY);
                g_camEyeZ = (int16)eyeFromQ8(sinMulQ8(g_viewPitch, 0x18 << camDist) + ((long)((4 << camDist) + g_playerViewAlt) << 8), &g_camEyeFracZ);
                g_viewPitch = (int16)(-g_viewPitch);
            } else {
                g_camEyeX = eyeFromQ8(sinMulQ8(g_viewHeading, camOffset) + ((long)g_viewTargetX << 8), &g_camEyeFracX);
                g_camEyeY = eyeFromQ8(cosMulQ8(g_viewHeading, camOffset) + (((long)0x100000 - (long)g_viewTargetY) << 8), &g_camEyeFracY);
                g_camEyeZ = (int16)eyeFromQ8((((long)(4 << camDist) + g_viewTargetAlt) << 8) - sinMulQ8(g_viewPitch, 0x18 << camDist), &g_camEyeFracZ);
                if (g_viewTargetObj & 0x40 && g_mapTargets[g_viewTargetObj & 0x3f].flags & TARGETF_CARRIER && g_camEyeZ < 132) {
                    g_camEyeZ = 132;
                    g_camEyeFracZ = 0;
                }
                g_viewHeading = (int16)(g_viewHeading + 0x8000);
            }
        } else {
            g_viewHeading = g_projectiles[g_viewTargetObj].heading;
            g_viewPitch = g_projectiles[g_viewTargetObj].pitch - 0x400;
            camOffset = cosMul(g_viewPitch, (int16)(0x10 << camDist));
            g_camEyeX = eyeFromQ8(((long)g_viewTargetX << 8) - sinMulQ8(g_viewHeading, camOffset), &g_camEyeFracX);
            g_camEyeY = eyeFromQ8(((long)0x100000 << 8) - (cosMulQ8(g_viewHeading, camOffset) + ((long)g_viewTargetY << 8)), &g_camEyeFracY);
            g_camEyeZ = (int16)eyeFromQ8(((long)g_viewTargetAlt << 8) - sinMulQ8(g_viewPitch, 0x10 << camDist), &g_camEyeFracZ);
        }
        break;
    case VIEW_EJECT:
        g_viewPitch = (int16)0xf400;
        g_viewRoll = 0;
        g_camEyeX = (int32)g_crashCamX << 5;
        g_camEyeY = (0x8000 - (int32)g_crashCamY) << 5;
        g_camEyeZ = g_crashCamZ;
        break;
    default:
        break;
    }
    /* barrel roll */
    if (abs(g_viewPitch) > 0x4000 || g_viewPitch == INT16_MIN) {
        g_viewPitch = INT16_MIN - g_viewPitch;
        g_viewHeading += INT16_MIN;
        g_viewRoll = INT16_MIN - g_viewRoll;
    }
    /* Build the reticle/box rotation from the (interpolated) view angles every
     * render frame — the very g_viewHeading/Pitch/Roll render3DView projects the
     * world from — so the HUD boxes track the world smoothly as the player
     * maneuvers. The forward view (g_viewMode 0) formerly copied the sim-rate
     * g_orientMatrix here; g_orientMatrix is itself buildRotationMatrixFar of the
     * player angles (rebuildOrientation), so this is the same matrix when static,
     * but under the render/sim decouple the copy only updated the boxes at the sim
     * rate while the world turned every render frame. */
    buildRotationMatrixFar(g_camRotMatrix, g_viewHeading, g_viewPitch, g_viewRoll);
    if (g_camEyeZ < 0x10) {
        g_camEyeZ = 0x10;
        g_camEyeFracZ = 0;
    }
}

/* Switch the cockpit art and panels when the view changes. */
static void updateCockpitForView(void) {
    int16 wasVisible;

    wasVisible = g_hudVisible;
    g_hudVisible = (g_viewMode & VIEWF_NO_COCKPIT) == 0;
    if (wasVisible != g_hudVisible) {
        gfx_waitRetrace();
        if (g_hudVisible != 0) {
            gfx_nop23();
            gfx_restoreFromImage(g_eg2dBacking, *g_pageFront, 0, 97, 0, 97, 320, 103);
            UpdateThrottleState();
            drawWeaponAmmo();
            drawWeaponSelectMarker(missileSpecIndex);
            if (g_mapMode == MAPMODE_MAP) {
                redrawTacMap(g_playerMapX, g_playerMapY);
            }
            g_groundTargetLock = g_airTargetLock = (int16)0xffff;
            fillPanelBox(3, 3);
            g_lockedTargetKilled = 0;
        } else {
            gfx_captureToImage(g_eg2dBacking, *g_pageFront, 0, 97, 0, 97, 320, 103);
        }
    }
    if (g_viewMode != g_lastViewKey) {
        if (g_viewMode == VIEW_LEFT || g_viewMode == VIEW_RIGHT || g_viewMode == VIEW_REAR) {
            gfx_waitRetrace();
            if (gfx_getModecode() == GFX_MODE_VGA) {
                openBlitClosePic(g_viewMode == VIEW_LEFT ? "256Left.Pic" : g_viewMode == VIEW_RIGHT ? "256Right.Pic"
                                                                                     : "256Rear.Pic",
                                 *g_pageFront);
            } else {
                openBlitClosePic(g_viewMode == VIEW_LEFT ? "Left.Pic" : g_viewMode == VIEW_RIGHT ? "Right.Pic"
                                                                                  : "Rear.Pic",
                                 *g_pageFront);
            }
            g_pageFront[8] = 96;
        } else {
            g_pageFront[8] = g_hudVisible != 0 ? 96 : 199;
        }
        g_lastViewKey = g_viewMode;
    }
}

void renderFrame() {
    computeCamera();
    updateCockpitForView();

    g_horizonGroundColor = g_world3dData[47];
    *(uint8 *)(&g_skyColorIndex) = 3;
    if (g_detailLevel == DETAIL_LOW) {
        g_horizonGroundColor = 3;
        *(uint8 *)(&g_skyColorIndex) = 0x0b;
    }
    loadColorPalette(g_nightMode);
    *(uint8 *)(&g_posVisibleFlag) = 0;
    render3DView((int16)(-g_viewHeading), g_viewPitch, g_viewRoll, g_camEyeX, g_camEyeY, (int32)g_camEyeZ, 0, 0, 320, g_pageFront[8] + 1);
    g_extraScaleShift = 0;
    g_savedPosVisible = (char)g_posVisibleFlag;
    if (g_viewMode == VIEW_REAR) {
        // draw vertical stabilizers in rear view
        drawVectorShape(g_rearViewShape);
        gfx_setColor(0xf);
        g_lineX1 = 241;
        g_lineY1 = 21;
        g_lineX2 = 251;
        g_lineY2 = 94;
        drawClipLineGlobal();
        g_lineX1 = 83;
        g_lineY1 = 21;
        g_lineX2 = 73;
        g_lineY2 = 94;
        drawClipLineGlobal();
        gfx_nop23();
        // top of the helmet
        blitSprite(107, 48, 209, 0, 111, 47, 0);
        blitSprite(65, 95, 125, 54, 195, 2, 0);
    }
    g_hudBottomY = (g_activePanelMode == PANEL_TRACKCAM || g_mapMode == MAPMODE_RADAR || g_hudVisible == 0) ? 200 : 97;

    /* GL (native overlay) rebuilds the 2D every present, so the tac map — cached
     * into g_eg2dBacking for the software page — must be re-emitted into this frame's
     * native stream, crisp at window resolution. Runs inside the vector frame
     * (render3DView opened it above). It reloads colorLut to the map palette;
     * save/restore it so the HUD/gauges drawn after keep the flight palette
     * render3DView set. The software (retained page) path leaves the cached map alone. */
    if (r2d_vectorActive()) {
        uint8 savedLut[16];
        memcpy(savedLut, colorLut, 16);
        renderTacMapOverlay();
        memcpy(colorLut, savedLut, 16);
    }
}

void UpdateThrottleState(void) {
    if (g_hudVisible != 0) {
        setDrawColor(COLOR_BLACK);
        fillRectBoth(212, 127, 222, 175);
        setDrawColor(COLOR_LIGHTRED);
        fillRectBoth(212, -(g_setThrust / 3 - 175), 222, 175);
        if (100 < g_setThrust) {
            setDrawColor(COLOR_YELLOW);
            fillRectBoth(212, -(g_setThrust / 3 - 175), 222, 142);
        }
    }
}
void drawFuelGauge(void) {
    if (g_hudVisible == 0) {
        return;
    }
    setDrawColor(COLOR_BLACK);
    fillRectBoth(5, 109, 10, 152);
    setDrawColor(g_fuelRemaining > 2000 ? COLOR_GREEN : COLOR_YELLOW);
    fillRectBoth(5, -(g_fuelRemaining / 250 - 152), 10, 152);
}

void drawVectorShape(const int16 *shapeData) {
    while (*shapeData != -1) {
        int color = colorLut[*shapeData++];
        gfx_setColor(color);
        if (r2d_vectorActive()) {
            /* The shape draws inside the 3D viewport's show-through rect, so on GL a
             * span fill baked into the page would be composited away. Submit the
             * sub-shape's vertex ring as an immediate native-res filled polygon (its
             * slanted highlight edge is drawn separately via gfx_drawLine → native). */
            short ring[64 * 2];
            int nv = 0;
            while (*shapeData != -1 && nv < 64) {
                ring[nv * 2] = *shapeData++;
                ring[nv * 2 + 1] = *shapeData++;
                nv++;
            }
            /* The list repeats the first vertex to close the loop; GL_POLYGON closes
             * implicitly, so drop the trailing duplicate. */
            if (nv >= 2 && ring[0] == ring[(nv - 1) * 2] && ring[1] == ring[(nv - 1) * 2 + 1])
                nv--;
            /* Extend the bottom edge one pixel down so the GL fill closes the seam to
             * the body sprite below (the span fill covers it on software). */
            {
                int k, maxY = ring[1];
                for (k = 1; k < nv; k++)
                    if (ring[k * 2 + 1] > maxY) maxY = ring[k * 2 + 1];
                for (k = 0; k < nv; k++)
                    if (ring[k * 2 + 1] == maxY) ring[k * 2 + 1] = (short)(maxY + 1);
            }
            r2d_submitPoly(ring, nv, color, 0, 0, 320, 200);
        } else {
            resetScanlineSpans();
            shapeData += 2;
            while (*shapeData != -1) {
                g_lineX1 = shapeData[-2];
                g_lineY1 = shapeData[-1];
                g_lineX2 = *shapeData++;
                g_lineY2 = *shapeData++;
                clipAndRasterizeEdge();
            }
            flushSpanDirtyRect();
        }
        shapeData++;
    }
}

void waitForKeyPress(void) {
    int16 savedTiming;
    int key;

    audio_engineDroneOff();
    savedTiming = g_frameTimingAccum;
    /* The DOS version busy-polled BIOS kbhit(). The native blocking reader
     * pumps SDL/blackbox input and yields between polls, keeping pause from
     * consuming a CPU core while preserving Alt+P's wait-for-another-key rule. */
    do {
        key = egReadKey();
    } while (key == SCAN_ALT_P);
    updateEngineSound();
    g_frameTimingAccum = savedTiming;
}
