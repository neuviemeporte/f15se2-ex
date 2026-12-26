#include "eg3dmap.h"
#include "eg3dview.h"
#include "egcode.h"
#include "egcombat.h"
#include "egdata.h"
#include "egflight.h"
#include "egframe.h"
#include "worldxfer.h"
#include "egkeys.h"
#include "egmath.h"
#include "egmsg.h"
#include "egtacmap.h"
#include "egtarget.h"
#include "egthreat.h"
#include "egtypes.h"
#include "egui.h"
#include "offsets.h"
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
void updateFrame(void);
void dispatchKeyScancode();
void tickMessageTimers();
void updateBulletsAndFire();
void updateTracerParticles();
void applyGravityFall();
void initFrameRandom();
void generateRandomRadioMessage();
void findWaypointFeatures();
void moveStuff();
void moveNearFar(void *nearPtr, int16 count);
int16 setCommWorldbufPtr();

/* Easy missions start in the air with targets ahead; most theaters add one fighter. */
static void placeStartingAircraft(void) {
    int16 i;

    if (g_difficulty == DIFFICULTY_ROOKIE || g_autopilotEngaged != 0) {
        g_takeoffNorthDir = ((uint16)(g_playerMapY - waypoints[1].mapY) < 0x8000u) ? 1 : -1;
        g_altitude = 2000;
        g_velocity = 8100;
        g_setThrust = 100;
        UpdateThrottleState();
        *(char *)&g_playerPlaneFlags |= PLAYERF_GEAR_UP;
        *(char *)&g_playerPlaneFlags &= ~PLAYERF_BRAKES;
        if (gameData->totalScore == 0 && gameData->theater != THEATER_DESERT_STORM) {
            for (i = 0; i < g_mapPlaneCount - 4; i++) {
                if ((i & 1) == 0) {
                    g_simObjects[i].flags.b[0] |= AIRCRAFTF_PRESENT;
                    g_simObjects[i].alt = 2200;
                    g_simObjects[i].speed = 300;
                    g_simObjects[i].posX = (uint16)(i * 12 + g_playerMapX - 36);
                    g_simObjects[i].posY = (uint16)(g_playerMapY - (i * 0x20 + 150) * g_takeoffNorthDir);
                    g_simObjects[i].worldX = (int32)g_simObjects[i].posX * 32;
                    g_simObjects[i].worldY = (int32)g_simObjects[i].posY * 32;
                    g_simObjects[i].heading.w = (int16)(g_ourHead + 0x8000);
                }
            }
        }
    }
    if (gameData->theater != THEATER_DESERT_STORM) {
        g_simObjects[1].flags.b[0] |= AIRCRAFTF_PRESENT;
        g_simObjects[1].alt = 2100;
        g_simObjects[1].speed = 700;
        g_simObjects[1].posX = g_playerMapX;
        g_simObjects[1].posY = (uint16)(80 * g_takeoffNorthDir + g_playerMapY);
        g_simObjects[1].worldX = (int32)g_simObjects[1].posX * 32;
        g_simObjects[1].worldY = (int32)g_simObjects[1].posY * 32;
        g_simObjects[1].heading.w = g_ourHead;
    }
}

/* Per-mission setup, run once on the first step after stepFlightModel() placed the aircraft. */
static void initMissionState(void) {
    int16 tmp;

    g_playerPlaneFlags = 0;
    if (gameData->difficulty == DIFFICULTY_DEMO) {
        gameData->difficulty = DIFFICULTY_VETERAN;
        g_autopilotEngaged = 1;
        g_playerPlaneFlags |= PLAYERF_TRAINING;
        *(char far *)&commData->trainingFlag |= 1;
    }
    findWaypointFeatures();
    g_threatActiveTimer = 0;
    g_scopeSweepTimer = 1;
    g_airTargetLock = g_groundTargetLock = -1;
    g_fireCooldown = g_bombDamageMask = missileSpecIndex = g_autopilotAltitude = waypointIndex = g_unusedWaypointTail = 0;
    g_landingBaseIndex = g_unusedEventHist0 = g_unusedEventHist1 = g_unusedEventHist2 = (int8)(g_halfScaleRender = 0);
    g_threatRefX = g_threatRefY = g_threatRefZ = 0;
    g_prevThreatIndex = g_smokeSourceIdx = -1;
    g_fuelRemaining = 10000;
    g_gunHits = 0;
    waypointIndex = 1;
    g_currentWeaponType = WEAPONTYPE_AIR_TO_AIR;
    drawWeaponSelectMarker(0);
    g_frameTimingAccum = 12;
    /* Render/sim decoupled: pin max sim precision instead of letting the
     * governor ramp 4->15. The sim steps fixed-rate (gameMainLoop) and the
     * mission clock stays 1 Hz at any scaling, so 15 is just the best
     * physics resolution. ALT+A "ACCEL" now speeds the sim via the wall-clock
     * step rate (egsys.c), not by lowering this. */
    g_frameRateScaling = 15;
    recalcTimeScale();
    g_mapZoomLevel = 1;
    g_radarScopeRange = 1;
    tmp = g_takeoffNorthDir = (gameData->theater == THEATER_DESERT_STORM) ? 1 : (gameData->theater & 1) ? 1
                                                                                                        : -1;

    if (((g_mapTargets[g_targetSlots[0].viewIndex].flags) & TARGETF_CARRIER) != 0) {
        g_playerWorldX -= (int32)(tmp * 0x80);
        *(char *)&g_playerPlaneFlags |= PLAYERF_BRAKES;
    } else {
        g_playerWorldY -= (int32)(1800 * g_takeoffNorthDir);
    }
    initFrameRandom();
    appendMapEvent(8, 0);
    initTacMapView();
    switchIndicatorColor(3, 10);
    setActivePanel(PANEL_TRACKCAM);
    g_groundTargetLock = g_airTargetLock = -1;
    g_difficultyTier = 2;
    g_difficulty = gameData->difficulty;
    gameData->flightRealism = 1;
    g_detailLevel = commData->setupDetail;
    setupLodDistances();
    commData->landingType = 1;
    g_gunAmmo = 1000;
    placeStartingAircraft();
    g_takeoffNorthDir = tmp;
    initWeaponLoadout();
    g_initPhase = 2;
    gfx_flipPage();
    g_finalThreatScore = computeThreatScore();
}

static void keepPlayerOnMap(void) {
    uint16 val;

    val = clampRange(g_playerMapX, 0x100, 0x7e00);
    if (val != g_playerMapX) {
        g_playerMapX = val;
        g_playerWorldX = (int32)val << 5;
    }
    val = clampRange(g_playerMapY, 0x200, 0x7d00);
    if (val != g_playerMapY) {
        g_playerMapY = val;
        g_playerWorldY = (int32)(0x8000 - g_playerMapY) << 5;
    }
}

static void updatePlayerMapMarker(void) {
    uint16 val;
    uint16 screenY;

    if (objectToScreen(g_playerMapX, g_playerMapY, (int16 *)&val, (int16 *)&screenY) != 0) {
        /* Software retained-page patch: erase last frame's player blip from the cached
         * map and stamp the new one. On GL renderTacMapOverlay re-emits the whole map
         * (incl. the blip) immediately every frame, so this bake is redundant — and
         * skipping it keeps the moving blip from dirtying the cached page texture. */
        if (!r2d_hasNativeOverlay()) {
            gfx_restoreFromImage(g_eg2dBacking, 0, val - 3, screenY - 3, val - 3, screenY - 3, 6, 6);
            blitSprite(val - 1, screenY - 1, ((g_ourHead + 0x1000) >> 0xd & 7) * 4 + 164, 4, 4, 4, 0);
        }
        if (((int16)val < 32 || (int16)val > 88 || (int16)screenY < 118 || (int16)screenY > 162) && g_mapZoomLevel > 2) {
            g_mapZoomLevel--;
            redrawTacMap(g_playerMapX, g_playerMapY);
        }
    } else {
        redrawTacMap(g_playerMapX, g_playerMapY);
    }
}

/* Pick the nearest friendly or neutral base as the landing waypoint. */
static void findLandingBase(void) {
    int16 tmp, i;

    g_prevThreatIndex = g_landingBaseIndex;
    g_friendlyBaseDistance = 0x7fff;
    for (i = 0; i < g_mapTargetCount; i++) {
        if ((g_mapTargets[i].flags & (TARGETF_AIRFIELD | TARGETF_CARRIER)) != 0 &&
            (g_mapTargets[i].flags & (TARGETF_NEUTRAL | TARGETF_FRIENDLY)) != 0 &&
            (g_mapTargets[i].flags & TARGETF_AIRSTRIP) == 0) {
            tmp = (int16)rangeApprox(g_playerMapX - g_mapTargets[i].mapX, g_playerMapY - g_mapTargets[i].mapY);
            if (tmp < g_friendlyBaseDistance) {
                g_friendlyBaseDistance = tmp;
                g_landingBaseIndex = i;
            }
        }
    }
    if (g_prevThreatIndex != g_landingBaseIndex) {
        g_targetSlots[1].viewIndex = g_landingBaseIndex;
        waypoints[3].mapX = g_mapTargets[g_landingBaseIndex].mapX;
        waypoints[3].mapY = g_mapTargets[g_landingBaseIndex].mapY;
    }
}

/* Populate a newly chosen landing base: two patrol slots and two parked aircraft. */
static void parkBaseAircraft(void) {
    int16 i, objIdx;

    for (i = 1; i <= 2; i++) {
        g_simObjects[g_mapPlaneCount - i].flags.b[0] &= ~AIRCRAFTF_PRESENT;
        g_simObjects[g_mapPlaneCount - i].spec = g_mapTargets[g_landingBaseIndex].flags & TARGETF_FRIENDLY ? 13 : 0;
        if (g_mapTargets[g_landingBaseIndex].flags & TARGETF_NEUTRAL) {
            g_simObjects[g_mapPlaneCount - i].spec = 18;
        }
        g_simObjects[g_mapPlaneCount - i].objType = g_landingBaseIndex;
    }
    for (i = 3; i <= 4; i++) {
        objIdx = g_mapPlaneCount - i;
        g_simObjects[objIdx].flags.b[0] |= AIRCRAFTF_PRESENT;
        g_simObjects[objIdx].posX = g_mapTargets[g_landingBaseIndex].mapX;
        g_simObjects[objIdx].posY = g_mapTargets[g_landingBaseIndex].mapY;
        if ((g_mapTargets[g_landingBaseIndex].flags & TARGETF_CARRIER) != 0) {
            g_simObjects[objIdx].posX = (uint16)(g_simObjects[objIdx].posX + (g_takeoffNorthDir * 5));
            g_simObjects[objIdx].posY = (uint16)(g_simObjects[objIdx].posY + ((i & 1) * g_takeoffNorthDir * 0x10));
            g_simObjects[objIdx].alt = 132;
        } else {
            g_simObjects[objIdx].posX += 10;
            g_simObjects[objIdx].posY = (uint16)(g_simObjects[objIdx].posY + (((i + g_landingBaseIndex) & 3) * 0x10));
            g_simObjects[objIdx].alt = 4;
        }
        g_simObjects[objIdx].worldX = (int32)g_simObjects[objIdx].posX << 5;
        g_simObjects[objIdx].worldY = (int32)g_simObjects[objIdx].posY << 5;
        g_simObjects[objIdx].heading.w = (int16)(-randomRange(0x4000));
        g_simObjects[objIdx].spec = g_mapTargets[g_landingBaseIndex].flags & TARGETF_FRIENDLY ? 8 : 11;
        if (g_mapTargets[g_landingBaseIndex].flags & TARGETF_NEUTRAL) {
            g_simObjects[objIdx].spec = 9;
        }
    }
}

/* Send up one of the landing base's patrol aircraft if its slot is free. */
static void launchBaseAircraft(void) {
    int16 objIdx;

    if ((g_mapTargets[g_landingBaseIndex].flags & TARGETF_AIRSTRIP) == 0) {
        objIdx = frameTick & 0x80 ? g_mapPlaneCount - 1 : g_mapPlaneCount - 2;
        if ((g_simObjects[objIdx].flags.b[0] & AIRCRAFTF_PRESENT) == 0) {
            spawnEnemyAircraft(objIdx, g_landingBaseIndex);
            g_simObjects[objIdx].flags.w = AIRCRAFTF_IN_USE | AIRCRAFTF_PRESENT | AIRCRAFTF_RETURNING | AIRCRAFTF_APPROACH;
            g_simObjects[objIdx].alt = 1000;
            g_simObjects[objIdx].speed = 250;
            g_simObjects[objIdx].worldY += g_takeoffNorthDir * 0x3000;
        }
    }
}

/* Stop the aircraft when it rolls over the wires on the carrier deck. */
static void catchArrestorWire(void) {
    if (g_playerViewAlt == 0x80 && g_knots > 0x50) {
        if ((uint16)(g_playerMapY - g_mapTargets[g_landingBaseIndex].mapY) * g_takeoffNorthDir >= 0x10 && (uint16)(g_playerMapY - g_mapTargets[g_landingBaseIndex].mapY) * g_takeoffNorthDir <= 0x14) {
            if (abs((int16)(g_ourHead - ((1 - g_takeoffNorthDir) << 0xe))) < 0x2000) {
                g_autoCrashDive = 1;
                makeSound(SOUND_DECOY, 2);
            }
        }
    }
}

/* Stopped at a friendly base: end the mission if both targets are done, else rearm. */
static void completeLanding(void) {
    g_gearDownArmed = 1;
    g_landingDoneFlag = 1;
    if (g_landingTimer++ == 1) {
        hudMessage("Safe Landing");
        g_autopilotAltitude = 0;
        g_autoLandingActive = 0;
        playVoiceCue(4);
    }
    if ((g_playerPlaneFlags & (PLAYERF_SECONDARY_DONE | PLAYERF_PRIMARY_DONE)) == (PLAYERF_SECONDARY_DONE | PLAYERF_PRIMARY_DONE)) {
        if (g_landingTimer > g_frameRateScaling) {
            finalizeMission(0);
        }
    } else {
        if (g_landingTimer == 2) {
            g_resupplyCount++;
            appendMapEvent(10, g_landingBaseIndex);
        }
        if (g_landingTimer > g_frameRateScaling) {
            initWeaponLoadout();
            if (frameTick & 8) {
                hudMessage("Ready for takeoff");
            } else {
                hudMessage("Weapons replenished");
            }
        }
    }
}

/* Rookie landing help: glide the aircraft onto the base. */
static void flyAutomaticLanding(void) {
    int16 i;

    if (abs(g_playerMapX - g_mapTargets[g_landingBaseIndex].mapX) < 0x10 && abs(g_playerMapY - g_mapTargets[g_landingBaseIndex].mapY) < 0x10) {
        g_altitude = 0;
        g_velocity = 0;
        g_setThrust = 0;
        g_playerWorldX = (int32)g_mapTargets[g_landingBaseIndex].mapX << 5;
        g_playerWorldY = (int32)(0x8000 - g_mapTargets[g_landingBaseIndex].mapY) << 5;
    } else {
        hudMessage("Automatic Landing Engaged");
        g_autoLandingActive = 1;
        i = g_frameRateScaling * 2;
        if (i > 14) {
            i = 14;
        }
        g_velocity = 5400;
        g_altitude -= (g_altitude - g_groundAltitude) / i;
        if (g_altitude < (unsigned)(g_groundAltitude + 5)) {
            g_altitude = g_groundAltitude + 5;
        }
        g_playerWorldX -= (g_playerWorldX - ((int32)g_mapTargets[g_landingBaseIndex].mapX << 5)) / (int32)i;
        g_playerWorldY -= (g_playerWorldY - ((int32)(0x8000 - g_mapTargets[g_landingBaseIndex].mapY) << 5)) / (int32)i;
    }
}

/* Runway or deck under the aircraft: ground height, landing corridor and landings. */
static void updateLanding(void) {
    if (g_friendlyBaseDistance < 0x200 || g_groundAltitude == g_playerViewAlt) {
        g_groundAltitude = 0;
        g_attackRangeX = 0xa0;
        g_attackRangeY = 0x800;
        if (g_mapTargets[g_landingBaseIndex].flags & TARGETF_AIRSTRIP) {
            g_attackRangeY = 0x400;
        }
        if (g_mapTargets[g_landingBaseIndex].flags & TARGETF_CARRIER) {
            g_groundAltitude = 0x80;
            g_attackRangeX = 0x100;
            g_attackRangeY = 0x3c0;
            catchArrestorWire();
        }
        if (gameData->flightRealism == 1) {
            g_attackRangeX += 0x100;
            g_attackRangeY += 0x200;
        }
        if (abs(g_playerMapX - g_mapTargets[g_landingBaseIndex].mapX) > (g_attackRangeX >> 5) ||
            (abs(g_playerMapY - g_mapTargets[g_landingBaseIndex].mapY) > (g_attackRangeY >> 5))) {
            g_groundAltitude = 0;
            g_inLandingCorridor = 0;
        } else {
            g_inLandingCorridor = 1;
            if ((g_knots <= 1) && ((frameTick & 7) == 0) && g_mapTargets[g_landingBaseIndex].flags & (TARGETF_NEUTRAL | TARGETF_FRIENDLY) && g_landingTimer != 0 && !(g_mapTargets[g_landingBaseIndex].flags & TARGETF_AIRSTRIP)) {
                completeLanding();
            }
        }
        if ((g_landingDoneFlag == 0) && (g_difficulty == DIFFICULTY_ROOKIE) && g_playerPlaneFlags & (PLAYERF_SECONDARY_DONE | PLAYERF_PRIMARY_DONE)) {
            flyAutomaticLanding();
        }
    } else {
        g_landingDoneFlag = 0;
        g_inLandingCorridor = 0;
    }
}

/* Hitting the ground outside a landing corridor. */
static void checkGroundCrash(void) {
    if (g_inLandingCorridor == 0) {
        if (g_playerViewAlt == 0) {
            if ((gameData->flightRealism != 0 || g_gunHits > 4 || g_fuelRemaining == 0) &&
                g_ejectState == 0 && g_knots > 50) {
                makeSound(SOUND_BIG_EXPLOSION, 2);
                setDrawColor(COLOR_BLACK);
                fillRectBoth(0, 0, 319, 199);
                waitFrameSync(120);
                finalizeMission(1);
            }
        } else {
            g_landingTimer = 1;
        }
    }
}

/* Flying into an object: a crash, or a bump upwards without realism. */
static void checkObjectCollision(void) {
    if (g_savedPosVisible != 0 && (g_viewMode & VIEWF_EXTERNAL) == 0) {
        if (gameData->flightRealism != 0 && g_altitude != 0) {
            makeSound(SOUND_BIG_EXPLOSION, 2);
            gfx_waitRetrace();
            waitFrameSync(120);
            finalizeMission(2);
        } else {
            g_altitude += 500;
            g_autopilotAltitude = 0;
        }
    }
}

/* Set g_enemyAlertFlag while a radar site or aircraft is about to fire. */
static void updateEnemyAlert(void) {
    int16 i;

    g_enemyAlertFlag = 0;
    for (i = 3; i < g_threatSiteCount; i++) {
        if (g_mapTargets[i].alertLevel > 0xc0 &&
            (g_mapTargets[i].flags & TARGETF_DESTROYED) == 0) {
            g_enemyAlertFlag++;
            break;
        }
    }
    for (i = 0; i < g_mapPlaneCount; i++) {
        if (g_simObjects[i].damage > 0xc0 &&
            (g_simObjects[i].flags.b[0] & AIRCRAFTF_PRESENT) != 0) {
            g_enemyAlertFlag++;
            break;
        }
    }
}

void updateFrame(void) {
    g_playerMapX = (int16)((g_playerWorldX + 0x10L) >> 5);
    g_playerMapY = (int16)(-((int16)((g_playerWorldY + 0x10L) >> 5) - 0x8000));

    if (g_initPhase == 1) {
        initMissionState();
    }

    keepPlayerOnMap();

    tickHitEffect();
    updateThreatSites();
    updateObjects();
    updateThreatTargeting();
    tickMessageTimers();
    updateBulletsAndFire();
    checkBulletHits();
    updateTracerParticles();
    applyGravityFall();

    updatePlayerMapMarker();

    g_unusedViewXSnap = g_playerMapX;
    g_unusedViewYSnap = g_playerMapY;

    if (frameTick == g_directorEventDeadline) {
        if (g_autopilotEngaged == 0) {
            g_viewMode = VIEW_COCKPIT;
        }
        g_directorEventDeadline = -1;
    }
    if (g_threatActiveTimer != 0) {
        g_threatActiveTimer--;
    }
    if (g_destroyedCueDeadline != 0 && frameTick == g_destroyedCueDeadline) {
        g_destroyedCueDeadline = 0;
        playVoiceCue(2);
    }

    if ((frameTick & 7) == 0) {
        findLandingBase();

        if (g_prevThreatIndex != g_landingBaseIndex && (g_mapTargets[g_landingBaseIndex].flags & TARGETF_AIRSTRIP) == 0) {
            parkBaseAircraft();
        }

        if ((frameTick & 0x7f) == 0) {
            launchBaseAircraft();
            g_unusedEventHist2 = g_unusedEventHist1;
            g_unusedEventHist1 = g_unusedEventHist0;
            g_unusedEventHist0 = 0;
        }
    }

    updateLanding();
    checkGroundCrash();
    checkObjectCollision();

    g_deckLandingAngle = (int16)((g_mapTargets[g_landingBaseIndex].flags & TARGETF_CARRIER && g_friendlyBaseDistance < 0x500) ? (((g_takeoffNorthDir << 8) / g_frameRateScaling) + g_deckLandingAngle) & 0xfff : 0);

    frameTick++;
    if (frameTick % g_frameRateScaling == 0) {
        g_missionTick++;
        if ((g_missionTick & 0x1f) == 0) {
            appendMapEvent(9, 0);
        }
        if (g_missionTick == 1) {
            playVoiceCue(0);
            updateEngineSound();
        }
        if (g_autopilotEngaged != 0 && (g_missionTick & 3) == 0) {
            generateRandomRadioMessage();
        }
    }

    if (++g_frameRateAccum >= g_frameRateScaling * 4) {
        /* Render/sim decoupled: the adaptive frame governor (which rescaled
         * g_frameRateScaling and added sleep ticks to throttle the loop) is
         * retired — the sim now steps fixed-rate in gameMainLoop. Keep the
         * jiffies debug readout and the periodic enemy-alert scan. */
        g_jiffiesPerFrame = g_frameTimingAccum / g_frameRateScaling;
        g_frameRateAccum = g_frameTimingAccum = 0;
        updateEnemyAlert();
    }
    dispatchKeyScancode();

    /* After the keys, so a requested target is resolved before anything draws it. */
    selectGroundTarget();
    selectAirTarget();
}

void dispatchKeyScancode(void) {
    keyDispatch(keyScancode);
}

void countermeasures(int16 eventType) {
    const char *name = "";
    int16 i, slot;

    slot = -1;
    if ((g_decoyCount[eventType])-- <= 0) {
        g_decoyCount[eventType] = 0;
        hudMessage("Stores exhausted");
    } else {
        for (i = 1; i < 4; i++) {
            if (mapEvents[i].ttl == 0)
                slot = i;
        }
        if (slot != -1) {
            mapEvents[slot].mapX = g_playerMapX;
            mapEvents[slot].mapY = g_playerMapY;
            mapEvents[slot].type = eventType;
            mapEvents[slot].ttl =
                (int16)(-(g_difficulty * 3 - 15) * g_frameRateScaling);
            switch (eventType) {
            case DECOY_FLARE:
                name = "Flare";
                break;
            case DECOY_CHAFF:
                name = "Chaff";
                break;
            }
            msgSet(name);
            msgAdd(" released");
            hudMessage(strBuf);
            msgSet(name);
            msgAdd(":");
            msgAddInt(g_decoyCount[eventType]);
            setTimedMessage(strBuf);
        }
        makeSound(SOUND_DECOY, 2);
    }
}

void tickMessageTimers(void) {
    int16 i;
    for (i = 0; i < 4; i++) {
        if (mapEvents[i].ttl != 0) {
            (mapEvents[i].ttl)--;
            if (mapEvents[i].ttl == 0) {
                mapEvents[i].type = 0;
            }
        }
    }
}

void updateBulletsAndFire(void) {
    int16 firing, mag, yaw, pitch, i, slot;

    for (i = 0; i < g_bulletTrackCount + 4; i++) {
        if (bulletTracks[i].posX != 0) {
            bulletTracks[i].posX = (bulletTracks[i].posX + bulletTracks[i].velX) & BULLET_FINE_MASK;
            bulletTracks[i].posY = (bulletTracks[i].posY + bulletTracks[i].velY) & BULLET_FINE_MASK;
            bulletTracks[i].alt += bulletTracks[i].velZ;
        }
    }
    if (!(frameTick & 1)) {
        return;
    }
    slot = (int16)((frameTick >> 1) % g_bulletTrackCount);
    firing = readAxisInput(0);
    if (!firing) goto no_fire;
    if (g_gunAmmo <= 0) goto no_fire;
    if (g_ejectState != 0) goto no_fire;
    g_gunAmmo = clampRange((int16)(g_gunAmmo - 40 / g_frameRateScaling), 0, 1000);
    makeSound(SOUND_GUN, 2);
    /* Round leaves the barrel along the airframe axis plus the M61's dispersion
     * cone; magnitude in fine units per step (the original 186 coarse/s). */
    yaw = (int16)g_ourHead + gunSpreadAngle();
    pitch = (int16)g_ourPitch + gunSpreadAngle();
    mag = (int16)((186 << 5) / g_frameRateScaling);
    bulletTracks[slot].velZ = sinMul(pitch, mag);
    mag = cosMul(pitch, mag);
    bulletTracks[slot].velX = sinMul(yaw, mag);
    bulletTracks[slot].velY = -cosMul(yaw, mag);
    bulletTracks[slot].posX = (g_playerWorldX + bulletTracks[slot].velX) & BULLET_FINE_MASK;
    bulletTracks[slot].posY = (0x100000L - g_playerWorldY + bulletTracks[slot].velY) & BULLET_FINE_MASK;
    bulletTracks[slot].alt = bulletTracks[slot].velZ + g_playerViewAlt - 2;
    g_gunFiredFlag = 1;
    goto done_fire;
no_fire:
    bulletTracks[slot].posX = 0;
    g_gunFiredFlag = 0;
done_fire:
    if (firing) {
        msgSet("GUN:");
        msgAddInt(g_gunAmmo);
        setTimedMessage(strBuf);
    }
}

void updateTracerParticles() {
    int16 i, slot;

    if (g_smokeSourceIdx != -1) {
        for (i = 0; i < 8; i++) {
            g_particles[i].alt += 10;
            g_particles[i].posY = (int16)(g_particles[i].posY + (g_particles[i].alt >> 9));
            *(((char *)&g_particles[i].spin) + 1) += 6;
        }
        if (!((char)frameTick & 0x0f)) {
            slot = (frameTick >> 4) & 7;
            g_particles[slot].posX = g_mapTargets[g_smokeSourceIdx].mapX;
            g_particles[slot].posY = g_mapTargets[g_smokeSourceIdx].mapY;
            g_particles[slot].alt = 0x80;
            g_particles[slot].spin = (int16)(randomRange(0x100) << 8);
            g_smokeParticleSlot = slot;
        }
    }
}

void applyGravityFall() {
    if (g_wreckAlt > 0) {
        if (g_wreckFallVel > -16) {
            g_wreckFallVel -= 12;
        }
        g_wreckAlt += g_wreckFallVel;
    }
}

void initFrameRandom(void) {
    int16 seedSum;

    seedRng();
    clearStatusPanel();
    frameTick = randomRange(0x1000) & 0x7ff8;
    seedSum = g_targetSlots[0].seedNoise + g_targetSlots[1].seedNoise;
    g_nightMode = (gameData->theater == THEATER_DESERT_STORM ? 5 : 9) < randomRange(0x10);
    if (g_nightMode && g_dacSupported) {
        setupDac();
    }
    g_unusedFrameVal = (int16)((seedSum & 0xF) << 8);
    g_missionTick = 0;
}

void resetSimObjectLocks() {
    g_trackedEnemyIdx = -1;
}

void initWeaponLoadout() {
    int16 i;

    i = g_gunHits = g_bombDamageMask = 0;
    for (; i < 3; i++) {
        missleSpec[i].weaponIdx = commData->weaponType[i];
        missleSpec[i].ammo = commData->weaponCount[i];
    }
    g_gunAmmo = 1000;
    g_fuelRemaining = 10000;
    g_decoyCount[DECOY_CHAFF] = 18;
    g_decoyCount[DECOY_FLARE] = 12;
    drawWeaponAmmo();
    drawFuelGauge();
    UpdateThrottleState();
}

void drawWeaponAmmo() {
    int16 x, i;

    if (g_hudVisible == 0) {
        return;
    }
    for (i = 0; i < 3; i++) {
        setDrawColor(COLOR_BLACK);
        x = g_tacmapIndicators[i];
        fillRectBoth(x - 1, 190, x + 2, 194);
        drawNumber(missleSpec[i].ammo, x, 190, 0x0c);
    }
}

void drawWeaponSelectMarker(int16 weaponIdx) {
    if (g_hudVisible == 0) return;
    g_pageFront[2] = 0;
    drawFullscreenLine(g_weaponMarkerBoxX[g_weaponMarkerSel], 196, g_weaponMarkerBoxX[g_weaponMarkerSel] + 6, 196);
    g_pageFront[2] = 7;
    drawFullscreenLine(g_weaponMarkerBoxX[g_weaponMarkerSel], 197, g_weaponMarkerBoxX[g_weaponMarkerSel] + 6, 197);
    g_pageFront[2] = 0x0c;
    drawFullscreenLine(g_weaponMarkerBoxX[weaponIdx], 196, g_weaponMarkerBoxX[weaponIdx] + 6, 196);
    g_pageFront[2] = 4;
    drawFullscreenLine(g_weaponMarkerBoxX[weaponIdx], 197, g_weaponMarkerBoxX[weaponIdx] + 6, 197);
    g_weaponMarkerSel = weaponIdx;
}

void finalizeMission(int outcome) {
    if (g_ejectState != 0 && outcome != 0) {
        return;
    }
    g_missionEndedFlag[0] = 1;
    commData->bailoutSurvived = (int16)outcome;
    /* Landing type the debrief reads (1=crashed, 2=ejected, 3=landed). START
     * defaults it to 3, so crash/eject must be set or the debrief reports a landing. */
    if (g_ejectState != 0) {
        commData->landingType = 2;
    } else if (outcome == 0) {
        commData->landingType = 3;
    } else {
        commData->landingType = 1;
    }
    /* Debrief handoff. enbrief.c derives the map grid from worldX/worldY. */
    commData->worldX = g_playerMapX;
    commData->worldY = g_playerMapY;
    commData->weaponCount[0] = g_finalThreatScore;
    commData->weaponCount[1] = g_resupplyCount;
    commData->gunHits = g_gunHits;
    appendMapEvent(8, 0);
}

void scheduleEventCheck(int16 eventObjIdx, uint16 priority) {
    if (priority > (uint16)g_directorMode) return;
    if (g_directorEventDeadline != -1) return;
    g_viewTargetObj = eventObjIdx;
    scheduleTimedEvent(VIEW_MISSILE, g_directorMode == 1 ? 3 : 4);
}

void scheduleTimedEvent(ViewMode viewMode, int16 delay) {
    if (g_directorMode == 0) {
        return;
    }
    g_viewMode = viewMode;
    g_directorEventDeadline = (int16)(delay * g_frameRateScaling + frameTick);
}

void generateRandomRadioMessage(void) {
    int16 idx;

    if (g_directorEventDeadline != -1) {
        return;
    }
    g_autopilotAltitude = 500;
    g_directorMode = 2;
    switch (randomRange(3)) {
    case 0:
        idx = (int16)(randomRange(g_mapTargetCount - 3) + 3);
        g_viewTargetObj = idx + VIEWOBJ_TARGET;
        g_viewMode = VIEW_MISSILE;
        placeString(idx);
        hudMessage(strBuf);
        break;
    case 1:
        do {
            idx = (int16)randomRange(g_mapPlaneCount);
        } while (g_simObjects[idx].speed == 0);
        g_viewTargetObj = idx + VIEWOBJ_AIRCRAFT;
        g_viewMode = VIEW_MISSILE;
        msgSet(aircraftTypes[g_simObjects[idx].spec].name);
        msgAdd(" on patrol");
        hudMessage(strBuf);
        break;
    case 2:
        g_viewMode = VIEW_EXT_FOLLOW;
        hudMessage("F15 Strike Eagle");
        break;
    }
}

void appendMapEvent(int16 eventType, int16 eventArg) {
    if (g_eventLogCount >= 255) {
        return;
    }
    g_replayLog.events[g_eventLogCount].coord = g_missionTick;
    g_replayLog.events[g_eventLogCount].screenX = (uint8)((uint16)g_playerMapX >> 7);
    g_replayLog.events[g_eventLogCount].screenY = (uint8)((uint16)g_playerMapY >> 7);
    g_replayLog.events[g_eventLogCount].type = (uint8)eventType;
    g_replayLog.events[g_eventLogCount].arg = (uint8)eventArg;
    g_eventLogCount++;
    g_replayLog.events[g_eventLogCount].type = 0;
}

void placeString(int16 waypointIdx) {
    msgSet(g_targetNameTable[(g_mapTargets[waypointIdx].nameIndex) & 0x7f]);
    if (strlen(g_targetNameTable[g_mapTargets[waypointIdx].placeIndex])) {
        if (strlen(g_targetNameTable[(g_mapTargets[waypointIdx].nameIndex) & 0x7f])) {
            msgAdd(" at ");
        }
        msgAdd(g_targetNameTable[g_mapTargets[waypointIdx].placeIndex]);
    }
    if ((int16)strlen(strBuf) > 25) {
        strBuf[24] = '.';
        strBuf[25] = 0;
    }
}

void initMissionStrings() {
    int16 nameIdx, i;
    worldImportToEgame();
    g_targetNameTable[0] = g_stringPool;
    nameIdx = 1;
    for (i = 0; i < WORLD_BUFSZ - 1; ++i) {
        if (g_stringPool[i] == 0 && nameIdx < WORLD_NAME_COUNT) {
            g_targetNameTable[nameIdx++] = &g_stringPool[i + 1];
        }
    }
    while (nameIdx < WORLD_NAME_COUNT) g_targetNameTable[nameIdx++] = &g_stringPool[WORLD_BUFSZ - 1];
    if (gameData->difficulty != DIFFICULTY_ROOKIE) { // 1e6c
        g_playerWorldX = ((int32)(g_mapTargets[g_targetSlots[0].viewIndex].mapX) << 5) + 2;
        g_playerWorldY = (0x8000 - (int32)(g_mapTargets[g_targetSlots[0].viewIndex].mapY)) << 5;
    } else {
        g_playerWorldX = ((int32)waypoints[0].mapX << 5) + 2;
        g_playerWorldY = (0x8000 - (int32)waypoints[0].mapY) << 5;
    }
    g_playerMapX = (int16)((g_playerWorldX + 0x10) >> 5);
    g_playerMapY = (int16)(0x8000 - ((g_playerWorldY + 0x10) >> 5));
}

void findWaypointFeatures() {
    int16 nameIdx, slot;

    nameIdx = (int16)size3d3;
    for (slot = 0; slot < 2; slot++) {
        if (g_targetSlots[slot].flags >> 8 != 0) {
            g_nearestTileObj = findNearestTileObject(
                (uint32)(uint16)g_mapTargets[g_targetSlots[slot].targetIndex].mapX << 5,
                (uint32)((0x8000L - (uint32)(uint16)g_mapTargets[g_targetSlots[slot].targetIndex].mapY) << 5));
            if (g_nearestTileObj != 0) {
                g_unitSideTable[nameIdx] = g_unitSideTable[g_nearestTileObj->id];
                /* The pool has no room to spare; cut the name off at its end. */
                char *name = g_targetNameTable[nameIdx];
                char *lastByte = g_stringPool + WORLD_BUFSZ - 1;
                size_t length = strlen(g_targetNameTable[g_nearestTileObj->id]);
                if (length > (size_t)(lastByte - name)) length = lastByte - name;
                memmove(name, g_targetNameTable[g_nearestTileObj->id], length);
                name[length] = 0;
                g_targetNameTable[nameIdx + 1] = name + length < lastByte ? name + length + 1 : lastByte;
                addTileEntry(g_nearestTileObj, (int16)shapeDataOffset(nameIdx + 0x100), (char)(nameIdx + 0x100));
            }
            g_mapTargets[g_targetSlots[slot].targetIndex].nameIndex = nameIdx + 0x100;
            nameIdx++;
        }
    }
    g_render3DTiles = 0;
}
