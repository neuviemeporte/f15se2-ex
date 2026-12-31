/* egflight.c - the flight model, the orientation of the player's aircraft, the camera of each view, and the gauges */
#include "eg3dview.h"
#include "shared/common.h"
#include "egcode.h"
#include "egdata.h"
#include "egflight.h"
#include "egframe.h"
#include "egkeys.h"
#include "egmath.h"
#include "egdraw.h"
#include "egtacmap.h"
#include "egthreat.h"
#include "egtypes.h"
#include "egscope.h"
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
void applyRotationDelta(const int16 *matA, const int16 *matB);
void computeAttitudeAngles(void);
void rebuildOrientation();
uint16 divideQ15(int16, int16);
int arcsine(int value);
int arccosine(int value);
void drawVectorShape(const int16 *shapeData);
void pauseUntilKey(void);

/* The thrust the engines give, follows throttle with a delay */
int16 jetThrottleSpeed;
/* The G load, in 1/16 G */
int totalAccelX16;
int16 stallSpeedScaled;
int16 trimAngleOfAttack;
int16 lookPitchAngle;
int stickRollDemand;
int32 lookTargetWorldX;
int32 lookTargetWorldY;
int16 lookTargetWorldZ;
int16 lookHeadingAngle;

/* rollGeeTable: g-load lookup indexed by (abs(roll) >> 8) & 0x7f. Lowest near
   wings-level, peaking past 90 degrees of bank where lift bleeds off. */
extern const uint8 rollGeeTable[128] = {
    16, 16, 16, 16, 16, 16, 17, 17, 17, 17, 17, 17, 17, 17, 18, 18,
    18, 18, 18, 18, 18, 19, 19, 20, 20, 21, 22, 22, 23, 24, 25, 25,
    26, 27, 27, 28, 29, 29, 30, 31, 31, 32, 34, 36, 37, 39, 41, 43,
    44, 46, 48, 52, 56, 60, 64, 72, 80, 96, 112, 128, 144, 160, 176, 192,
    208, 192, 176, 160, 144, 128, 112, 96, 80, 72, 64, 60, 56, 52, 48, 46,
    44, 43, 41, 39, 37, 36, 34, 32, 31, 31, 30, 29, 29, 28, 27, 27,
    26, 25, 25, 24, 23, 22, 22, 21, 20, 20, 19, 19, 18, 18, 18, 18,
    18, 18, 18, 17, 17, 17, 17, 17, 17, 17, 17, 16, 16, 16, 16, 16};

/* orientMatrix: current 3x3 orientation matrix (Q15 identity init). */
int16 orientMatrix[9] = {0x7FFF, 0, 0, 0, 0x7FFF, 0, 0, 0, 0x7FFF};

/* Per-axis delta rotation matrices rebuilt each frame from sin/cos of the
   heading/pitch/roll change and composited into orientMatrix by applyRotationDelta.
   yawMatrix = yaw (Y axis), pitchMatrix = pitch (X axis), rollMatrix = roll
   (Z axis); the fixed 0x7FFF entry is the unchanged on-axis component. */
int16 yawMatrix[9] = {0, 0, 0, 0, 0x7FFF, 0, 0, 0, 0};
int16 pitchMatrix[9] = {0x7FFF, 0, 0, 0, 0, 0, 0, 0, 0};
int16 rollMatrix[9] = {0, 0, 0, 0, 0, 0, 0, 0, 0x7FFF};

/* 3x3 rotation matrix scratch buffers (9 words): written by
 * multiplyMatrix3x3Far/buildRotationMatrixFar, read as [axis]/[3+axis]/[6+axis]. */
int16 matrixScratch[9];

int16 rotationCounter = 0;
char rollWasNonzero = 0;
/* orientationDirty: orientation-dirty flag. Set when heading/pitch/roll change so the
   next frame rebuilds the rotation matrix; cleared by rebuildOrientation(). */
char orientationDirty = 0;
int16 joyElevatorDemand;
/* throttle: throttle setting, which jetThrottleSpeed follows. */
int16 throttle = 0;

/* Put the aircraft on the ground, engine off, facing down the runway. */
static void initFlightState(void) {
    jetThrottleSpeed = 0;
    throttle = 0;
    airspeed = 0;
    altitude = 0;
    scaledAltitude = 0;
    ourRoll = 0;
    ourPitch = 0;

    if (gameVars->difficulty == DIFFICULTY_ROOKIE) {

        ourHeading = (int16)(((jetCoarsePosY - (waypoints[WAYPT_PRIMARY].mapY)) < 0x8000) ? BEARING_NORTH : BEARING_SOUTH);
    } else {
        ourHeading = (int16)((gameVars->theater == THEATER_DESERT_STORM)
                                 ? BEARING_NORTH
                                 : ((gameVars->theater & 1) ? BEARING_NORTH : BEARING_SOUTH));
    }

    if (targetObjectTable[targetData[0].baseIdx].flags & TARGETF_CARRIER) {
        ourHeading += 0x400;
    }

    rebuildOrientation();
    drawThrottleGauge();
    gameStartup = 1;
}

/* Read one key per step into lastKeyPress and act on the flight and system keys. */
static void handleFlightKeys(void) {
    lastKeyPress = 0;
    if (kbhit()) {
        lastKeyPress = (uint16)egReadKey();
        if (demoMode == 1) {
            directorMode = 0;
            demoMode = 0;
            curViewNo = VIEW_COCKPIT;
        }
    }

    while (kbhit()) {
        egReadKey(); // Flush keyboard buffer
    }

    // Main key dispatch logic
    switch ((uint16)lastKeyPress) {
    case SCAN_MINUS:
        throttle = clampRange(throttle - 10, 0, 100);
        drawThrottleGauge();
        break;
    case SCAN_EQUAL:
        throttle = clampRange((int16)(throttle + ((throttle < 10) ? 5 : 10)), 0, 100);
        drawThrottleGauge();
        ownAircraftFlags &= ~PLAYERF_BRAKES;
        break;
    case SCAN_A:
        throttle = THROTTLE_AFTERBURNER;
        drawThrottleGauge();
        ownAircraftFlags &= ~PLAYERF_BRAKES;
        break;
    case SCAN_SHIFT_EQUAL:
        throttle = 100;
        drawThrottleGauge();
        ownAircraftFlags &= ~PLAYERF_BRAKES;
        goto post_key_B_check;
    case SCAN_SHIFT_MINUS:
        throttle = 0;
        makeSound(SOUND_ENGINE_STOP, 0);
        drawThrottleGauge();
        break;
    case SCAN_B:
        ownAircraftFlags ^= PLAYERF_BRAKES;
    post_key_B_check:
        if (!(ownAircraftFlags & PLAYERF_BRAKES) && surfaceGroundHeight != 0 && throttle == 100) {
            airspeed = 50 * AIRSPEED_PER_KNOT;
            makeSound(SOUND_CATAPULT, 2);
        }
        break;
    case SCAN_ALT_Q:
        finalizeMission(OUTCOME_CRASHED);
        exitCode = 0;
        break;
    case SCAN_ALT_B:
        if (cockpitVisible != 0) {
            gfx_captureToImage(g_eg2dBacking, pageFront->page, 0, COCKPIT_TOP, 0, COCKPIT_TOP, SCREEN_WIDTH, COCKPIT_HEIGHT);
        }
        setDrawColor(COLOR_BLACK);
        fillRectBoth(0, 0, SCREEN_MAXX, SCREEN_MAXY);
        blitSprite(0, 0, 113, 55, 12, 7, 0);
        pauseUntilKey();
        if (cockpitVisible != 0) {
            gfx_restoreFromImage(g_eg2dBacking, pageFront->page, 0, COCKPIT_TOP, 0, COCKPIT_TOP, SCREEN_WIDTH, COCKPIT_HEIGHT);
            drawThrottleGauge();
        }
        break;
    case SCAN_ALT_P:
        pauseUntilKey();
        break;
    }
}

/* Turn the stick position into stickRollDemand and joyElevatorDemand. */
static void readStickInput(void) {
    if (inputDisabled != 0) {
        joyAxes[0] = 0;
        joyAxes[1] = 0;
    } else {
        if (input_preferGamepad()) {
            readCalibratedJoystick();
        } else {

            joyAxes[0] = (uint8)(((int16)((uint8)joyRawX - 0x80) * (kbdSensitivity + 1)) / 3) - 0x80;

            joyAxes[1] = (uint8)(((int16)((uint8)joyRawY - 0x80) * (kbdSensitivity + 1)) / 3) - 0x80;
        }
    }

    stickRollDemand = ((uint16)joyAxes[0] >> 4) - 8;
    if (stickRollDemand < 0) stickRollDemand++;

    joyElevatorDemand = ((uint16)joyAxes[1] >> 4) - 8;
    if (joyElevatorDemand < 0) joyElevatorDemand++;

    stickRollDemand = -((abs(stickRollDemand) + 2) * stickRollDemand) * 2;
    joyElevatorDemand *= 6;
    if (joyElevatorDemand < 0) {
        joyElevatorDemand /= 2;
    }

    if (surfaceGroundHeight == scaledAltitude && joyElevatorDemand < 0 && ourPitch <= 0) {
        joyElevatorDemand = 0;
    }
}

/* Raise a forgotten gear at speed, and brake when parked with the engine off. */
static void updateGearAndBrakes(void) {
    if (currentSpeedKnots > 350 && !(ownAircraftFlags & PLAYERF_GEAR_UP) && gearAutoRaiseArmed != 0) {
        gearAutoRaiseArmed = 0;
        ownAircraftFlags |= PLAYERF_GEAR_UP;
        showTopMessage("Landing gear raised");
        makeSound(SOUND_GEAR, 2);
    }

    if (surfaceGroundHeight == scaledAltitude && throttle == 0 && !(ownAircraftFlags & PLAYERF_BRAKES)) {
        ownAircraftFlags |= PLAYERF_BRAKES;
        showTopMessage("Brakes on");
    }
}

/* Landing base: line up with the runway, then control descent, throttle, brakes and gear. */
static void flyLandingApproach(void) {
    int16 climbDiff, baseIdx, wayDir, headingErr, landingSign, knotsLimit, wayX, wayY;

    landingSign = startYDirection;
    baseIdx = targetData[1].baseIdx;

    wayX = (int16)(targetObjectTable[baseIdx].mapX - jetCoarsePosX);
    wayY = (int16)(targetObjectTable[baseIdx].mapY - jetCoarsePosY);

    if (!(targetObjectTable[baseIdx].flags & TARGETF_CARRIER)) {
        landingSign = (int16)(-signOf(wayY));
    }

    wayY = (int16)(wayY + (((targetObjectTable[baseIdx].flags & TARGETF_CARRIER) ? 30 : 0x40) * landingSign));

    headingErr = (int16)abs((int16)ourHeading);
    if (landingSign == -1) {
        wayX = (int16)(-wayX);
        wayY = (int16)(-wayY);
        headingErr = (int16)abs((int16)(ourHeading - BEARING_SOUTH));
    }

    climbDiff = clampRange((int16)((abs(wayX) + abs(wayY)) * 2 + headingErr / 32), 50, 0x1000);
    if (climbDiff < 0x1000) {
        exitTimeAccel();
    }

    if (targetObjectTable[baseIdx].flags & TARGETF_CARRIER) {
        climbDiff += 100;
    }

    if (inLandingCorridor != 0 && abs(headingErr) < 0x200) {
        climbDiff = -20;
    }

    wayY = (int16)(targetObjectTable[baseIdx].mapY + (((targetObjectTable[baseIdx].flags & TARGETF_CARRIER) ? 28 : 56) * landingSign));

    wayY = (int16)(wayY + clampRange((int16)((abs(wayX) * 4) + (headingErr / 16)), 0, 0xC00) * landingSign);

    ownAircraftFlags &= ~PLAYERF_BRAKES;

    if (headingErr > 0x4000) {
        wayX = targetObjectTable[baseIdx].mapX;
        climbDiff = 0x1000;
    } else {
        wayX = (int16)(targetObjectTable[baseIdx].mapX + (landingSign * wayX * 2));
        if (throttle * 80 < currentSpeedKnots) {
            ownAircraftFlags |= PLAYERF_BRAKES;
        }
    }

    wayDir = computeBearing(wayX - jetCoarsePosX, jetCoarsePosY - wayY);
    knotsLimit = currentSpeedKnots / 16;

    headingErr = (int16)(clampValue((int16)(wayDir - ourHeading), (-knotsLimit) << 8, knotsLimit << 8) * 2);

    if (inLandingCorridor != 0) {
        headingErr = 0;
    }

    stickRollDemand = -clampRange((int16)(headingErr - ourRoll) >> 6, -32, 32);

    throttle = clampRange((int16)((abs(headingErr) / 256) + (climbDiff / 64)), 35, 80);
    drawThrottleGauge();

    climbDiff = (int16)clampValue(((climbDiff - scaledAltitude) >> 3) + (flightPathPitchOffset >> 7), -24, 24);

    joyElevatorDemand = clampRange(climbDiff - (ourPitch >> 7), -16, 16);

    if (currentSpeedKnots < 350) {
        ownAircraftFlags &= ~PLAYERF_GEAR_UP;
    }

    if (surfaceGroundHeight == scaledAltitude) {
        throttle = 0;
        stickRollDemand = 0;
        ownAircraftFlags |= PLAYERF_BRAKES;
        joyElevatorDemand = 0;
    }
}

/* Autopilot: steer to the waypoint and hold autopilotAltitude. */
static void flyAutopilot(void) {
    int16 climbDiff, headingErr;

    headingErr = (demoMode != 0) ? (int16)(((missionFrameTick & 0xF) << 8) - 0x800)
                                 : 0;

    headingErr = (int16)(clampValue((int16)(headingErr - ourHeading + navBearingAngle), -5120, 0x1400) * 2);

    stickRollDemand = -clampRange((int16)(headingErr - ourRoll) >> 6, -24, 24);

    climbDiff = (int16)clampValue(((autopilotAltitude - scaledAltitude) << 4) - flightPathPitchOffset, -5120, 0xC00);

    joyElevatorDemand = clampRange((int16)((climbDiff - ourPitch) >> 7), -8, 8);

    if (waypointIndex == WAYPT_BASE) {
        flyLandingApproach();
    }
}

/* Shake the controls at speed near the ground, or with the gear down. */
static void applyTurbulence(void) {
    int16 gust;

    if (gameVars->flightRealism != 0) {
        gust = (int16)(((int32)currentSpeedKnots * (1000 - scaledAltitude)) >> 15);
    } else {
        gust = 0;
    }

    if (!(ownAircraftFlags & PLAYERF_GEAR_UP)) {
        gust += clampRange((int16)((currentSpeedKnots - 200) >> 5), 0, 32);
    }

    if (gust > 0 && (uint16)surfaceGroundHeight < (uint16)scaledAltitude) {
        stickRollDemand += randomRange(gust) - (gust >> 1);
        joyElevatorDemand = (int16)(joyElevatorDemand + ((randomRange(gust) - (gust >> 1)) >> 1));
    }
}

/* Below the hardest flight realism, pull the nose up when too low. */
static void assistPullUp(void) {
    int16 climbDiff;

    if ((ownAircraftFlags & PLAYERF_GEAR_UP) && joyElevatorDemand <= 0 && (uint16)stallSpeedScaled < (uint16)airspeed && gameVars->flightRealism < 2 && abs(ourRoll) < 0x3000 && shotFiredFlag == 0) {
        climbDiff = (int16)((((flightPathPitchOffset - ourPitch) >> 2) - scaledAltitude + 300) >> 2);
        if (climbDiff > 0) {
            joyElevatorDemand = clampRange(climbDiff, 0, 32);
        }
    }
}

/* After ejecting, tumble the empty aircraft and move the pilot's seat. */
static void updateEjection(void) {
    int16 ringNo;

    stickRollDemand = 0x40;

    joyElevatorDemand = (abs(ourRoll) > 0x4000) ? 0x10 : -8;

    pilotViewZMap += clampRange(
        (int16)(0x20 - ++ejected),
        (int16)((int16)0xFF00 / framesPerSecond),
        (int16)(0x80 / framesPerSecond));

    if (pilotViewZMap < 0) {
        pilotViewZMap = 0;
        if ((missionFrameTick & 7) == 0) {
            finalizeMission(OUTCOME_SURVIVED);
        }
    }

    if (scaledAltitude == 0 && smokeSourceIdx == -1) {
        smokeSourceIdx = 0;
        targetObjectTable[0].mapX = jetCoarsePosX;
        targetObjectTable[0].mapY = jetCoarsePosY;
        recentBlastSiteXPos = jetCoarsePosX;
        recentBlastSiteYPos = jetCoarsePosY;
        recentBlastSiteZPos = 0;
        detonationAnimTimer = -8;
        makeSound(SOUND_EXPLOSION, 2);
        airspeed =
            throttle = 0;
    }

    if ((ejected & 0xFFFC) == 0x10 && (frameTick & 3) == 1) {
        smokeSourceIdx = -1;

        ringNo = ((uint16)frameTick / 2) & 7;

        particles[ringNo].mapX = jetCoarsePosX;
        particles[ringNo].mapY = jetCoarsePosY;
        particles[ringNo].alt = scaledAltitude;

        particles[ringNo].spin = (int16)(randomRange(0x20) << 11);

        smokeParticleSlot = ringNo;
        recentBlastSiteXPos = jetCoarsePosX;
        recentBlastSiteYPos = jetCoarsePosY;
        recentBlastSiteZPos = scaledAltitude;
        detonationAnimTimer = -8;
        makeSound(SOUND_BIG_EXPLOSION, 2);

        ourPitch = -0x4000;
        orientationDirty = 1;
    }
}

/* Battle damage limits the thrust. Spool the engine towards the throttle setting and burn fuel. */
static void updateEngine(void) {
    if (gunDamageTally != 0) {
        if (throttle > THROTTLE_AFTERBURNER - gunDamageTally * 4) {
            throttle = (int16)(THROTTLE_AFTERBURNER - gunDamageTally * 4);
            if (throttle < 0)
                throttle = 0;
            drawThrottleGauge();
        }
    }

    jetThrottleSpeed = (int16)(jetThrottleSpeed + (((throttle - jetThrottleSpeed) / 4) / framesPerSecond));
    if (throttle > jetThrottleSpeed) jetThrottleSpeed++;
    if (throttle < jetThrottleSpeed) jetThrottleSpeed = throttle;

    if ((((uint16)frameTick) % ((uint16)(framesPerSecond << 1))) == 0 && throttle != 0 && demoMode == 0) {
        fuelRemaining = (int16)(fuelRemaining - (((throttle * throttle) / 750) + 2));
        drawFuelGauge();
    }

    if (fuelRemaining <= 0) {
        jetThrottleSpeed = 0;
        fuelRemaining = 0;
    }
}

/* G load from bank and pull, limited to 8 G, and its HUD readout. */
static void updateGees(void) {
    totalAccelX16 = rollGeeTable[(abs(ourRoll) >> 8) & 0x7f];
    if ((uint16)surfaceGroundHeight < (uint16)scaledAltitude) {
        totalAccelX16 += joyElevatorDemand / 2;
    }

    if (totalAccelX16 > 0x80) {
        totalAccelX16 = 0x80;
        joyElevatorDemand = clampRange(0x80 - rollGeeTable[(abs(ourRoll) >> 8) & 0x7f], 0, joyElevatorDemand);
    }

    strcpy(geeLoadMsg, itoa(totalAccelX16 / 16, stringBuffer, 10));
    strcat(geeLoadMsg, ".");

    strcat(geeLoadMsg, itoa((abs(totalAccelX16) & 0xF) >> 1, stringBuffer, 10));
    strcat(geeLoadMsg, "G");
}

/* Speed from thrust, climb, altitude, fuel weight and drag, with the stall speed
 * and the nose-up trim that follow from it. */
static void updateAirspeed(void) {
    int16 thrustForce, goalVelocity;

    thrustForce = (int16)(((int32)(jetThrottleSpeed - sinMul(ourPitch, 80)) * 800L) / 100L);

    slowestLevelAirspeed = 100;
    thrustForce = (int16)(((((uint16)scaledAltitude >> 7) + 0x0400) * (int32)thrustForce) >> 10);

    slowestLevelAirspeed = (int16)(((int32)slowestLevelAirspeed * (uint32)((altitude >> 6) + 0x0400)) >> 10);

    thrustForce = (int16)(((int32)thrustForce) * ((int32)(100 - (fuelRemaining >> 9))) / (int32)90);

    thrustForce = (int16)((((int32)thrustForce) * ((int32)(128 - totalAccelX16))) >> 7);

    slowestLevelAirspeed = (int16)(((int32)isqrt((int16)(totalAccelX16 * 4)) * (int32)slowestLevelAirspeed) >> 3);
    slowestLevelAirspeed = (int16)abs(slowestLevelAirspeed);

    if (!(ownAircraftFlags & PLAYERF_GEAR_UP)) {
        thrustForce = (int16)(thrustForce - (thrustForce >> 3));
    }

    stallSpeedScaled = slowestLevelAirspeed * AIRSPEED_PER_KNOT;
    goalVelocity = clampRange(thrustForce, 0, 899) * AIRSPEED_PER_KNOT;

    airspeed += ((((int32)goalVelocity - airspeed) / 16) / (int32)framesPerSecond);

    trimAngleOfAttack = (int16)(((int32)stallSpeedScaled * 3072) / (abs(airspeed) + 1));
    if ((uint16)trimAngleOfAttack > 0x2000) trimAngleOfAttack = 0x2000;

    flightPathPitchOffset = cosMul(ourRoll, trimAngleOfAttack - 0x300);

    if (ownAircraftFlags & PLAYERF_BRAKES) {
        if (surfaceGroundHeight == scaledAltitude) {
            airspeed -= ((32 - gameVars->flightRealism * 8) * AIRSPEED_PER_KNOT) / framesPerSecond;
            if (surfaceGroundHeight != 0 && (uint16)airspeed < 16 * AIRSPEED_PER_KNOT) {
                airspeed = 0;
            }
        } else {
            airspeed -= ((uint16)airspeed >> 4) / framesPerSecond;
        }
    }

    if ((uint16)airspeed > 45000) airspeed = 0;
}

/* Rotate by the roll and pitch input, and by the turn that comes from banking. */
static void applyControls(void) {
    int16 turnAngle, yaw, pitchDelta, rollDelta;

    yaw = (int16)((((int32)sinMul(ourRoll, (int16)(totalAccelX16 << 4))) << 7) / ((int32)((int16)((uint16)airspeed >> 9) + 0x20)));

    yaw = cosMul(ourPitch, yaw);

    if (surfaceGroundHeight == scaledAltitude) {
        yaw = (int16)(-stickRollDemand << 6);
        stickRollDemand = 0;
        if (currentSpeedKnots < slowestLevelAirspeed) {
            joyElevatorDemand = 0;
        }
    }

    if (arrestingWireSnagged != 0) {
        joyElevatorDemand = -0x400 - ourPitch;
        airspeed = 0;
        throttle = 0;
    }

    rollDelta = (int16)((((int32)stickRollDemand) << 7) / ((int32)framesPerSecond));
    if (rollDelta != 0) {
        rollMatrix[0] = rollMatrix[4] = cosine(rollDelta);
        rollMatrix[1] = sine(rollDelta);
        rollMatrix[3] = (int16)(-rollMatrix[1]);
        applyRotationDelta(orientMatrix, rollMatrix);
    }

    pitchDelta = (int16)((int16)((int32)joyElevatorDemand << 7) / framesPerSecond);
    if (pitchDelta != 0) {
        pitchMatrix[4] = pitchMatrix[8] = cosine(pitchDelta);
        pitchMatrix[7] = sine(pitchDelta);
        pitchMatrix[5] = (int16)(-pitchMatrix[7]);
        applyRotationDelta(orientMatrix, pitchMatrix);
    }

    turnAngle = (int16)(yaw / framesPerSecond);
    if (turnAngle != 0) {
        yawMatrix[0] = yawMatrix[8] = cosine(turnAngle);
        yawMatrix[2] = sine(turnAngle);
        yawMatrix[6] = (int16)(-yawMatrix[2]);
        applyRotationDelta(yawMatrix, orientMatrix);
    }

    computeAttitudeAngles();
}

/* Drop the nose below stall speed. */
static void applyStall(void) {
    if ((uint16)stallSpeedScaled > (uint16)airspeed && (uint16)surfaceGroundHeight < (uint16)scaledAltitude) {
        ourPitch = (int16)(ourPitch - (((uint16)stallSpeedScaled - (uint16)airspeed) >> ((gameVars->flightRealism == 2 || gunDamageTally > 8) ? 1 : 2)));
        orientationDirty = 1;
        if (ourPitch < 0 || (uint16)scaledAltitude < 200) {
            makeSound(SOUND_STALL, 1);
        }
    }
}

/* On the ground, keep the wings level and the nose from dropping. */
static void levelOnGround(void) {
    if (surfaceGroundHeight == scaledAltitude) {
        if (ourRoll != 0) {
            ourRoll = 0;
            orientationDirty = 1;
        }
        if (ourPitch < 0 || (ourPitch > 0 && currentSpeedKnots < slowestLevelAirspeed)) {
            if (arrestingWireSnagged == 0) {
                ourPitch = 0;
            }
            orientationDirty = 1;
        }
    }
}

/* Move the aircraft. scaledAltitude is altitude compressed at height. */
static void moveAircraft(int16 horizVel) {
    climbRateY = (int16)fixedMulQ15Round((((uint16)airspeed) / 10), sine(ourPitch - flightPathPitchOffset));

    if (autoLandingActive == 0) {
        altitude += (climbRateY / framesPerSecond);

        playerJetFinePosX += fixedMulQ15Round(horizVel, sine(ourHeading)) / 10 / framesPerSecond;

        playerJetFinePosY += fixedMulQ15Round(horizVel, cosine(ourHeading)) / 10 / framesPerSecond;
    }

    if ((uint16)altitude > 62000 || (uint16)altitude < (uint16)surfaceGroundHeight) {
        altitude = surfaceGroundHeight;
    }
    if (altitude > 60000) altitude = 60000;

    if (altitude < 0x2000) {
        scaledAltitude = (int16)altitude;
    } else if (altitude < 0x4000) {
        scaledAltitude = (int16)(((altitude - 0x2000) >> 1) + 0x2000);
    } else {
        scaledAltitude = (int16)(((altitude - 0x4000) >> 2) + 0x3000);
    }
}

/* Touchdown: a hard, gear-up or banked landing is a crash. */
static void checkTouchdown(int16 oldAlt) {
    if (surfaceGroundHeight == scaledAltitude) {
        if (oldAlt > surfaceGroundHeight && inLandingCorridor != 0) {
            makeSound(SOUND_TOUCHDOWN, 2);
            if (((((targetObjectTable[landingBaseIndex].flags & TARGETF_CARRIER) ? MAX_SINK_RATE_CARRIER : MAX_SINK_RATE_RUNWAY) < ((int16)(-climbRateY * difficulty) / 2))) ||
                ((gameVars->flightRealism != 0 &&
                  (((ownAircraftFlags & PLAYERF_GEAR_UP) != 0) ||
                   (((int16)abs(ourRoll)) > (int16)((0x30 / (difficulty + 1)) << 8)))))) {
                makeSound(SOUND_BIG_EXPLOSION, 2);
                waitTimerTicks(60);
                finalizeMission(OUTCOME_CRASH_LANDING);
            }
        }
        climbRateY = 0;
    }
}

/* Keep the last 16 steps for the delayed cameras and the seeker circle. */
static void recordViewSnapshot(void) {
    int16 ringNo;

    ringNo = frameTick & 0xF;
    oldSnapshotsRing[ringNo].heading = ourHeading;
    oldSnapshotsRing[ringNo].pitch = ourPitch;
    oldSnapshotsRing[ringNo].roll = ourRoll;
    oldSnapshotsRing[ringNo].worldX = playerJetFinePosX;
    oldSnapshotsRing[ringNo].worldY = playerJetFinePosY;
    oldSnapshotsRing[ringNo].alt = scaledAltitude;
}

/* Offset the seeker circle by how far the aircraft turned during the missile's flight time. */
static void updateAamSeeker(void) {
    int16 climbDiff, headingErr, ringNo;

    if (airTargetLock >= 0) {
        ringNo = clampRange((int16)((rangeApprox(jetCoarsePosX - mapPlaneList[airTargetLock].mapX, jetCoarsePosY - mapPlaneList[airTargetLock].mapY) * framesPerSecond) >> 8), 0, 12);

    } else {
        ringNo = framesPerSecond - 1;
    }

    ringNo = (frameTick - ringNo) & 0xF;

    headingErr = ourHeading - oldSnapshotsRing[ringNo].heading;
    climbDiff = ourPitch - oldSnapshotsRing[ringNo].pitch;

    missileSeekerCirclePosX = cosMul(ourRoll, (int16)((-headingErr) >> 2)) + sinMul(ourRoll, (climbDiff >> 2));

    missileSeekerCirclePosY = sinMul(ourRoll, (headingErr >> 2)) + cosMul(ourRoll, (climbDiff >> 1));
}

void stepFlightModel(void) {
    int16 oldAlt, horizVel;

    if (gameStartup == 0) {
        initFlightState();
    }

    handleFlightKeys();

    if (throttle != 0 && jetThrottleSpeed == 0) {
        makeSound(SOUND_ENGINE_START, 2);
    }

    readStickInput();
    updateGearAndBrakes();

    if (stickRollDemand != 0 || joyElevatorDemand != 0) {
        autopilotAltitude = 0;
    }

    if (autopilotAltitude != 0) {
        flyAutopilot();
    }
    applyTurbulence();
    assistPullUp();

    if (ejected != 0) {
        updateEjection();
    }

    updateEngine();
    updateGees();
    updateAirspeed();

    horizVel = cosMul(ourPitch, (int16)airspeed);
    currentSpeedKnots = (uint16)airspeed / AIRSPEED_PER_KNOT;

    audio_setEnginePitch(currentSpeedKnots, jetThrottleSpeed);

    applyControls();
    applyStall();
    levelOnGround();

    arrestingWireSnagged = 0;

    pitchLadderVisible = ((abs(ourPitch)) - (abs(ourRoll) / 2) > 0x1000) ? 1 : 0;

    if (orientationDirty) {
        rebuildOrientation();
    }

    oldAlt = (int16)altitude;
    moveAircraft(horizVel);
    checkTouchdown(oldAlt);
    recordViewSnapshot();

    if (curCombatMode == WEAPONTYPE_AIR_TO_AIR) {
        updateAamSeeker();
    }
}

void applyRotationDelta(const int16 *matA, const int16 *matB) {
    rotationCounter++;
    if (!(rotationCounter & 7)) {
        orientationDirty = 1;
    }
    multiplyMatrix3x3Far(matA, matB, matrixScratch);
    memcpy(orientMatrix, matrixScratch, sizeof(matrixScratch));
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
    uint16 ratio = divideQ15((int16)abs(useSine ? sinTerm : cosTerm), (int16)length);
    if (ratio > 0x7fff) ratio = 0x7fff;
    angle = useSine ? arcsine(ratio) : arccosine(ratio);
    if (cosTerm < 0) angle = 0x8000 - angle;
    if (sinTerm < 0) angle = -angle;
    return (int16)angle;
}

void computeAttitudeAngles(void) {
    enum { Q15_SIN_45 = 0x5a81 };
    const int16 *m = orientMatrix;

    if (abs(m[5]) < Q15_SIN_45) {
        int cosPitch;
        ourPitch = (int16)arcsine(-m[5]);
        cosPitch = cosine(ourPitch);
        ourHeading = angleFromSinCos(m[2], m[8], cosPitch, abs(m[2]) < Q15_SIN_45);
        ourRoll = angleFromSinCos(m[3], m[4], cosPitch, abs(m[3]) < Q15_SIN_45);
    } else {
        /* Diverges from the original, which divided by a near-zero cosPitch here
         * and lost or mirrored the attitude around the vertical. The horizontal
         * part of the nose vector still resolves small tilts, and the roll is
         * read relative to the chosen heading, so an imprecise heading cancels
         * out. Exactly vertical, any heading is valid: keep the current one. */
        int length = q15Length(m[2], m[8]);
        int sinHead, cosHead, sinRoll, cosRoll;
        ourPitch = (int16)arccosine(length);
        if (m[5] > 0) ourPitch = (int16)(-ourPitch);
        if (length != 0) {
            ourHeading = angleFromSinCos(m[2], m[8], length, abs(m[2]) < abs(m[8]));
        }
        sinHead = sine(ourHeading);
        cosHead = cosine(ourHeading);
        sinRoll = (sinHead * m[7] - cosHead * m[1]) / 0x8000;
        cosRoll = (cosHead * m[0] - sinHead * m[6]) / 0x8000;
        length = q15Length(sinRoll, cosRoll);
        ourRoll = length == 0 ? 0 : angleFromSinCos(sinRoll, cosRoll, length, abs(sinRoll) < abs(cosRoll));
    }
    if (ourPitch > 0x38e3 && ourPitch < 0x4001) {
        orientationDirty = 1;
    }
    if (ourPitch < (int16)0xc71d && ourPitch > (int16)0xbfff) {
        orientationDirty = 1;
    }
    if (rollWasNonzero != 0 && ourRoll == 0) {
        orientationDirty = 1;
    }
}

void rebuildOrientation() {
    buildRotationMatrixFar(orientMatrix, ourHeading, ourPitch, ourRoll);
    orientationDirty = 0;
    rotationCounter = 0;
}

uint16 divideQ15(int16 numerator, int16 denominator) {
    /* Plain char is unsigned on Android ARM; sign factors must preserve -1. */
    int numSign = 1;
    int denominatorSign = 1;
    int32 absNumerator;
    int32 absDenominator;

    /* Divide two signed 15-bit fractions, then restore the combined sign. */
    if (numerator < 0) numSign = -1;
    if (denominator < 0) denominatorSign = -1;
    absNumerator = (int32)(numerator < 0 ? -numerator : numerator);
    absDenominator = (int32)(denominator < 0 ? -denominator : denominator);
    /* Original callers consume the 16-bit quotient word, including wraparound
     * after applying the sign. Keep the DOS word pattern instead of returning a
     * host-width signed arithmetic result. */
    return (uint16)((uint16)((((uint32)(uint16)absNumerator) << 16) / (uint32)absDenominator >> 1) *
                    (int)numSign * (int)denominatorSign);
}

#define ASIN_TABLE_SHIFT 9
#define WORD_DEGREE_STEP 256

/* Angle in 16-bit word degrees, interpolated from the sine table */
int arcsine(int value) {
    int angle = 0, absVal, tableSpan, tablePos;

    if (value == (int)0x8000) return (int)0xc000;
    absVal = abs(value);
    for (tablePos = (absVal >> ASIN_TABLE_SHIFT) + 1; tablePos >= 0; tablePos--) {
        if (sineTable[tablePos] <= absVal) {
            tableSpan = sineTable[tablePos + 1] - sineTable[tablePos];
            angle = (int)((long)(absVal - sineTable[tablePos]) * WORD_DEGREE_STEP / (long)tableSpan) + tablePos * WORD_DEGREE_STEP;
            break;
        }
    }
    if (value < 0) {
        angle = -angle;
    }
    return angle;
}

int arccosine(int value) {
    enum { WORD_DEGREES_QUARTER_TURN = 0x4000 };
    return WORD_DEGREES_QUARTER_TURN - arcsine(value);
}

int16 isqrt(int16 value) {
    int16 quotient, estimate;
    /* Integer square root using Newton iteration seeded from value >> 2. */
    value = (int16)abs16Compat(value);
    if (value < 4) {
        return 1;
    }
    estimate = value >> 2;
    do {
        quotient = (int16)(value / estimate);
        estimate = (int16)((estimate + quotient) >> 1);
    } while (abs16Compat(estimate - quotient) > 1);
    return estimate;
}

/* rearViewShape: vector-shape display list for drawVectorShape (two outlined boxes,
   colors 7 and 8). Each sub-shape is a color word, then x,y point pairs, ended
   by -1; a trailing -1 terminates the list. */
extern const int16 rearViewShape[21] = {
    7, 0x53, 0x15, 0x49, 0x5E, 0x53, 0x5E, 0x53, 0x15, -1,
    8, 0xF1, 0x15, 0xFB, 0x5E, 0xF1, 0x5E, 0xF1, 0x15, -1, -1};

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
    enum { FULL_TURN_PITCH = 0x2000,
           HOLD_PITCH = 0x2aab };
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
    enum { TURN_PER_SECOND = 0x8000,
           MAX_FRAME_MS = 100 }; /* 180deg/s, above any flown turn rate */
    static int16 heading;
    static uint64 lastNs;
    uint64 nowNs = timerNowNs();
    uint64 frameNs = nowNs - lastNs;
    int side = curViewNo == VIEW_EXT_SIDE;
    int turn;

    lastNs = nowNs;
    if (curViewNo != s_externalCamMode) {
        s_externalCamMode = curViewNo;
        heading = side ? (int16)(ourHeading - 0x4000) : ourHeading;
    } else {
        if (frameNs > MAX_FRAME_MS * 1000000ULL) frameNs = MAX_FRAME_MS * 1000000ULL;
        turn = (int)(frameNs * TURN_PER_SECOND / 1000000000ULL);
        heading = side ? followCameraHeading(heading, nearestSideHeading(heading, ourHeading),
                                             sideCameraTurnLimit(turn, ourPitch))
                       : followCameraHeading(heading, ourHeading, turn);
    }
    return heading;
}

/* Place the camera for the current view: eye, angles and rotation matrix. */
void computeCamera(void) {
    int16 camDist, camOffset, savedCamDist, snapshotNo;

    camWorldX = lookTargetWorldX = playerJetFinePosX;
    camWorldY = playerJetFinePosY;
    lookTargetWorldY = WORLD_SIZE - playerJetFinePosY;
    camWorldZ = scaledAltitude + 0x18;
    g_camEyeFracX = g_camEyeFracY = g_camEyeFracZ = 0;
    lookTargetWorldZ = scaledAltitude;
    camDist = externalCamDist = clampRange(externalCamDist, 2, 8);
    if (curViewNo != s_externalCamMode) s_externalCamMode = VIEW_COCKPIT;
    switch (curViewNo) {
    case VIEW_COCKPIT:
    case VIEW_FORWARD:
        lookHeadingAngle = ourHeading;
        lookPitchAngle = ourPitch;
        currentViewBank = ourRoll;
        break;
    case VIEW_REAR:
        lookHeadingAngle = (int16)(ourHeading + BEARING_SOUTH);
        lookPitchAngle = (int16)(-ourPitch);
        currentViewBank = (int16)(-ourRoll);
        break;
    case VIEW_RIGHT:
        lookHeadingAngle = ourHeading + BEARING_EAST;
        lookPitchAngle = (int16)(-ourRoll);
        currentViewBank = ourPitch;
        break;
    case VIEW_LEFT:
        lookHeadingAngle = ourHeading - BEARING_EAST;
        lookPitchAngle = ourRoll;
        currentViewBank = (int16)(-ourPitch);
        break;
    case VIEW_EXT_DYNAMIC: {
        /* The trailing replay camera reads a pose from the per-sim-step history
         * ring; interpolate between the two samples bracketing the delayed view
         * time (render alpha, Q12) so it tracks smoothly instead of stepping at
         * the sim rate. */
        int r1, a = g_renderAlphaQ12;
        struct ViewSnapshot *s0, *s1;
        snapshotNo = (frameTick - ((framesPerSecond + 1) / 2) - 1) & 0xf;
        r1 = (snapshotNo + 1) & 0xf;
        s0 = &oldSnapshotsRing[snapshotNo];
        s1 = &oldSnapshotsRing[r1];
        if (poseSnapsQ12(s0, s1)) {
            lookHeadingAngle = s1->heading;
            lookPitchAngle = s1->pitch;
            currentViewBank = s1->roll;
        } else {
            lookHeadingAngle = (int16)lerpViewAngle(s0->heading, s1->heading, a);
            lookPitchAngle = (int16)lerpViewAngle(s0->pitch, s1->pitch, a);
            currentViewBank = (int16)lerpViewAngle(s0->roll, s1->roll, a);
        }
        camWorldX = s0->worldX + (int32)(((int64)(s1->worldX - s0->worldX) * a) >> 12);
        camWorldY = s0->worldY + (int32)(((int64)(s1->worldY - s0->worldY) * a) >> 12);
        camWorldZ = (int16)(s0->alt + (((int32)(s1->alt - s0->alt) * a) >> 12));
        break;
    }
    case VIEW_EXT_SIDE:
        lookHeadingAngle = externalCameraHeading();
        lookPitchAngle = 0;
        currentViewBank = 0;
        /* Q8 eye: a whole-fine-unit eye position lurches visibly at close cam
         * distance as the offset rotates with the (smoothly interpolated) heading. */
        camWorldX = eyeFromQ8(sinMulQ8(lookHeadingAngle + BEARING_SOUTH, 0x18 << camDist) + ((long)playerJetFinePosX << 8), &g_camEyeFracX);
        camWorldY = eyeFromQ8(cosMulQ8(lookHeadingAngle + BEARING_SOUTH, 0x18 << camDist) + ((long)playerJetFinePosY << 8), &g_camEyeFracY);
        break;
    case VIEW_EXT_UNUSED:
        lookHeadingAngle = (int16)BEARING_SOUTH;
        lookPitchAngle = 0;
        currentViewBank = 0;
        camWorldY = (0x18 << camDist) + playerJetFinePosY;
        break;
    case VIEW_EXT_FOLLOW:
        lookHeadingAngle = externalCameraHeading();
        lookPitchAngle = 0;
        currentViewBank = 0;
        camWorldX = eyeFromQ8(sinMulQ8(lookHeadingAngle + BEARING_SOUTH, 0x18 << camDist) + ((long)playerJetFinePosX << 8), &g_camEyeFracX);
        camWorldY = eyeFromQ8(cosMulQ8(lookHeadingAngle + BEARING_SOUTH, 0x18 << camDist) + ((long)playerJetFinePosY << 8), &g_camEyeFracY);
        camWorldZ = (int16)((4 << camDist) + scaledAltitude);
        break;
    case VIEW_EXT_TARGET:
    case VIEW_MISSILE:
    case VIEW_TARGET:
        if (curViewNo != VIEW_MISSILE) {
            if (curCombatMode == WEAPONTYPE_AIR_TO_AIR) {
                if (!(airTargetLock & TARGETLOCK_NEXT)) viewTargetRef = airTargetLock + VIEWOBJ_AIRCRAFT;
            } else {
                if (!(groundTargetLock & TARGETLOCK_NEXT)) viewTargetRef = groundTargetLock + VIEWOBJ_TARGET;
            }
        } else {
            if (directorMode == 0) viewTargetRef = firedMissileSlot;
        }
        savedCamDist = camDist;
        if (!(viewTargetRef & VIEWOBJ_TARGET)) {
            if (!(viewTargetRef & VIEWOBJ_AIRCRAFT)) {
                if (projectiles[viewTargetRef].ttl != 0) {
                    /* Fine (sub-mapX-unit) interpolated position so the tracking
                     * camera doesn't lurch in 32-unit steps (the "earthquake"). */
                    lookTargetWorldX = (uint32)g_projInterpX[viewTargetRef];
                    lookTargetWorldY = (uint32)g_projInterpY[viewTargetRef];
                    lookTargetWorldZ = projectiles[viewTargetRef].alt;
                } else {
                    projectiles[viewTargetRef].heading = ourHeading;
                    projectiles[viewTargetRef].pitch = ourPitch;
                    if (directorMode != 0) curViewNo = VIEW_EXT_FOLLOW;
                }
                camDist = 5;
            } else {
                lookTargetWorldX = mapPlaneList[viewTargetRef & VIEWOBJ_AIRCRAFT_MASK].worldX;
                lookTargetWorldY = mapPlaneList[viewTargetRef & VIEWOBJ_AIRCRAFT_MASK].worldY;
                lookTargetWorldZ = mapPlaneList[viewTargetRef & VIEWOBJ_AIRCRAFT_MASK].alt;
                camDist = 5;
            }
        } else {
            lookTargetWorldX = (uint32)targetObjectTable[viewTargetRef & VIEWOBJ_TARGET_MASK].mapX << WORLD_COORD_SHIFT;
            lookTargetWorldY = (uint32)targetObjectTable[viewTargetRef & VIEWOBJ_TARGET_MASK].mapY << WORLD_COORD_SHIFT;
            lookTargetWorldZ = targetObjectTable[viewTargetRef & VIEWOBJ_TARGET_MASK].flags & TARGETF_CARRIER ? 200 : 50;
            camDist = 7;
            if (demoMode != 0 && directorEventDeadline == -1) camDist = 6;
        }
        if (directorMode == 0) camDist = savedCamDist;
        computeTrackingCameraAngles((int32)lookTargetWorldX, (int32)lookTargetWorldY,
                                    lookTargetWorldZ, playerJetFinePosX, playerJetFinePosY, scaledAltitude,
                                    &lookHeadingAngle, &lookPitchAngle);
        currentViewBank = 0;
        camOffset = cosMul(lookPitchAngle, (int16)(0x18 << camDist));
        if (viewTargetRef & (VIEWOBJ_AIRCRAFT | VIEWOBJ_TARGET) || directorMode != 0) {
            if (curViewNo == VIEW_EXT_TARGET) {
                camWorldX = eyeFromQ8(sinMulQ8(lookHeadingAngle + BEARING_SOUTH, camOffset) + ((long)playerJetFinePosX << 8), &g_camEyeFracX);
                camWorldY = eyeFromQ8(cosMulQ8(lookHeadingAngle + BEARING_SOUTH, camOffset) + ((long)playerJetFinePosY << 8), &g_camEyeFracY);
                camWorldZ = (int16)eyeFromQ8(sinMulQ8(lookPitchAngle, 0x18 << camDist) + ((long)((4 << camDist) + scaledAltitude) << 8), &g_camEyeFracZ);
                lookPitchAngle = (int16)(-lookPitchAngle);
            } else {
                camWorldX = eyeFromQ8(sinMulQ8(lookHeadingAngle, camOffset) + ((long)lookTargetWorldX << 8), &g_camEyeFracX);
                camWorldY = eyeFromQ8(cosMulQ8(lookHeadingAngle, camOffset) + (((long)WORLD_SIZE - (long)lookTargetWorldY) << 8), &g_camEyeFracY);
                camWorldZ = (int16)eyeFromQ8((((long)(4 << camDist) + lookTargetWorldZ) << 8) - sinMulQ8(lookPitchAngle, 0x18 << camDist), &g_camEyeFracZ);
                if (viewTargetRef & VIEWOBJ_TARGET && targetObjectTable[viewTargetRef & VIEWOBJ_TARGET_MASK].flags & TARGETF_CARRIER && camWorldZ < CARRIER_DECK_ALTITUDE + 4) {
                    camWorldZ = CARRIER_DECK_ALTITUDE + 4;
                    g_camEyeFracZ = 0;
                }
                lookHeadingAngle = (int16)(lookHeadingAngle + BEARING_SOUTH);
            }
        } else {
            lookHeadingAngle = projectiles[viewTargetRef].heading;
            lookPitchAngle = projectiles[viewTargetRef].pitch - 0x400;
            camOffset = cosMul(lookPitchAngle, (int16)(0x10 << camDist));
            camWorldX = eyeFromQ8(((long)lookTargetWorldX << 8) - sinMulQ8(lookHeadingAngle, camOffset), &g_camEyeFracX);
            camWorldY = eyeFromQ8(((long)WORLD_SIZE << 8) - (cosMulQ8(lookHeadingAngle, camOffset) + ((long)lookTargetWorldY << 8)), &g_camEyeFracY);
            camWorldZ = (int16)eyeFromQ8(((long)lookTargetWorldZ << 8) - sinMulQ8(lookPitchAngle, 0x10 << camDist), &g_camEyeFracZ);
        }
        break;
    case VIEW_EJECT:
        lookPitchAngle = (int16)0xf400;
        currentViewBank = 0;
        camWorldX = (int32)pilotViewXMap << WORLD_COORD_SHIFT;
        camWorldY = (MAP_SIZE - (int32)pilotViewYMap) << WORLD_COORD_SHIFT;
        camWorldZ = pilotViewZMap;
        break;
    default:
        break;
    }
    /* barrel roll */
    if (abs(lookPitchAngle) > 0x4000 || lookPitchAngle == INT16_MIN) {
        lookPitchAngle = INT16_MIN - lookPitchAngle;
        lookHeadingAngle = (int16)(lookHeadingAngle + BEARING_SOUTH);
        currentViewBank = INT16_MIN - currentViewBank;
    }
    /* Build the reticle/box rotation from the (interpolated) view angles every
     * render frame — the very lookHeadingAngle/Pitch/Roll render3DView projects the
     * world from — so the HUD boxes track the world smoothly as the player
     * maneuvers. The original copied orientMatrix here for the forward view (VIEW_COCKPIT);
     * orientMatrix is itself buildRotationMatrixFar of the
     * player angles (rebuildOrientation), so this is the same matrix when static,
     * but under the render/sim decouple the copy only updated the boxes at the sim
     * rate while the world turned every render frame. */
    buildRotationMatrixFar(camOrientMatrix, lookHeadingAngle, lookPitchAngle, currentViewBank);
    if (camWorldZ < 0x10) {
        camWorldZ = 0x10;
        g_camEyeFracZ = 0;
    }
}

/* Switch the cockpit art and panels when the view changes. */
static void updateCockpitForView(void) {
    int16 wasVisible;

    wasVisible = cockpitVisible;
    cockpitVisible = (curViewNo & VIEWF_NO_COCKPIT) == 0;
    if (wasVisible != cockpitVisible) {
        if (cockpitVisible != 0) {
            gfx_restoreFromImage(g_eg2dBacking, pageFront->page, 0, COCKPIT_TOP, 0, COCKPIT_TOP, SCREEN_WIDTH, COCKPIT_HEIGHT);
            drawThrottleGauge();
            drawWeaponAmmo();
            drawWeaponSelectMarker(weaponSlotIndex);
            if (leftScreenDisplayState == MAPMODE_MAP) {
                redrawTacMap(jetCoarsePosX, jetCoarsePosY);
            }
            groundTargetLock = airTargetLock = -1;
            fillPanelBox(TARGET_PANEL, COLOR_CYAN);
            trackedTargetIsKilled = 0;
        } else {
            gfx_captureToImage(g_eg2dBacking, pageFront->page, 0, COCKPIT_TOP, 0, COCKPIT_TOP, SCREEN_WIDTH, COCKPIT_HEIGHT);
        }
    }
    if (curViewNo != prevCameraViewKind) {
        if (curViewNo == VIEW_LEFT || curViewNo == VIEW_RIGHT || curViewNo == VIEW_REAR) {
            if (gfx_getModecode() == GFX_MODE_VGA) {
                openShowPic(curViewNo == VIEW_LEFT ? "256Left.Pic" : curViewNo == VIEW_RIGHT ? "256Right.Pic"
                                                                                             : "256Rear.Pic",
                            pageFront->page);
            } else {
                openShowPic(curViewNo == VIEW_LEFT ? "Left.Pic" : curViewNo == VIEW_RIGHT ? "Right.Pic"
                                                                                          : "Rear.Pic",
                            pageFront->page);
            }
            pageFront->clipBottom = VIEW_BOTTOM;
        } else {
            pageFront->clipBottom = cockpitVisible != 0 ? VIEW_BOTTOM : SCREEN_MAXY;
        }
        prevCameraViewKind = curViewNo;
    }
}

void renderView() {
    computeCamera();
    updateCockpitForView();

    horizonGroundColor = world3dData[GROUND_COLOR_OFFSET];
    skyFillNo = COLOR_CYAN;
    if (graphicsDetails == DETAIL_LOW) {
        horizonGroundColor = COLOR_CYAN;
        skyFillNo = COLOR_LIGHTCYAN;
    }
    selectColorLut(nightMode);
    insideObjectCount = 0;
    render3DView((int16)(-lookHeadingAngle), lookPitchAngle, currentViewBank, camWorldX, camWorldY, (int32)camWorldZ, 0, 0, SCREEN_WIDTH, pageFront->clipBottom + 1);
    extraScaleShift = 0;
    viewInSolidFlag = (char)insideObjectCount;
    if (curViewNo == VIEW_REAR) {
        // draw vertical stabilizers in rear view
        drawVectorShape(rearViewShape);
        gfx_setColor(COLOR_WHITE);
        lineX1 = 241;
        lineY1 = 21;
        lineX2 = 251;
        lineY2 = 94;
        drawClipLineGlobal();
        lineX1 = 83;
        lineY1 = 21;
        lineX2 = 73;
        lineY2 = 94;
        drawClipLineGlobal();
        // top of the helmet
        blitSprite(107, 48, 209, 0, 111, 47, 0);
        blitSprite(65, 95, 125, 54, 195, 2, 0);
    }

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

void drawThrottleGauge(void) {
    if (cockpitVisible != 0) {
        setDrawColor(COLOR_BLACK);
        fillRectBoth(212, 127, 222, 175);
        setDrawColor(COLOR_LIGHTRED);
        fillRectBoth(212, 175 - throttle / 3, 222, 175);
        if (throttle > 100) {
            setDrawColor(COLOR_YELLOW);
            fillRectBoth(212, 175 - throttle / 3, 222, 142);
        }
    }
}
void drawFuelGauge(void) {
    if (cockpitVisible == 0) {
        return;
    }
    setDrawColor(COLOR_BLACK);
    fillRectBoth(5, 109, 10, 152);
    setDrawColor(fuelRemaining > 2000 ? COLOR_GREEN : COLOR_YELLOW);
    fillRectBoth(5, 152 - fuelRemaining / 250, 10, 152);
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
                lineX1 = shapeData[-2];
                lineY1 = shapeData[-1];
                lineX2 = *shapeData++;
                lineY2 = *shapeData++;
                clipAndRasterizeEdge();
            }
            fillScanlineSpans();
        }
        shapeData++;
    }
}

void pauseUntilKey(void) {
    int16 savedTiming;
    int key;

    audio_engineDroneOff();
    savedTiming = frameTimingAccum;
    /* The DOS version busy-polled BIOS kbhit(). The native blocking reader
     * pumps SDL/blackbox input and yields between polls, keeping pause from
     * consuming a CPU core while preserving Alt+P's wait-for-another-key rule. */
    do {
        key = egReadKey();
    } while (key == SCAN_ALT_P);
    updateEngineSound();
    frameTimingAccum = savedTiming;
}
