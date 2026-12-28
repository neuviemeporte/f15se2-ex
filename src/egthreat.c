/* egthreat.c - enemy radar and missile sites, and enemy aircraft: detection, tracking, flying and launching */
#include "egcombat.h"
#include "egdata.h"
#include "egframe.h"
#include "egkeys.h"
#include "egmath.h"
#include "egmsg.h"
#include "egdraw.h"
#include "egtacmap.h"
#include "egthreat.h"
#include "egtypes.h"
#include "egscope.h"
#include "log.h"
#include "const.h"
#include "comm.h"

#include <dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Private helpers for this translation unit. */
void updateSiteTracking(int16 targetIdx);
void updateAircraftTracking(int16 objIdx);

int16 planeSpec = 0;

void updateThreatSites() {
    int16 arcRange, siteIdx;

    if (scopeSweepTimer == 0 && cockpitVisible != 0 && leftScreenDisplayState == MAPMODE_MAP) {
        restoreMapPanelBothPages();
        scopeArcStartEdge = 0;
        scopeArcEndsAt = 0x100;
    }

    for (siteIdx = 0; siteIdx < threatObjCount; siteIdx++) {
        if (targetObjectTable[siteIdx].threatType != 0 &&
            !(targetObjectTable[siteIdx].flags & TARGETF_DESTROYED) &&
            ((siteIdx * (frameTick >> 10) * 7 & 7) <= 7 ||
             targetObjectTable[siteIdx].alertLevel != 0 ||
             (targetObjectTable[siteIdx].flags & TARGETF_NEUTRAL) != 0)) {
            targetObjectTable[siteIdx].timer -= 1;
            if (targetObjectTable[siteIdx].timer <= 0) {
                targetObjectTable[siteIdx].timer =
                    (int16)((framesPerSecond << 8) /
                                ((targetObjectTable[siteIdx].alertLevel >> 3) + 0x20) +
                            siteIdx / 2);
            }
            if (targetObjectTable[siteIdx].timer == 4 && scopeSweepTimer < 0) {
                updateSiteTracking(siteIdx);
                targetObjectTable[siteIdx].flags |= TARGETF_UNUSED_SWEEP;
            }
        } else {
            targetObjectTable[siteIdx].flags &= ~TARGETF_UNUSED_SWEEP;
        }
    }

    if (leftScreenDisplayState == MAPMODE_MAP && scopeSweepTimer > 0 && cockpitVisible != 0 && scopePingDist > 1) {
        if (graphicsDetails != DETAIL_LOW) {
            restoreMapPanelActivePage();
            arcRange = (int16)((int16)((int32)clampRange(framesPerSecond - scopeSweepTimer, 1, framesPerSecond) * (int32)scopePingDist / (int32)framesPerSecond) << 6);
        } else {
            arcRange = (int16)(scopePingDist << 6);
            scopePingDist = 0;
        }
        if (arcLabelTarget >= 0) {
            drawMapRangeArc(targetObjectTable[arcLabelTarget].mapX,
                            targetObjectTable[arcLabelTarget].mapY,
                            arcRange, arcLineColor, siteIsRadar,
                            scopeArcStartEdge, scopeArcEndsAt);
        }
    }

    scopeSweepTimer--;
}

void updateSiteTracking(int16 targetIdx) {
    int16 sectorHeading[11];
    uint16 siteRange[4];
    int16 clampedRange, threatType;
    int16 score, missileIdx;

    threatType = targetObjectTable[targetIdx].threatType;
    score = computeDetectionRange(targetObjectTable[targetIdx].mapX, targetObjectTable[targetIdx].mapY, 0, threatType, sectorHeading, (int16 *)siteRange);
    radarPingColor = COLOR_BLACK;
    if (score > 0) {
        clampedRange = score;
        if (clampedRange > 99) {
            clampedRange = 99;
        }
        radarPingColor = COLOR_RED;
        if (score + threatScopeRange > 50) {
            radarPingColor = COLOR_LIGHTRED;
        }
        if (score + threatScopeRange > 100) {
            radarPingColor = COLOR_YELLOW;
        }
        scopePingDist = score;
        scopeSweepTimer = framesPerSecond;
        arcLabelTarget = targetIdx;
        siteIsRadar = threatTypes[threatType].flags & 1;
        if (targetObjectTable[targetIdx].alertLevel != 0) {
            scopeArcStartEdge = (sectorHeading[0] >> 8) - 0x20;
            scopeArcEndsAt = (sectorHeading[0] >> 8) + 0x20;
        }
        arcLineColor = radarPingColor;
        if (!(targetObjectTable[targetIdx].flags & TARGETF_UNUSED_REACHED)) {
            targetObjectTable[targetIdx].flags |= TARGETF_UNUSED_REACHED;
        }
    }
    if ((unsigned)score > siteRange[0]) {
        targetObjectTable[targetIdx].alertLevel = (int16)(targetObjectTable[targetIdx].alertLevel + ((difficultyTier + difficulty) * 32 + 32));
        if (targetObjectTable[targetIdx].alertLevel > ALERT_MAX) {
            targetObjectTable[targetIdx].alertLevel = ALERT_MAX;
        }
        if (!(targetObjectTable[targetIdx].flags & TARGETF_NEUTRAL) && decoys[0].ttl == 0 &&
            targetObjectTable[targetIdx].alertLevel > 0x7f) {
            raiseAlert();
        }
        if (pursuersNear <= difficulty &&
            targetObjectTable[targetIdx].alertLevel > ALERT_FIRE &&
            threatType != THREATTYPE_OTH &&
            nearestBaseRangeFound > 0x500 &&
            (uint16)(20 - difficulty * 3) < siteRange[0]) {
            if (targetObjectTable[targetIdx].alertLevel >= 250) {
                missileIdx = (int16)((difficulty != 0) ? targetIdx % difficulty : 0);
                if (projectiles[missileIdx].ttl == 0 && weaponSpecs[threatType].lockRange > siteRange[0]) {
                    projectiles[missileIdx].mapX = targetObjectTable[targetIdx].mapX + 8;
                    projectiles[missileIdx].mapY = targetObjectTable[targetIdx].mapY;
                    /* Seed the fine (mapX<<5) position so the first
                     * movement step (which derives mapX = fineX>>5)
                     * starts at the launcher, not a stale missileIdx value. */
                    projectiles[missileIdx].fineX = ((int32)(uint16)projectiles[missileIdx].mapX << WORLD_COORD_SHIFT) & 0x1FFFFF;
                    projectiles[missileIdx].fineY = ((int32)(uint16)projectiles[missileIdx].mapY << WORLD_COORD_SHIFT) & 0x1FFFFF;
                    projectiles[missileIdx].alt = 0;
                    projectiles[missileIdx].speed = 1;
                    projectiles[missileIdx].heading = sectorHeading[0];
                    projectiles[missileIdx].pitch = 0x4000;
                    projectiles[missileIdx].ttl = (int16)((((int32)weaponSpecs[threatType].lockRange << 3) * (int32)framesPerSecond) / (int32)(weaponSpecs[threatType].maxSpeed >> 6));
                    projectiles[missileIdx].specIdx = threatType;
                    projectiles[missileIdx].targetRef = targetIdx;

                    buildTargetLabel(targetIdx);
                    msgAdd(" firing ");
                    msgAdd(weaponSpecs[threatType].name);
                    showTopMessage(stringBuffer);
                    makeSound(SOUND_ENEMY_LAUNCH, 2);
                    directorViewObject(targetIdx + VIEWOBJ_TARGET, 2);
                }
            }
        }
        targetObjectTable[targetIdx].flags |= TARGETF_TRACKING;
    } else {
        targetObjectTable[targetIdx].flags &= ~TARGETF_TRACKING;
        targetObjectTable[targetIdx].alertLevel -= 0x10;
        if (targetObjectTable[targetIdx].alertLevel < 0) {
            targetObjectTable[targetIdx].alertLevel = 0;
        }
    }
}

int16 computeDetectionRange(int16 threatX, int16 threatY, int16 threatAlt, int16 threatType, int16 *outBearing, int16 *outRange) {
    int16 threatBearing, deltaX, mapDist, deltaY;
    uint16 score;

    if (threatType == 0 || threatType == -1) {
        return 0;
    }
    deltaX = jetCoarsePosX - threatX;
    deltaY = jetCoarsePosY - threatY;
    mapDist = (uint16)rangeApprox(deltaX, deltaY) >> 6;
    threatBearing = computeBearing(deltaX, (int16)(-deltaY));
    score = (uint16)((threatTypes[threatType].dangerTier + difficulty * 2 + 3) * threatTypes[threatType].lethality / 16);
    score = (uint16)(score * (((uint16)scaledAltitude >> 6) + 0x40) >> 7);
    *outBearing = threatBearing;
    *outRange = mapDist;
    return score;
}

void raiseAlert(void) {
    int16 siteIdx;
    alertTimer = alertStateFrames;
    if (decoys[0].ttl != 0) {
        aimPointX = decoys[0].mapX;
        aimPointY = decoys[0].mapY;
    } else {
        aimPointX = jetCoarsePosX;
        aimPointY = jetCoarsePosY;
    }
    aimPointZ = scaledAltitude;
    for (siteIdx = 0; siteIdx < firstBaseIndex; siteIdx++) {
        if (targetObjectTable[siteIdx].threatType != 0) {
            targetObjectTable[siteIdx].alertLevel = clampRange(targetObjectTable[siteIdx].alertLevel, (int16)(((difficulty + difficultyTier) << 4) - 16), ALERT_MAX);
        }
    }
}

int16 computeThreatScore(void) {
    int16 siteIdx, threatType, score;

    score = 0;
    for (siteIdx = 0; siteIdx < threatObjCount; siteIdx++) {
        threatType = targetObjectTable[siteIdx].threatType;
        if (threatType != 0) {
            score = (int16)(score + (threatTypes[threatType].lethality * threatTypes[threatType].dangerTier * (difficulty + 2) / 64));
        }
    }
    score /= 100;
    return score;
}

/* Patrol aircraft: head for a random target, preferably one in the player's direction. */
static void pickPatrolTarget(int16 planeIdx) {
    int16 leastScore, viewBearing, baseBearing, siteNum, tgtIdx;

    leastScore = 0x7fff;
    viewBearing = computeBearing((int16)(jetCoarsePosX - mapPlaneList[planeIdx].mapX),
                                 (int16)(mapPlaneList[planeIdx].mapY - jetCoarsePosY));
    for (siteNum = 0; siteNum < 8; siteNum++) {
        /* This can give mapObjTotal, one past the last target. */
        tgtIdx = (int16)(randomRange(mapObjTotal) + 1);
        if (!(targetObjectTable[tgtIdx].flags & TARGETF_FRIENDLY)) {
            baseBearing = computeBearing((int16)(targetObjectTable[tgtIdx].mapX - mapPlaneList[planeIdx].mapX),
                                         (int16)(mapPlaneList[planeIdx].mapY - targetObjectTable[tgtIdx].mapY));
            if (abs((int16)(viewBearing - baseBearing)) < leastScore) {
                leastScore = (int16)abs((int16)(viewBearing - baseBearing));
                mapPlaneList[planeIdx].destIdx = tgtIdx;
                if (0x4000 - difficulty * 0x1000 > leastScore) break;
            }
        }
    }
    if ((uint16)rangeApprox(jetCoarsePosX - mapPlaneList[planeIdx].mapX,
                            jetCoarsePosY - mapPlaneList[planeIdx].mapY) >>
            6 > 350 &&
        planeIdx != 0) {
        mapPlaneList[planeIdx].flags &= AIRCRAFTF_PERSISTENT;
        mapPlaneList[planeIdx].fuel = 0;
    }
}

struct Destination {
    int16 x, y, z;
};

/* Where the aircraft flies to. Returns what it is doing, FLIGHT_*. */
static int16 chooseDestination(int16 planeIdx, struct Destination *dest) {
    int16 tgtIdx, stationAngle, offsetX;

    if (mapPlaneList[planeIdx].flags & AIRCRAFTF_RETURNING) {
        tgtIdx = mapPlaneList[planeIdx].destIdx;
        dest->x = targetObjectTable[tgtIdx].mapX;
        if (mapPlaneList[planeIdx].flags & AIRCRAFTF_APPROACH) {
            offsetX = (int16)(mapPlaneList[planeIdx].mapX - dest->x);
            dest->y = targetObjectTable[tgtIdx].mapY;
            dest->x = (int16)(dest->x - offsetX * 2);
            /* The distance is added to the flags before the test, so an aircraft can get the height for a carrier at an
             * airbase, and the other way around. */
            dest->z = ((targetObjectTable[tgtIdx].flags + abs(offsetX)) & TARGETF_CARRIER)
                          ? CARRIER_DECK_ALTITUDE + 12
                          : 12;
        } else {
            dest->y = (int16)(targetObjectTable[tgtIdx].mapY + startYDirection * 0x500);
            dest->z = (int16)(rangeApprox(mapPlaneList[planeIdx].mapX - dest->x,
                                          mapPlaneList[planeIdx].mapY - dest->y) +
                              2000);
        }
        return FLIGHT_RETURN;
    }

    if (alertTimer != 0 && (!(mapPlaneList[planeIdx].flags & (AIRCRAFTF_AWACS | AIRCRAFTF_ESCORT)) || alertTimer > escortsAlertTimerFloor)) {
        if (decoys[0].ttl != 0) {
            dest->x = decoys[0].mapX;
            dest->y = decoys[0].mapY;
            dest->z = clampRange(scaledAltitude, 1000, 30000);
        } else {
            dest->x = aimPointX;
            dest->y = aimPointY;
            dest->z = aimPointZ;
        }
        return FLIGHT_ATTACK;
    }

    if ((mapPlaneList[planeIdx].flags & AIRCRAFTF_ESCORT) && escortAircraftSlot != -1) {
        stationAngle = (int16)((planeIdx & 7) * 0x800 + mapPlaneList[escortAircraftSlot].heading - 0x1800);
        dest->x = (int16)(sinMul(stationAngle, mapPlaneList[escortAircraftSlot].speed) +
                          mapPlaneList[escortAircraftSlot].mapX);
        dest->y = (int16)(mapPlaneList[escortAircraftSlot].mapY -
                          cosMul(stationAngle, mapPlaneList[escortAircraftSlot].speed));
        dest->z = (int16)(mapPlaneList[escortAircraftSlot].alt + (planeIdx & 7) * 0x40);
    } else {
        if (!((planeIdx * 8 + missionFrameTick) & 0xbf) &&
            !(mapPlaneList[planeIdx].flags & AIRCRAFTF_AWACS)) {
            pickPatrolTarget(planeIdx);
        }
        tgtIdx = mapPlaneList[planeIdx].destIdx;
        dest->x = targetObjectTable[tgtIdx].mapX;
        dest->y = targetObjectTable[tgtIdx].mapY;
        dest->z = clampRange(scaledAltitude + 1000, 5000, 20000);
    }
    if (mapPlaneList[planeIdx].flags & AIRCRAFTF_TRACKING) {
        dest->x = jetCoarsePosX;
        dest->y = jetCoarsePosY;
        dest->z = mapPlaneList[planeIdx].alt;
    }
    return FLIGHT_PATROL;
}

static void fireObjectGun(int16 planeIdx) {
    int16 trackSlot, vel, hdg;

    trackSlot = ((frameTick >> 2) & 3) + bulletEntryCount;
    /* Fine units per step + dispersion cone, like the player's
     * gun (the original 312 coarse/s). */
    vel = (int16)((312 << WORLD_COORD_SHIFT) / framesPerSecond);
    tracerTrailList[trackSlot].velZ = sinMul((int16)(-mapPlaneList[planeIdx].pitch + gunSpreadAngle()), vel);
    vel = cosMul(mapPlaneList[planeIdx].pitch, vel);
    hdg = mapPlaneList[planeIdx].heading + gunSpreadAngle();
    tracerTrailList[trackSlot].velX = sinMul(hdg, vel);
    tracerTrailList[trackSlot].velY = -cosMul(hdg, vel);
    tracerTrailList[trackSlot].posX = mapPlaneList[planeIdx].worldX & BULLET_FINE_MASK;
    tracerTrailList[trackSlot].posY = mapPlaneList[planeIdx].worldY & BULLET_FINE_MASK;
    tracerTrailList[trackSlot].alt = mapPlaneList[planeIdx].alt;
}

/* Dogfight: look up the bank for the relative position and heading. A few entries
 * command a vertical manoeuvre instead; the others leave newPitch alone. */
static void chooseManoeuvre(int16 planeIdx, int16 goalHeading, int16 *newPitch, int16 *wantedCmd) {
    int16 skillTier, ledDir, relSector, noseDir, maneuver;

    skillTier = clampRange((planeIdx & 3) + difficulty, 0, 2);
    if (planeIdx == 0) skillTier = 1;
    ledDir = mapPlaneList[planeIdx].heading;
    if (abs(mapPlaneList[planeIdx].bank) < 0x4000) {
        ledDir = (int16)(ledDir + (mapPlaneList[planeIdx].bank >> 2));
    }
    relSector = (int16)(goalHeading - ledDir) >> 13 & 7;
    ledDir = ourHeading;
    if (abs(ourRoll) < 0x4000) {
        ledDir = (int16)(ledDir + (ourRoll >> 1));
    }
    noseDir = (((mapPlaneList[planeIdx].heading - ledDir) >> 13) + 4) & 7;
    maneuver = maneuverTable[skillTier][relSector][noseDir];
    *wantedCmd = (int16)((maneuver & 0xf) << 12);
    if (maneuver == MANEUVER_LOOP_UP) {
        *newPitch = 0x6000;
        *wantedCmd = (int16)((((frameTick >> 8) & 8) - 4) * 0x1000);
    }
    if (maneuver == MANEUVER_LOOP_DOWN) {
        *newPitch = (int16)0xa000;
        *wantedCmd = (int16)((4 - ((frameTick >> 8) & 8)) * 0x1000);
    }
    if (*newPitch == (int16)0xa000 && 3000 - (mapPlaneList[planeIdx].pitch >> 3) > mapPlaneList[planeIdx].alt) {
        *newPitch = mapPlaneList[planeIdx].pitch + 0x1000;
    }
    if (abs(mapPlaneList[planeIdx].bank) > 0x4000) {
        *newPitch = *wantedCmd = 0;
    }
}

static void trailSmoke(int16 planeIdx) {
    int16 smokeNum;

    smokeNum = (frameTick >> 1) & 7;
    particles[smokeNum].mapX = mapPlaneList[planeIdx].mapX;
    particles[smokeNum].mapY = mapPlaneList[planeIdx].mapY;
    particles[smokeNum].alt = mapPlaneList[planeIdx].alt;
    particles[smokeNum].spin = (int16)(randomRange(32) << 11);
    smokeParticleSlot = smokeNum;
}

/* Turn the commands into bank, heading and pitch, within what the type can do. */
static void steerObject(int16 planeIdx, int16 newPitch, int16 wantedCmd) {
    int16 tiltDelta;

    wantedCmd = clampRange(wantedCmd, (int16)(-aircraftTypes[planeSpec].maneuverability * 0x1000),
                         aircraftTypes[planeSpec].maneuverability * 0x1000);
    wantedCmd = clampRange(wantedCmd - mapPlaneList[planeIdx].bank,
                         (int16)(-aircraftTypes[planeSpec].maneuverability * 256),
                         aircraftTypes[planeSpec].maneuverability * 256);

    if (mapPlaneList[planeIdx].flags & AIRCRAFTF_TAKEOFF) {
        if (mapPlaneList[planeIdx].speed < 150) {
            mapPlaneList[planeIdx].pitch = 0;
        } else {
            mapPlaneList[planeIdx].pitch += 0x100;
        }
        wantedCmd = 0;
        if (mapPlaneList[planeIdx].speed < aircraftTypes[planeSpec].maxSpeed) {
            mapPlaneList[planeIdx].speed = (int16)(mapPlaneList[planeIdx].speed + (60 / framesPerSecond));
        } else if (mapPlaneList[planeIdx].alt > 300) {
            mapPlaneList[planeIdx].flags &= ~AIRCRAFTF_TAKEOFF;
        }
    }

    if (mapPlaneList[planeIdx].flags & (AIRCRAFTF_NEAR_MISS | AIRCRAFTF_SHOT_DOWN)) {
        wantedCmd = 0x400;
    }

    if ((planeIdx & 3) == (frameTick & 3)) {
        testInsideObject(mapPlaneList[planeIdx].mapX,
                         mapPlaneList[planeIdx].mapY,
                         mapPlaneList[planeIdx].alt);
        if (insideObjectCount != 0) {
            mapPlaneList[planeIdx].flags |= AIRCRAFTF_PULL_UP;
        } else {
            mapPlaneList[planeIdx].flags &= ~AIRCRAFTF_PULL_UP;
        }
    }

    if (mapPlaneList[planeIdx].flags & AIRCRAFTF_PULL_UP) {
        newPitch = 0x3000;
    }

    if (missionFrameTick < 10) {
        wantedCmd >>= 2;
    }

    mapPlaneList[planeIdx].bank = (int16)(mapPlaneList[planeIdx].bank + ((wantedCmd * (difficulty + 2)) / framesPerSecond));
    mapPlaneList[planeIdx].heading = (int16)(mapPlaneList[planeIdx].heading + ((mapPlaneList[planeIdx].bank >> 3) / framesPerSecond));

    tiltDelta = newPitch - mapPlaneList[planeIdx].pitch;
    if (mapPlaneList[planeIdx].flags & AIRCRAFTF_SHOT_DOWN) {
        tiltDelta = -0x200;
        if (!(frameTick & 3)) {
            trailSmoke(planeIdx);
        }
    }

    if (mapPlaneList[planeIdx].pitch < 0 &&
        200 - sinMul(mapPlaneList[planeIdx].pitch, 2000) > mapPlaneList[planeIdx].alt &&
        (mapPlaneList[planeIdx].flags & (AIRCRAFTF_SHOT_DOWN | AIRCRAFTF_APPROACH)) == 0) {
        tiltDelta = 0x400;
    }

    tiltDelta = clampRange(tiltDelta, -0x400, 0x400);
    mapPlaneList[planeIdx].pitch = (int16)(mapPlaneList[planeIdx].pitch + ((tiltDelta << 2) / framesPerSecond));
    if (abs(mapPlaneList[planeIdx].pitch) > 0x4000) {
        mapPlaneList[planeIdx].heading = (int16)(mapPlaneList[planeIdx].heading + BEARING_SOUTH);
        mapPlaneList[planeIdx].bank = (int16)(mapPlaneList[planeIdx].bank + 0x8000);
        mapPlaneList[planeIdx].pitch = (int16)0x8000 - mapPlaneList[planeIdx].pitch;
    }

    mapPlaneList[planeIdx].flags &= ~AIRCRAFTF_NEAR_MISS;
}

static void moveObject(int16 planeIdx) {
    int16 flownLen, horizStep;

    flownLen = (int16)((uint32)(uint16)(0x8000 - mapPlaneList[planeIdx].pitch / 2) * (int32)mapPlaneList[planeIdx].speed >> 14);
    flownLen = (int16)(flownLen - (abs(sinMul(mapPlaneList[planeIdx].bank, flownLen)) >> 1));
    flownLen = (int16)(flownLen * 4 / framesPerSecond);
    flownLen >>= 2;

    horizStep = cosMul(mapPlaneList[planeIdx].pitch, flownLen);

    mapPlaneList[planeIdx].worldX += (int32)sinMul(mapPlaneList[planeIdx].heading, horizStep);
    mapPlaneList[planeIdx].worldY -= (int32)cosMul(mapPlaneList[planeIdx].heading, horizStep);

    mapPlaneList[planeIdx].alt += sinMul(mapPlaneList[planeIdx].pitch, flownLen);

    mapPlaneList[planeIdx].mapX = (int16)(mapPlaneList[planeIdx].worldX >> WORLD_COORD_SHIFT);
    mapPlaneList[planeIdx].mapY = (int16)(mapPlaneList[planeIdx].worldY >> WORLD_COORD_SHIFT);

    if (mapPlaneList[planeIdx].alt > 30000) {
        mapPlaneList[planeIdx].pitch = 0;
    }

    if (mapPlaneList[planeIdx].alt < 0) {
        mapPlaneList[planeIdx].flags &= (planeIdx != 0) ? AIRCRAFTF_PERSISTENT : 0;
        recentBlastSiteXPos = mapPlaneList[planeIdx].mapX;
        recentBlastSiteYPos = mapPlaneList[planeIdx].mapY;
        recentBlastSiteZPos = mapPlaneList[planeIdx].alt;
        detonationAnimTimer = -8;
        if (planeIdx == airTargetLock) {
            airTargetLock = -1;
        }
    }
}

/* Roll out on the runway, then free the slot. The landing base's own aircraft take off again. */
static void rollOutObject(int16 planeIdx) {
    mapPlaneList[planeIdx].bank = mapPlaneList[planeIdx].pitch = 0;
    mapPlaneList[planeIdx].heading = (startYDirection == 1) ? BEARING_NORTH : (int16)BEARING_SOUTH;
    mapPlaneList[planeIdx].alt = (targetObjectTable[landingBaseIndex].flags & TARGETF_CARRIER) ? CARRIER_DECK_ALTITUDE + 12 : 12;
    if (mapPlaneList[planeIdx].speed > 0) {
        mapPlaneList[planeIdx].speed = (int16)(mapPlaneList[planeIdx].speed - (120 / framesPerSecond));
    } else {
        mapPlaneList[planeIdx].flags &= AIRCRAFTF_PERSISTENT;
        if (planeIdx == 0 && targetData[0].missionType >= MISSION_AIRBASE_5) {
            mapPlaneList[planeIdx].flags = 0;
        }
    }
    if (planeIdx >= mapPlanesNumber - LANDING_BASE_AIRCRAFT && mapPlaneList[planeIdx].speed < 100) {
        mapPlaneList[planeIdx].flags &= AIRCRAFTF_PERSISTENT;
        mapPlaneList[planeIdx].flags |= AIRCRAFTF_PRESENT | AIRCRAFTF_RETURNING | AIRCRAFTF_TAKEOFF;
    }
}

/* Low on fuel: return to the nearest enemy airfield. */
static void returnToBase(int16 planeIdx) {
    int16 leastScore, siteNum, range;

    mapPlaneList[planeIdx].flags |= AIRCRAFTF_RETURNING;
    leastScore = 0x7fff;
    for (siteNum = FIRST_REAL_ITEM; siteNum < firstBaseIndex; siteNum++) {
        if ((targetObjectTable[siteNum].flags & (TARGETF_AIRFIELD | TARGETF_NEUTRAL)) == TARGETF_AIRFIELD) {
            range = (int16)rangeApprox(mapPlaneList[planeIdx].mapX - targetObjectTable[siteNum].mapX,
                                       mapPlaneList[planeIdx].mapY - targetObjectTable[siteNum].mapY);
            if (range < leastScore) {
                mapPlaneList[planeIdx].destIdx = siteNum;
                leastScore = range;
            }
        }
    }
}

static void updateFlyingObject(int16 planeIdx) {
    struct Destination dest;
    int16 mode, routeX, routeY, goalHeading, targetRange, newPitch, wantedCmd, fireTime;
    uint8 flags;

    mode = chooseDestination(planeIdx, &dest);
    routeX = (int16)(dest.x - mapPlaneList[planeIdx].mapX);
    routeY = (int16)(dest.y - mapPlaneList[planeIdx].mapY);
    goalHeading = computeBearing(routeX, (int16)(-routeY));
    targetRange = (int16)rangeApprox(routeX, routeY);
    newPitch = computeBearing((int16)((dest.z - mapPlaneList[planeIdx].alt) >> WORLD_COORD_SHIFT), targetRange);
    newPitch = clampRange(newPitch, -0x2000, 0x1000);
    if (mode == FLIGHT_ATTACK && (uint16)targetRange < 0x600) {
        pursuerCount++;
        if ((uint16)targetRange < 0x400 && !(frameTick & 3) &&
            abs((int16)(mapPlaneList[planeIdx].heading - goalHeading)) < 0x800 &&
            abs(mapPlaneList[planeIdx].pitch - newPitch) < 0x800) {
            fireObjectGun(planeIdx);
        }
        chooseManoeuvre(planeIdx, goalHeading, &newPitch, &wantedCmd);
    } else {
        wantedCmd = (int16)(clampRange(goalHeading - mapPlaneList[planeIdx].heading, -0x3000, 0x3000) << 1);
        if (mode == FLIGHT_ATTACK && difficulty + 1 <= pursuersNear) {
            wantedCmd = 0x3000;
        }
    }
    if (mode == FLIGHT_ATTACK && (targetObjectTable[landingBaseIndex].flags & TARGETF_FRIENDLY) && nearestBaseRangeFound < 0x780) {
        wantedCmd = 0x3000;
    }

    steerObject(planeIdx, newPitch, wantedCmd);
    moveObject(planeIdx);

    if ((uint16)targetRange < 0x10 && mode == FLIGHT_RETURN) {
        if (mapPlaneList[planeIdx].flags & AIRCRAFTF_APPROACH) {
            mapPlaneList[planeIdx].flags |= AIRCRAFTF_LANDED;
        } else {
            mapPlaneList[planeIdx].flags |= AIRCRAFTF_APPROACH;
        }
    }
    if (mapPlaneList[planeIdx].flags & AIRCRAFTF_LANDED) {
        rollOutObject(planeIdx);
    }

    if (--mapPlaneList[planeIdx].fuel == 0) {
        returnToBase(planeIdx);
    }

    flags = (uint8)mapPlaneList[planeIdx].flags;
    fireTime = (int16)(((planeIdx & 8) >> 3) + (planeIdx & 7) * 2);
    if ((flags & AIRCRAFTF_PRESENT) && !(flags & AIRCRAFTF_SHOT_DOWN) &&
        frameTick % (framesPerSecond << 4) == fireTime * framesPerSecond) {
        updateAircraftTracking(planeIdx);
    }
}

/* Free slot: launch an aircraft from an airfield within range of the alert. */
static void scrambleObject(int16 planeIdx) {
    int16 tgtIdx, routeX, routeY, targetRange, fuelRadius;

    if ((planeIdx & 7) != ((missionFrameTick >> 4) & 7)) return;
    if (planeIdx >= mapPlanesNumber - LANDING_BASE_AIRCRAFT || planeIdx == 0) return;
    if (224 / (difficulty + 2) >= missionFrameTick - lastSpawnTick) return;

    tgtIdx = (int16)randomRange(firstBaseIndex);
    if (alertTimer == 0 && !(mapPlaneList[planeIdx].flags & AIRCRAFTF_PATROL)) return;
    if ((targetObjectTable[tgtIdx].flags & (TARGETF_AIRFIELD | TARGETF_DESTROYED | TARGETF_NEUTRAL)) != TARGETF_AIRFIELD) return;
    if (mapPlaneList[planeIdx].spec != targetObjectTable[tgtIdx].aircraftType) return;
    if (difficulty * 2 < pursuersNear) return;

    routeX = (int16)(aimPointX - targetObjectTable[tgtIdx].mapX);
    routeY = (int16)(aimPointY - targetObjectTable[tgtIdx].mapY);
    targetRange = (uint16)rangeApprox(routeX, routeY) >> 6;
    fuelRadius = aircraftTypes[planeSpec].range;
    if ((uint16)(fuelRadius / 2) > (uint16)targetRange) {
        lastSpawnTick = missionFrameTick;
        launchAircraft(planeIdx, tgtIdx);
        directorViewObject(planeIdx + VIEWOBJ_AIRCRAFT, 2);
    }
}

void updateAircraft(void) {
    int16 planeIdx;

    if ((frameTick & 1) == 0 && smokeSourceIdx == -1) {
        particles[(frameTick >> 1) & 7].mapX = 0;
    }

    tracerTrailList[((frameTick >> 2) & 3) + bulletEntryCount].posX = 0;

    pursuersNear = pursuerCount;
    pursuerCount = 0;
    for (planeIdx = 0; planeIdx < mapPlanesNumber; planeIdx++) {
        if (mapPlaneList[planeIdx].flags & AIRCRAFTF_IN_USE) {
            planeSpec = mapPlaneList[planeIdx].spec;
            if ((mapPlaneList[planeIdx].flags & AIRCRAFTF_PRESENT) && mapPlaneList[planeIdx].speed != 0) {
                updateFlyingObject(planeIdx);
            } else {
                scrambleObject(planeIdx);
            }
        }
    }
}

void updateAircraftTracking(int16 objIdx) {
    int16 threatBearing;
    uint16 acqRange;
    int16 idx, missileSlot, range;

    idx = aircraftTypes[planeSpec].radarType;

    range = computeDetectionRange(
        mapPlaneList[objIdx].mapX,
        mapPlaneList[objIdx].mapY,
        mapPlaneList[objIdx].alt,
        idx,
        &threatBearing, (int16 *)&acqRange);

    radarPingColor = COLOR_RED;

    if ((uint16)range > acqRange) {
        /* close enough — increment heat */
        mapPlaneList[objIdx].lockLevel = (int16)(mapPlaneList[objIdx].lockLevel + (((difficultyTier + difficulty) * 16 + 0x20) >> ((ownAircraftFlags & 0x10) ? 1 : 0)));

        if (mapPlaneList[objIdx].lockLevel > ALERT_FIRE) {
            mapPlaneList[objIdx].flags |= AIRCRAFTF_DETECTED_PLAYER;
            raiseAlert();

            missileSlot = (int16)(objIdx % (difficulty + 1));

            if (difficulty * 2 >= pursuersNear &&
                projectiles[missileSlot].ttl == 0 &&
                acqRange > 8 &&
                abs16Compat((int16)(threatBearing - mapPlaneList[objIdx].heading)) < 0x1800) {

                idx = mapPlaneList[objIdx].weaponType;

                if ((unsigned)weaponSpecs[idx].lockRange > (unsigned)(acqRange >> 1) &&
                    (uint16)(0x10 - difficulty * 3) < acqRange &&
                    acqRange < 0x1000 &&
                    idx != 0) {
                    /* launch the missile */
                    projectiles[missileSlot].mapX = mapPlaneList[objIdx].mapX;
                    projectiles[missileSlot].mapY = mapPlaneList[objIdx].mapY;
                    /* seed the fine position from the launcher's fine
                     * coords (posX/Y are worldX/Y>>5, so fine>>5 == map) */
                    projectiles[missileSlot].fineX = mapPlaneList[objIdx].worldX & 0x1FFFFF;
                    projectiles[missileSlot].fineY = mapPlaneList[objIdx].worldY & 0x1FFFFF;
                    projectiles[missileSlot].alt = mapPlaneList[objIdx].alt - 25;
                    projectiles[missileSlot].speed = weaponSpecs[idx].maxSpeed >> 6;
                    projectiles[missileSlot].heading = mapPlaneList[objIdx].heading;
                    projectiles[missileSlot].pitch = mapPlaneList[objIdx].pitch - 0x400;
                    projectiles[missileSlot].bank = mapPlaneList[objIdx].bank;

                    projectiles[missileSlot].ttl = (int16)((((int32)weaponSpecs[idx].lockRange << 3) * (int32)framesPerSecond) / (int32)projectiles[missileSlot].speed);

                    projectiles[missileSlot].specIdx = idx;
                    projectiles[missileSlot].targetRef = (int16)(-objIdx);

                    msgSet(weaponSpecs[idx].name);
                    msgAdd(" fired by ");
                    msgAdd(aircraftTypes[planeSpec].name);
                    showTopMessage(stringBuffer);

                    makeSound(SOUND_ENEMY_LAUNCH, 2);
                    directorViewObject(objIdx + VIEWOBJ_AIRCRAFT, 2);

                    if (randomRange(4) == 0) {
                        mapPlaneList[objIdx].flags |= AIRCRAFTF_RETURNING;
                    }
                }
            }
        }
        mapPlaneList[objIdx].flags |= AIRCRAFTF_TRACKING;
    } else {
        mapPlaneList[objIdx].flags &= ~AIRCRAFTF_TRACKING;
        mapPlaneList[objIdx].lockLevel -= 0x20;
    }

    mapPlaneList[objIdx].lockLevel =
        clampRange(mapPlaneList[objIdx].lockLevel, 0, ALERT_MAX);
}

void launchAircraft(int16 slot, int16 baseIdx) {
    int16 spec;

    spec = mapPlaneList[slot].spec;
    mapPlaneList[slot].heading = (startYDirection == 1) ? BEARING_NORTH : (int16)BEARING_SOUTH;
    if (targetObjectTable[baseIdx].flags & TARGETF_CARRIER) {
        mapPlaneList[slot].mapX = (uint16)(startYDirection * 3 + targetObjectTable[baseIdx].mapX);
        mapPlaneList[slot].mapY = (uint16)(targetObjectTable[baseIdx].mapY - startYDirection * 12);
        mapPlaneList[slot].alt = CARRIER_DECK_ALTITUDE + 12;
        mapPlaneList[slot].speed = 100;
        mapPlaneList[slot].heading = (int16)(mapPlaneList[slot].heading + 0xfc00);
    } else {
        mapPlaneList[slot].mapX = targetObjectTable[baseIdx].mapX;
        mapPlaneList[slot].mapY = (uint16)(30 * startYDirection + targetObjectTable[baseIdx].mapY);
        mapPlaneList[slot].alt = 12;
        mapPlaneList[slot].speed = 10;
    }
    mapPlaneList[slot].worldX = (int32)(uint16)mapPlaneList[slot].mapX << WORLD_COORD_SHIFT;
    mapPlaneList[slot].worldY = (int32)(uint16)mapPlaneList[slot].mapY << WORLD_COORD_SHIFT;
    mapPlaneList[slot].pitch = 0;
    mapPlaneList[slot].bank = 0;
    mapPlaneList[slot].flags |= AIRCRAFTF_IN_USE | AIRCRAFTF_PRESENT | AIRCRAFTF_TAKEOFF;
    mapPlaneList[slot].destIdx = baseIdx;
    mapPlaneList[slot].fuel = (int16)(((int32)aircraftTypes[spec].range << 11) * (int32)framesPerSecond / (int32)aircraftTypes[spec].maxSpeed);
    if (escortAircraftSlot == -1) {
        mapPlaneList[slot].flags &= ~AIRCRAFTF_ESCORT;
    }
    buildTargetLabel(baseIdx);
    msgAdd(" - ");
    msgAdd(aircraftTypes[mapPlaneList[slot].spec].name);
    msgAdd(" taking off");
    if (slot < mapPlanesNumber - LANDING_BASE_AIRCRAFT) {
        showTopMessage(stringBuffer);
    }
}
