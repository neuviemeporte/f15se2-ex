/* egframe.c - the mission as it runs: per-step updates, decoys, gunfire, resupply, the director view and the event log */
#include "eg3dmap.h"
#include "eg3dview.h"
#include "egcode.h"
#include "egcombat.h"
#include "egdata.h"
#include "egflight.h"
#include "egframe.h"
#include "egkeys.h"
#include "egmath.h"
#include "egmsg.h"
#include "egdraw.h"
#include "egtacmap.h"
#include "egtarget.h"
#include "egthreat.h"
#include "egtypes.h"
#include "egscope.h"
#include "log.h"
#include "gfx.h"
#include "r2d.h"
#include "const.h"
#include "comm.h"

#include <dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Private helpers for this translation unit. */
void handleLastKey();
void tickDecoyTimers();
void updateBulletsAndFire();
void updateSmoke();
void updateWreckFall();
void initMissionRandom();
void pickDemoView();
void installTargetPhotoModels();

int16 enemyThreatRating;
int16 threatScopeRange = 4;
int16 frameTick = 0;
int16 alertTimer = 0;
int16 smokeSourceIdx = -1;
int16 scopeSweepTimer = 1;
/* Which of mapPlaneList the escorts keep formation with, always -1 (none) */
int16 escortAircraftSlot = -1;
int16 prevLandingBaseIndex = -1;

/* Rookie and demo missions start in the air, the first one with aircraft ahead of the player.
 * Outside Desert Storm there is also one fighter behind. */
static void placeStartingAircraft(void) {
    int16 i;

    if (difficulty == DIFFICULTY_ROOKIE || demoMode != 0) {
        startYDirection = ((uint16)(jetCoarsePosY - waypoints[WAYPT_PRIMARY].mapY) < 0x8000u) ? 1 : -1;
        altitude = 2000;
        airspeed = 300 * AIRSPEED_PER_KNOT;
        throttle = 100;
        drawThrottleGauge();
        ownAircraftFlags |= PLAYERF_GEAR_UP;
        ownAircraftFlags &= ~PLAYERF_BRAKES;
        if (gameVars->totalScore == 0 && gameVars->theater != THEATER_DESERT_STORM) {
            for (i = 0; i < mapPlanesNumber - LANDING_BASE_AIRCRAFT; i++) {
                if ((i & 1) == 0) {
                    mapPlaneList[i].flags |= AIRCRAFTF_PRESENT;
                    mapPlaneList[i].alt = 2200;
                    mapPlaneList[i].speed = 300;
                    mapPlaneList[i].mapX = (uint16)(i * 12 + jetCoarsePosX - 36);
                    mapPlaneList[i].mapY = (uint16)(jetCoarsePosY - (i * 0x20 + 150) * startYDirection);
                    mapPlaneList[i].worldX = (int32)mapPlaneList[i].mapX << WORLD_COORD_SHIFT;
                    mapPlaneList[i].worldY = (int32)mapPlaneList[i].mapY << WORLD_COORD_SHIFT;
                    mapPlaneList[i].heading = (int16)(ourHeading + BEARING_SOUTH);
                }
            }
        }
    }
    if (gameVars->theater != THEATER_DESERT_STORM) {
        mapPlaneList[1].flags |= AIRCRAFTF_PRESENT;
        mapPlaneList[1].alt = 2100;
        mapPlaneList[1].speed = 700;
        mapPlaneList[1].mapX = jetCoarsePosX;
        mapPlaneList[1].mapY = (uint16)(80 * startYDirection + jetCoarsePosY);
        mapPlaneList[1].worldX = (int32)mapPlaneList[1].mapX << WORLD_COORD_SHIFT;
        mapPlaneList[1].worldY = (int32)mapPlaneList[1].mapY << WORLD_COORD_SHIFT;
        mapPlaneList[1].heading = ourHeading;
    }
}

/* Per-mission setup, run once on the first step after stepFlightModel() placed the aircraft. */
static void initMissionState(void) {
    int16 tmp;

    ownAircraftFlags = 0;
    if (gameVars->difficulty == DIFFICULTY_DEMO) {
        gameVars->difficulty = DIFFICULTY_VETERAN;
        demoMode = 1;
        ownAircraftFlags |= PLAYERF_TRAINING;
        commonInfo->trainingFlag |= 1;
    }
    installTargetPhotoModels();
    alertTimer = 0;
    scopeSweepTimer = 1;
    airTargetLock = groundTargetLock = -1;
    fireCooldown = playerDamageMask = weaponSlotIndex = autopilotAltitude = waypointIndex = 0;
    landingBaseIndex = (int8)(halfScaleRender = 0);
    aimPointX = aimPointY = aimPointZ = 0;
    prevLandingBaseIndex = smokeSourceIdx = -1;
    fuelRemaining = FULL_FUEL;
    gunDamageTally = 0;
    waypointIndex = WAYPT_PRIMARY;
    curCombatMode = WEAPONTYPE_AIR_TO_AIR;
    drawWeaponSelectMarker(0);
    frameTimingAccum = 12;
    /* Render/sim decoupled: pin max sim precision instead of letting the
     * governor ramp 4->15. The sim steps fixed-rate (gameMainLoop) and the
     * mission clock stays 1 Hz at any scaling, so 15 is just the best
     * physics resolution. ALT+A "ACCEL" now speeds the sim via the wall-clock
     * step rate (egsys.c), not by lowering this. */
    framesPerSecond = 15;
    recalcTimeScale();
    mapZoomLevel = 1;
    radarScopeRange = 1;
    tmp = startYDirection = (gameVars->theater == THEATER_DESERT_STORM) ? 1 : (gameVars->theater & 1) ? 1
                                                                                                        : -1;

    if (((targetObjectTable[targetData[0].baseIdx].flags) & TARGETF_CARRIER) != 0) {
        playerJetFinePosX -= (int32)(tmp * 0x80);
        ownAircraftFlags |= PLAYERF_BRAKES;
    } else {
        playerJetFinePosY -= (int32)(1800 * startYDirection);
    }
    initMissionRandom();
    logMissionEvent(EVENT_MISSION_START_END, 0);
    initTacMapView();
    switchIndicatorColor(LAMP_GEAR, COLOR_LIGHTGREEN);
    setActivePanel(PANEL_TRACKCAM);
    groundTargetLock = airTargetLock = -1;
    difficultyTier = 2;
    difficulty = gameVars->difficulty;
    gameVars->flightRealism = 1;
    graphicsDetails = commonInfo->setupDetail;
    setupLodDistances();
    commonInfo->landingType = LANDING_CRASHED;
    gunAmmo = FULL_GUN_AMMO;
    placeStartingAircraft();
    startYDirection = tmp;
    resupplyAircraft();
    gameStartup = 2;
    enemyThreatRating = computeThreatScore();
}

static void keepPlayerOnMap(void) {
    uint16 val;

    val = clampRange(jetCoarsePosX, 0x100, 0x7e00);
    if (val != jetCoarsePosX) {
        jetCoarsePosX = val;
        playerJetFinePosX = (int32)val << WORLD_COORD_SHIFT;
    }
    val = clampRange(jetCoarsePosY, 0x200, 0x7d00);
    if (val != jetCoarsePosY) {
        jetCoarsePosY = val;
        playerJetFinePosY = (int32)(MAP_SIZE - jetCoarsePosY) << WORLD_COORD_SHIFT;
    }
}

static void updatePlayerMapMarker(void) {
    uint16 val;
    uint16 screenY;

    if (objectToScreen(jetCoarsePosX, jetCoarsePosY, (int16 *)&val, (int16 *)&screenY) != 0) {
        /* Software retained-page patch: erase last frame's player blip from the cached
         * map and stamp the new one. On GL renderTacMapOverlay re-emits the whole map
         * (incl. the blip) immediately every frame, so this bake is redundant — and
         * skipping it keeps the moving blip from dirtying the cached page texture. */
        if (!r2d_hasNativeOverlay()) {
            gfx_restoreFromImage(g_eg2dBacking, 0, val - 3, screenY - 3, val - 3, screenY - 3, 6, 6);
            blitSprite(val - 1, screenY - 1, ((ourHeading + 0x1000) >> 0xd & 7) * 4 + 164, 4, 4, 4, 0);
        }
        if (((int16)val < 32 || (int16)val > 88 || (int16)screenY < 118 || (int16)screenY > 162) && mapZoomLevel > 2) {
            mapZoomLevel--;
            redrawTacMap(jetCoarsePosX, jetCoarsePosY);
        }
    } else {
        redrawTacMap(jetCoarsePosX, jetCoarsePosY);
    }
}

/* The nearest friendly or neutral base becomes the landing waypoint. */
static void findLandingBase(void) {
    int16 tmp, i;

    prevLandingBaseIndex = landingBaseIndex;
    nearestBaseRangeFound = 0x7fff;
    for (i = 0; i < mapObjTotal; i++) {
        if ((targetObjectTable[i].flags & (TARGETF_AIRFIELD | TARGETF_CARRIER)) != 0 &&
            (targetObjectTable[i].flags & (TARGETF_NEUTRAL | TARGETF_FRIENDLY)) != 0 &&
            (targetObjectTable[i].flags & TARGETF_AIRSTRIP) == 0) {
            tmp = (int16)rangeApprox(jetCoarsePosX - targetObjectTable[i].mapX, jetCoarsePosY - targetObjectTable[i].mapY);
            if (tmp < nearestBaseRangeFound) {
                nearestBaseRangeFound = tmp;
                landingBaseIndex = i;
            }
        }
    }
    if (prevLandingBaseIndex != landingBaseIndex) {
        targetData[1].baseIdx = landingBaseIndex;
        waypoints[WAYPT_BASE].mapX = targetObjectTable[landingBaseIndex].mapX;
        waypoints[WAYPT_BASE].mapY = targetObjectTable[landingBaseIndex].mapY;
    }
}

/* Populate a newly chosen landing base: two patrol slots and two parked aircraft. */
static void parkBaseAircraft(void) {
    int16 i, unitNo;

    for (i = 1; i <= 2; i++) {
        mapPlaneList[mapPlanesNumber - i].flags &= ~AIRCRAFTF_PRESENT;
        mapPlaneList[mapPlanesNumber - i].spec = targetObjectTable[landingBaseIndex].flags & TARGETF_FRIENDLY ? AIRCRAFTTYPE_F4E_FRIENDLY : AIRCRAFTTYPE_MIG23;
        if (targetObjectTable[landingBaseIndex].flags & TARGETF_NEUTRAL) {
            mapPlaneList[mapPlanesNumber - i].spec = AIRCRAFTTYPE_767;
        }
        mapPlaneList[mapPlanesNumber - i].destIdx = landingBaseIndex;
    }
    for (i = 3; i <= 4; i++) {
        unitNo = mapPlanesNumber - i;
        mapPlaneList[unitNo].flags |= AIRCRAFTF_PRESENT;
        mapPlaneList[unitNo].mapX = targetObjectTable[landingBaseIndex].mapX;
        mapPlaneList[unitNo].mapY = targetObjectTable[landingBaseIndex].mapY;
        if ((targetObjectTable[landingBaseIndex].flags & TARGETF_CARRIER) != 0) {
            mapPlaneList[unitNo].mapX = (uint16)(mapPlaneList[unitNo].mapX + (startYDirection * 5));
            mapPlaneList[unitNo].mapY = (uint16)(mapPlaneList[unitNo].mapY + ((i & 1) * startYDirection * 0x10));
            mapPlaneList[unitNo].alt = CARRIER_DECK_ALTITUDE + 4;
        } else {
            mapPlaneList[unitNo].mapX += 10;
            mapPlaneList[unitNo].mapY = (uint16)(mapPlaneList[unitNo].mapY + (((i + landingBaseIndex) & 3) * 0x10));
            mapPlaneList[unitNo].alt = 4;
        }
        mapPlaneList[unitNo].worldX = (int32)mapPlaneList[unitNo].mapX << WORLD_COORD_SHIFT;
        mapPlaneList[unitNo].worldY = (int32)mapPlaneList[unitNo].mapY << WORLD_COORD_SHIFT;
        mapPlaneList[unitNo].heading = (int16)(-randomRange(0x4000));
        mapPlaneList[unitNo].spec = targetObjectTable[landingBaseIndex].flags & TARGETF_FRIENDLY ? AIRCRAFTTYPE_F18 : AIRCRAFTTYPE_MIG23_UNARMED;
        if (targetObjectTable[landingBaseIndex].flags & TARGETF_NEUTRAL) {
            mapPlaneList[unitNo].spec = AIRCRAFTTYPE_AN72;
        }
    }
}

/* Send in one of the base's patrol aircraft if its slot is free. */
static void launchBaseAircraft(void) {
    int16 unitNo;

    if ((targetObjectTable[landingBaseIndex].flags & TARGETF_AIRSTRIP) == 0) {
        unitNo = frameTick & 0x80 ? mapPlanesNumber - 1 : mapPlanesNumber - 2;
        if ((mapPlaneList[unitNo].flags & AIRCRAFTF_PRESENT) == 0) {
            launchAircraft(unitNo, landingBaseIndex);
            mapPlaneList[unitNo].flags = AIRCRAFTF_IN_USE | AIRCRAFTF_PRESENT | AIRCRAFTF_RETURNING | AIRCRAFTF_APPROACH;
            mapPlaneList[unitNo].alt = 1000;
            mapPlaneList[unitNo].speed = 250;
            mapPlaneList[unitNo].worldY += startYDirection * 0x3000;
        }
    }
}

/* The arresting wires stop the aircraft. */
static void catchArrestorWire(void) {
    if (scaledAltitude == CARRIER_DECK_ALTITUDE && currentSpeedKnots > 80) {
        if ((uint16)(jetCoarsePosY - targetObjectTable[landingBaseIndex].mapY) * startYDirection >= 0x10 && (uint16)(jetCoarsePosY - targetObjectTable[landingBaseIndex].mapY) * startYDirection <= 0x14) {
            if (abs((int16)(ourHeading - ((1 - startYDirection) << 0xe))) < 0x2000) {
                arrestingWireSnagged = 1;
                makeSound(SOUND_DECOY, 2);
            }
        }
    }
}

/* Stopped at a base: ends the mission if both targets are done, otherwise rearms. */
static void completeLanding(void) {
    gearAutoRaiseArmed = 1;
    landingDoneFlag = 1;
    if (landingTimer++ == 1) {
        showTopMessage("Safe Landing");
        autopilotAltitude = 0;
        autoLandingActive = 0;
        playVoiceCue(VOICECUE_SAFE_LANDING);
    }
    if ((ownAircraftFlags & (PLAYERF_SECONDARY_DONE | PLAYERF_PRIMARY_DONE)) == (PLAYERF_SECONDARY_DONE | PLAYERF_PRIMARY_DONE)) {
        if (landingTimer > framesPerSecond) {
            finalizeMission(OUTCOME_SURVIVED);
        }
    } else {
        if (landingTimer == 2) {
            resupplyCount++;
            logMissionEvent(EVENT_RESUPPLIED, landingBaseIndex);
        }
        if (landingTimer > framesPerSecond) {
            resupplyAircraft();
            if (frameTick & 8) {
                showTopMessage("Ready for takeoff");
            } else {
                showTopMessage("Weapons replenished");
            }
        }
    }
}

/* Rookies are landed automatically once a target is done. */
static void flyAutomaticLanding(void) {
    int16 i;

    if (abs(jetCoarsePosX - targetObjectTable[landingBaseIndex].mapX) < 0x10 && abs(jetCoarsePosY - targetObjectTable[landingBaseIndex].mapY) < 0x10) {
        altitude = 0;
        airspeed = 0;
        throttle = 0;
        playerJetFinePosX = (int32)targetObjectTable[landingBaseIndex].mapX << WORLD_COORD_SHIFT;
        playerJetFinePosY = (int32)(MAP_SIZE - targetObjectTable[landingBaseIndex].mapY) << WORLD_COORD_SHIFT;
    } else {
        showTopMessage("Automatic Landing Engaged");
        autoLandingActive = 1;
        i = framesPerSecond * 2;
        if (i > 14) {
            i = 14;
        }
        airspeed = 200 * AIRSPEED_PER_KNOT;
        altitude -= (altitude - surfaceGroundHeight) / i;
        if (altitude < (unsigned)(surfaceGroundHeight + 5)) {
            altitude = surfaceGroundHeight + 5;
        }
        playerJetFinePosX -= (playerJetFinePosX - ((int32)targetObjectTable[landingBaseIndex].mapX << WORLD_COORD_SHIFT)) / (int32)i;
        playerJetFinePosY -= (playerJetFinePosY - ((int32)(MAP_SIZE - targetObjectTable[landingBaseIndex].mapY) << WORLD_COORD_SHIFT)) / (int32)i;
    }
}

/* Find out if there is a runway or deck under the aircraft, and handle landings on it. */
static void updateLanding(void) {
    if (nearestBaseRangeFound < 0x200 || surfaceGroundHeight == scaledAltitude) {
        surfaceGroundHeight = 0;
        landingStripHalfSizeX = 0xa0;
        landingStripHalfSizeY = 0x800;
        if (targetObjectTable[landingBaseIndex].flags & TARGETF_AIRSTRIP) {
            landingStripHalfSizeY = 0x400;
        }
        if (targetObjectTable[landingBaseIndex].flags & TARGETF_CARRIER) {
            surfaceGroundHeight = CARRIER_DECK_ALTITUDE;
            landingStripHalfSizeX = 0x100;
            landingStripHalfSizeY = 0x3c0;
            catchArrestorWire();
        }
        if (gameVars->flightRealism == 1) {
            landingStripHalfSizeX += 0x100;
            landingStripHalfSizeY += 0x200;
        }
        if (abs(jetCoarsePosX - targetObjectTable[landingBaseIndex].mapX) > (landingStripHalfSizeX >> WORLD_COORD_SHIFT) ||
            (abs(jetCoarsePosY - targetObjectTable[landingBaseIndex].mapY) > (landingStripHalfSizeY >> WORLD_COORD_SHIFT))) {
            surfaceGroundHeight = 0;
            inLandingCorridor = 0;
        } else {
            inLandingCorridor = 1;
            if ((currentSpeedKnots <= 1) && ((frameTick & 7) == 0) && targetObjectTable[landingBaseIndex].flags & (TARGETF_NEUTRAL | TARGETF_FRIENDLY) && landingTimer != 0 && !(targetObjectTable[landingBaseIndex].flags & TARGETF_AIRSTRIP)) {
                completeLanding();
            }
        }
        if ((landingDoneFlag == 0) && (difficulty == DIFFICULTY_ROOKIE) && ownAircraftFlags & (PLAYERF_SECONDARY_DONE | PLAYERF_PRIMARY_DONE)) {
            flyAutomaticLanding();
        }
    } else {
        landingDoneFlag = 0;
        inLandingCorridor = 0;
    }
}

/* Hitting the ground away from a runway. */
static void checkGroundCrash(void) {
    if (inLandingCorridor == 0) {
        if (scaledAltitude == 0) {
            if ((gameVars->flightRealism != 0 || gunDamageTally > 4 || fuelRemaining == 0) &&
                ejected == 0 && currentSpeedKnots > 50) {
                makeSound(SOUND_BIG_EXPLOSION, 2);
                setDrawColor(COLOR_BLACK);
                fillRectBoth(0, 0, SCREEN_MAXX, SCREEN_MAXY);
                waitTimerTicks(120);
                finalizeMission(OUTCOME_CRASHED);
            }
        } else {
            landingTimer = 1;
        }
    }
}

/* Flying into an object. Without realism it only pushes the aircraft up. */
static void checkObjectCollision(void) {
    if (viewInSolidFlag != 0 && (curViewNo & VIEWF_EXTERNAL) == 0) {
        if (gameVars->flightRealism != 0 && altitude != 0) {
            makeSound(SOUND_BIG_EXPLOSION, 2);
            waitTimerTicks(120);
            finalizeMission(OUTCOME_COLLISION);
        } else {
            altitude += 500;
            autopilotAltitude = 0;
        }
    }
}

void updateMission(void) {
    jetCoarsePosX = (int16)((playerJetFinePosX + 0x10L) >> WORLD_COORD_SHIFT);
    jetCoarsePosY = (int16)(MAP_SIZE - (int16)((playerJetFinePosY + 0x10L) >> WORLD_COORD_SHIFT));

    if (gameStartup == 1) {
        initMissionState();
    }

    keepPlayerOnMap();

    tickHitEffect();
    updateThreatSites();
    updateAircraft();
    updateProjectiles();
    tickDecoyTimers();
    updateBulletsAndFire();
    checkBulletHits();
    updateSmoke();
    updateWreckFall();

    updatePlayerMapMarker();

    if (frameTick == directorEventDeadline) {
        if (demoMode == 0) {
            curViewNo = VIEW_COCKPIT;
        }
        directorEventDeadline = -1;
    }
    if (alertTimer != 0) {
        alertTimer--;
    }
    if (destroyedCueDeadline != 0 && frameTick == destroyedCueDeadline) {
        destroyedCueDeadline = 0;
        playVoiceCue(VOICECUE_TARGET_DESTROYED);
    }

    if ((frameTick & 7) == 0) {
        findLandingBase();

        if (prevLandingBaseIndex != landingBaseIndex && (targetObjectTable[landingBaseIndex].flags & TARGETF_AIRSTRIP) == 0) {
            parkBaseAircraft();
        }

        if ((frameTick & 0x7f) == 0) {
            launchBaseAircraft();
        }
    }

    updateLanding();
    checkGroundCrash();
    checkObjectCollision();

    deckCounter = (int16)((targetObjectTable[landingBaseIndex].flags & TARGETF_CARRIER && nearestBaseRangeFound < 0x500) ? (((startYDirection << 8) / framesPerSecond) + deckCounter) & 0xfff : 0);

    frameTick++;
    if (frameTick % framesPerSecond == 0) {
        missionFrameTick++;
        if ((missionFrameTick & 0x1f) == 0) {
            logMissionEvent(EVENT_TIMESTAMP, 0);
        }
        if (missionFrameTick == 1) {
            playVoiceCue(VOICECUE_MISSION_START);
            updateEngineSound();
        }
        if (demoMode != 0 && (missionFrameTick & 3) == 0) {
            pickDemoView();
        }
    }

    if (++frameRateAccum >= framesPerSecond * 4) {
        /* Render/sim decoupled: the adaptive frame governor (which rescaled
         * framesPerSecond and added sleep ticks to throttle the loop) is
         * retired — the sim now steps fixed-rate in gameMainLoop. Keep the
         * jiffies debug readout. */
        ticksOfFrame = frameTimingAccum / framesPerSecond;
        frameRateAccum = frameTimingAccum = 0;
    }
    handleLastKey();

    /* After the keys, so a requested target is resolved before anything draws it. */
    selectGroundTarget();
    selectAirTarget();
}

void handleLastKey(void) {
    handleControls(lastKeyPress);
}

void releaseDecoy(int16 decoyType) {
    const char *name = "";
    int16 decoyIdx, i;

    decoyIdx = -1;
    /* The decoy is spent before looking for a free slot, so with three already out it is lost without being
     * released. */
    if ((decoyCount[decoyType])-- <= 0) {
        decoyCount[decoyType] = 0;
        showTopMessage("Stores exhausted");
    } else {
        for (i = 1; i < 4; i++) {
            if (decoys[i].ttl == 0)
                decoyIdx = i;
        }
        if (decoyIdx != -1) {
            decoys[decoyIdx].mapX = jetCoarsePosX;
            decoys[decoyIdx].mapY = jetCoarsePosY;
            decoys[decoyIdx].type = decoyType;
            decoys[decoyIdx].ttl =
                (int16)((15 - difficulty * 3) * framesPerSecond);
            switch (decoyType) {
            case DECOY_FLARE:
                name = "Flare";
                break;
            case DECOY_CHAFF:
                name = "Chaff";
                break;
            }
            msgSet(name);
            msgAdd(" released");
            showTopMessage(stringBuffer);
            msgSet(name);
            msgAdd(":");
            msgAddInt(decoyCount[decoyType]);
            showBottomMessage(stringBuffer);
        }
        makeSound(SOUND_DECOY, 2);
    }
}

void tickDecoyTimers(void) {
    int16 i;
    for (i = 0; i < 4; i++) {
        if (decoys[i].ttl != 0) {
            (decoys[i].ttl)--;
            if (decoys[i].ttl == 0) {
                decoys[i].type = 0;
            }
        }
    }
}

void updateBulletsAndFire(void) {
    int16 k, triggerPressed;
    int16 bulletIdx, shotVelocity, yaw, pitch;

    for (k = 0; k < bulletEntryCount + 4; k++) {
        if (tracerTrailList[k].posX != 0) {
            tracerTrailList[k].posX = (tracerTrailList[k].posX + tracerTrailList[k].velX) & BULLET_FINE_MASK;
            tracerTrailList[k].posY = (tracerTrailList[k].posY + tracerTrailList[k].velY) & BULLET_FINE_MASK;
            tracerTrailList[k].alt += tracerTrailList[k].velZ;
        }
    }
    if (!(frameTick & 1)) {
        return;
    }
    bulletIdx = (int16)((frameTick >> 1) % bulletEntryCount);
    triggerPressed = readButton(0);
    if (triggerPressed && gunAmmo > 0 && ejected == 0) {
        gunAmmo = clampRange((int16)(gunAmmo - 40 / framesPerSecond), 0, FULL_GUN_AMMO);
        makeSound(SOUND_GUN, 2);
        /* Round leaves the barrel along the airframe axis plus the M61's dispersion
         * cone; magnitude in fine units per step (the original 186 coarse/s). */
        yaw = (int16)ourHeading + gunSpreadAngle();
        pitch = (int16)ourPitch + gunSpreadAngle();
        shotVelocity = (int16)((186 << WORLD_COORD_SHIFT) / framesPerSecond);
        tracerTrailList[bulletIdx].velZ = sinMul(pitch, shotVelocity);
        shotVelocity = cosMul(pitch, shotVelocity);
        tracerTrailList[bulletIdx].velX = sinMul(yaw, shotVelocity);
        tracerTrailList[bulletIdx].velY = -cosMul(yaw, shotVelocity);
        tracerTrailList[bulletIdx].posX = (playerJetFinePosX + tracerTrailList[bulletIdx].velX) & BULLET_FINE_MASK;
        tracerTrailList[bulletIdx].posY = (0x100000L - playerJetFinePosY + tracerTrailList[bulletIdx].velY) & BULLET_FINE_MASK;
        tracerTrailList[bulletIdx].alt = tracerTrailList[bulletIdx].velZ + scaledAltitude - 2;
        shotFiredFlag = 1;
    } else {
        tracerTrailList[bulletIdx].posX = 0;
        shotFiredFlag = 0;
    }
    if (triggerPressed) {
        msgSet("GUN:");
        msgAddInt(gunAmmo);
        showBottomMessage(stringBuffer);
    }
}

void updateSmoke() {
    int16 particleIdx, i;

    if (smokeSourceIdx != -1) {
        for (i = 0; i < 8; i++) {
            particles[i].alt += 10;
            particles[i].mapY = (int16)(particles[i].mapY + (particles[i].alt >> 9));
            particles[i].spin += 0x600;
        }
        if (!(frameTick & 0x0f)) {
            particleIdx = (frameTick >> 4) & 7;
            particles[particleIdx].mapX = targetObjectTable[smokeSourceIdx].mapX;
            particles[particleIdx].mapY = targetObjectTable[smokeSourceIdx].mapY;
            particles[particleIdx].alt = 0x80;
            particles[particleIdx].spin = (int16)(randomRange(0x100) << 8);
            smokeParticleSlot = particleIdx;
        }
    }
}

void updateWreckFall() {
    if (shotDownPlaneHeight > 0) {
        if (debrisClimbRate > -16) {
            debrisClimbRate -= 12;
        }
        shotDownPlaneHeight += debrisClimbRate;
    }
}

void initMissionRandom(void) {
    seedRng();
    clearRadarPanel();
    frameTick = randomRange(0x1000) & 0x7ff8;
    nightMode = (gameVars->theater == THEATER_DESERT_STORM ? 5 : 9) < randomRange(0x10);
    if (nightMode && dacSupported) {
        setupDac();
    }
    missionFrameTick = 0;
}

void resupplyAircraft() {
    int16 i;

    gunDamageTally = playerDamageMask = 0;
    for (i = 0; i < 3; i++) {
        weaponSlots[i].weaponIdx = commonInfo->weaponType[i];
        weaponSlots[i].ammo = commonInfo->weaponCount[i];
    }
    gunAmmo = FULL_GUN_AMMO;
    fuelRemaining = FULL_FUEL;
    decoyCount[DECOY_CHAFF] = 18;
    decoyCount[DECOY_FLARE] = 12;
    drawWeaponAmmo();
    drawFuelGauge();
    drawThrottleGauge();
}

void drawWeaponAmmo() {
    int16 x, i;

    if (cockpitVisible == 0) {
        return;
    }
    for (i = 0; i < 3; i++) {
        setDrawColor(COLOR_BLACK);
        x = ammoCountX[i];
        fillRectBoth(x - 1, 190, x + 2, 194);
        drawNumber(weaponSlots[i].ammo, x, 190, COLOR_LIGHTRED);
    }
}

/* weaponMarkerBoxX: 3 weapon-indicator box X-coordinates, read as weaponMarkerBoxX[weaponIdx]. */
extern const int16 weaponMarkerBoxX[3] = {76, 40, 115};

void drawWeaponSelectMarker(int16 weaponIdx) {
    if (cockpitVisible == 0) return;
    pageFront->color = COLOR_BLACK;
    drawScreenLineBothPages(weaponMarkerBoxX[weaponMarkerSel], 196, weaponMarkerBoxX[weaponMarkerSel] + 6, 196);
    pageFront->color = COLOR_LIGHTGRAY;
    drawScreenLineBothPages(weaponMarkerBoxX[weaponMarkerSel], 197, weaponMarkerBoxX[weaponMarkerSel] + 6, 197);
    pageFront->color = COLOR_LIGHTRED;
    drawScreenLineBothPages(weaponMarkerBoxX[weaponIdx], 196, weaponMarkerBoxX[weaponIdx] + 6, 196);
    pageFront->color = COLOR_RED;
    drawScreenLineBothPages(weaponMarkerBoxX[weaponIdx], 197, weaponMarkerBoxX[weaponIdx] + 6, 197);
    weaponMarkerSel = weaponIdx;
}

void finalizeMission(int outcome) {
    if (ejected != 0 && outcome != OUTCOME_SURVIVED) {
        return;
    }
    missionDoneSignal[0] = 1;
    commonInfo->missionOutcome = (int16)outcome;
    /* Landing type the debrief reads (1=crashed, 2=ejected, 3=landed). START
     * defaults it to 3, so crash/eject must be set or the debrief reports a landing. */
    if (ejected != 0) {
        commonInfo->landingType = LANDING_EJECTED;
    } else if (outcome == OUTCOME_SURVIVED) {
        commonInfo->landingType = LANDING_SAFE;
    } else {
        commonInfo->landingType = LANDING_CRASHED;
    }
    /* Debrief handoff. endbrui.c derives the map grid from worldX/worldY. */
    commonInfo->mapX = jetCoarsePosX;
    commonInfo->mapY = jetCoarsePosY;
    commonInfo->gunHits = gunDamageTally;
    commonInfo->weaponCount[WEAPONCOUNT_THREAT_RATING] = enemyThreatRating;
    commonInfo->weaponCount[WEAPONCOUNT_LOADS] = resupplyCount;
    logMissionEvent(EVENT_MISSION_START_END, 0);
}

void directorViewObject(int16 viewObj, uint16 priority) {
    if (priority > (uint16)directorMode) return;
    if (directorEventDeadline != -1) return;
    viewTargetRef = viewObj;
    setDirectorView(VIEW_MISSILE, directorMode == 1 ? 3 : 4);
}

void setDirectorView(ViewMode viewMode, int16 delay) {
    if (directorMode == 0) {
        return;
    }
    curViewNo = viewMode;
    directorEventDeadline = (int16)(delay * framesPerSecond + frameTick);
}

void pickDemoView(void) {
    int16 idx;

    if (directorEventDeadline != -1) {
        return;
    }
    autopilotAltitude = 500;
    directorMode = 2;
    switch (randomRange(3)) {
    case 0:
        idx = (int16)(randomRange(mapObjTotal - 3) + 3);
        viewTargetRef = idx + VIEWOBJ_TARGET;
        curViewNo = VIEW_MISSILE;
        buildTargetLabel(idx);
        showTopMessage(stringBuffer);
        break;
    case 1:
        do {
            idx = (int16)randomRange(mapPlanesNumber);
        } while (mapPlaneList[idx].speed == 0);
        viewTargetRef = idx + VIEWOBJ_AIRCRAFT;
        curViewNo = VIEW_MISSILE;
        msgSet(aircraftTypes[mapPlaneList[idx].spec].name);
        msgAdd(" on patrol");
        showTopMessage(stringBuffer);
        break;
    case 2:
        curViewNo = VIEW_EXT_FOLLOW;
        showTopMessage("F15 Strike Eagle");
        break;
    }
}

void logMissionEvent(int16 eventType, int16 eventArg) {
    if (eventCount >= 255) {
        return;
    }
    missionTrackRecords[eventCount].tick = missionFrameTick;
    missionTrackRecords[eventCount].mapCellX = (uint8)((uint16)jetCoarsePosX >> 7);
    missionTrackRecords[eventCount].mapCellY = (uint8)((uint16)jetCoarsePosY >> 7);
    missionTrackRecords[eventCount].type = (uint8)eventType;
    missionTrackRecords[eventCount].arg = (uint8)eventArg;
    eventCount++;
    missionTrackRecords[eventCount].type = 0;
}

void buildTargetLabel(int16 targetIdx) {
    msgSet(placeNames[(targetObjectTable[targetIdx].objectIdx) & OBJECT_ID_MASK]);
    if (strlen(placeNames[targetObjectTable[targetIdx].placeIdx])) {
        if (strlen(placeNames[(targetObjectTable[targetIdx].objectIdx) & OBJECT_ID_MASK])) {
            msgAdd(" at ");
        }
        msgAdd(placeNames[targetObjectTable[targetIdx].placeIdx]);
    }
    if ((int16)strlen(stringBuffer) > 25) {
        stringBuffer[24] = '.';
        stringBuffer[25] = 0;
    }
}

void loadMissionWorld() {
    int16 nameIdx, i;
    groundWreckageObjectShape[0] = (uint8)mapFormatNumber;
    waterWreckShape[0] = (uint8)((uint16)mapFormatNumber >> 8);
    escortAircraftSlot = stEscortAircraftSlot;
    placeNames[0] = worldStrBuf;
    nameIdx = 1;
    for (i = 0; i < WORLD_BUFSZ - 1; ++i) {
        if (worldStrBuf[i] == 0 && nameIdx < PLACE_NAME_COUNT) {
            placeNames[nameIdx++] = &worldStrBuf[i + 1];
        }
    }
    while (nameIdx < PLACE_NAME_COUNT) placeNames[nameIdx++] = &worldStrBuf[WORLD_BUFSZ - 1];
    if (gameVars->difficulty != DIFFICULTY_ROOKIE) {
        playerJetFinePosX = ((int32)(targetObjectTable[targetData[0].baseIdx].mapX) << WORLD_COORD_SHIFT) + 2;
        playerJetFinePosY = (MAP_SIZE - (int32)(targetObjectTable[targetData[0].baseIdx].mapY)) << WORLD_COORD_SHIFT;
    } else {
        playerJetFinePosX = ((int32)waypoints[WAYPT_START].mapX << WORLD_COORD_SHIFT) + 2;
        playerJetFinePosY = (MAP_SIZE - (int32)waypoints[WAYPT_START].mapY) << WORLD_COORD_SHIFT;
    }
    jetCoarsePosX = (int16)((playerJetFinePosX + 0x10) >> WORLD_COORD_SHIFT);
    jetCoarsePosY = (int16)(MAP_SIZE - ((playerJetFinePosY + 0x10) >> WORLD_COORD_SHIFT));
}

void installTargetPhotoModels() {
    int16 nameIdx, slot;

    nameIdx = (int16)regionShapeCount;
    for (slot = 0; slot < 2; slot++) {
        if (targetData[slot].missionCode >> 8 != 0) {
            placedTileResult = findNearestTileObject(
                (uint32)(uint16)targetObjectTable[targetData[slot].targetIdx].mapX << WORLD_COORD_SHIFT,
                (uint32)((MAP_SIZE - (uint32)(uint16)targetObjectTable[targetData[slot].targetIdx].mapY) << WORLD_COORD_SHIFT));
            if (placedTileResult != 0) {
                unitSideTable[nameIdx] = unitSideTable[placedTileResult->id];
                /* The pool has no room to spare; cut the name off at its end. */
                char *name = placeNames[nameIdx];
                char *lastByte = worldStrBuf + WORLD_BUFSZ - 1;
                size_t length = strlen(placeNames[placedTileResult->id]);
                if (length > (size_t)(lastByte - name)) length = lastByte - name;
                memmove(name, placeNames[placedTileResult->id], length);
                name[length] = 0;
                placeNames[nameIdx + 1] = name + length < lastByte ? name + length + 1 : lastByte;
                replaceTileObject(placedTileResult, (int16)shapeDataOffset(nameIdx + SHAPEF_REGION), (char)(nameIdx + SHAPEF_REGION));
            }
            targetObjectTable[targetData[slot].targetIdx].objectIdx = nameIdx + SHAPEF_REGION;
            nameIdx++;
        }
    }
    render3DTiles = 0;
}
