/* egcombat.c - missiles and bombs in flight, firing weapons, and damage to aircraft, targets and the player */
#include "eg3dmap.h"
#include "egcode.h"
#include "egcombat.h"
#include "egdata.h"
#include "egframe.h"
#include "egkeys.h"
#include "egmath.h"
#include "egmsg.h"
#include "egdraw.h"
#include "egtacmap.h"
#include "egtarget.h"
#include "egthreat.h"
#include "egtypes.h"
#include "log.h"
#include "const.h"
#include "comm.h"

#include <dos.h>
#include <memory.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Private helpers for this translation unit. */
int projectileCanTrack(int slot, int targetX, int targetY, int targetAlt, int weaponClass);
int16 markObjectiveDone(int16 objective);

/* Player-missile proximity fuze, Q8 scale on the original speed-derived
 * detonation radius (256 = original). Shrinks how close-but-not-touching counts
 * as a hit so shots have to be pressed a bit harder; the target's model size is
 * a floor so a round never "misses" while inside the airframe. Incoming enemy
 * missiles (slot < PROJECTILE_ENEMY_COUNT) keep the original radius. */
static const int MISSILE_PROX_SCALE_Q8 = 176;

/* What one missile is steering at during the current step. */
struct MissileTrack {
    int16 specIndex, mode;  /* weaponSpecs[] index and its weapon class */
    int16 locked;           /* has a target; the fields below are only valid then */
    int16 newBearing;       /* bearing to the target */
    int16 bestIdx, bestAlt; /* target index (player missiles) and altitude */
    uint16 bestDist;        /* range to the target */
};

/* The range of the target the seeker checks, and its bearing from the missile */
int16 acqRange = 0;
int16 seekerTargetBearing = 0;

/* Enemy missiles home on the player, unless a flare or chaff draws them away or the launcher stops tracking. */
static void trackPlayer(int16 rocketNo, int16 quarryPosX, int16 quarryPosY, struct MissileTrack *t) {
    int16 scan, seekerLocked;

    plotMapObject(projectiles[rocketNo].mapX, projectiles[rocketNo].mapY, projectiles[rocketNo].targetLock, 0);
    t->bestAlt = scaledAltitude;
    t->locked = (int16)projectileCanTrack(rocketNo, quarryPosX, quarryPosY, scaledAltitude, t->mode);
    t->bestDist = acqRange;
    t->newBearing = seekerTargetBearing;
    for (scan = 1; scan < 4; scan++) {
        if ((decoys[scan].type == DECOY_FLARE && t->mode <= WCLASS_HEAT_REAR) ||
            (decoys[scan].type == DECOY_CHAFF &&
             (t->mode == WCLASS_RADAR_1 || t->mode == WCLASS_RADAR_2 ||
              (t->mode == WCLASS_RADAR_3 &&
               0x40 - difficulty * 12 >
                   abs(abs((int16)(t->newBearing - ourHeading) >> 8) - 0x40))))) {
            seekerLocked = (int16)projectileCanTrack(rocketNo, decoys[scan].mapX,
                                             decoys[scan].mapY, scaledAltitude, t->mode);
            if (seekerLocked != 0) {
                /* This stores the 1 of "can track" instead of seekerTargetBearing. The missile isn't steered with it,
                 * as locked is 0, but the check for the next chaff above uses it. */
                t->newBearing = seekerLocked;
                t->locked = 0;
            }
        }
    }

    if (t->bestDist > 0x200) {
        if (projectiles[rocketNo].targetRef > FIRST_REAL_ITEM - 1 &&
            !(targetObjectTable[projectiles[rocketNo].targetRef].flags & TARGETF_TRACKING))
            t->locked = 0;
        if (projectiles[rocketNo].targetRef <= 0 &&
            !(mapPlaneList[-projectiles[rocketNo].targetRef].flags & AIRCRAFTF_TRACKING))
            t->locked = 0;
    }
    if (projectiles[rocketNo].speed < (weaponSpecs[t->specIndex].maxSpeed >> 6) && (frameTick & 1))
        projectiles[rocketNo].speed++;
}

/* The player's air-to-air missiles go for the target locked when they were fired, or else the nearest aircraft they
 * can see. */
static void trackAircraft(int16 rocketNo, struct MissileTrack *t) {
    int16 scan, seekerLocked;

    for (scan = 0; scan < mapPlanesNumber; scan++) {
        /* Once the shot has a remembered launch target
           (targetLock, a mapPlaneList index) only that contact is
           eligible, so the missile tracks the target that was
           locked at fire time instead of re-acquiring the nearest
           one each frame. targetLock == -1 (boresight shot) keeps
           the original nearest-contact scan. */
        if (projectiles[rocketNo].targetLock != -1 &&
            scan != projectiles[rocketNo].targetLock)
            continue;
        if ((mapPlaneList[scan].flags & AIRCRAFTF_PRESENT) &&
            mapPlaneList[scan].speed != 0) {
            seekerLocked = (int16)projectileCanTrack(rocketNo, mapPlaneList[scan].mapX,
                                             mapPlaneList[scan].mapY,
                                             mapPlaneList[scan].alt, t->mode);
            if ((unsigned)acqRange < t->bestDist && seekerLocked != 0) {
                t->newBearing = seekerTargetBearing;
                t->bestDist = acqRange;
                t->bestIdx = scan;
                t->bestAlt = mapPlaneList[scan].alt;
                t->locked = 1;
                if (t->bestDist < 0x180) {
                    mapPlaneList[scan].flags |= AIRCRAFTF_NEAR_MISS;
                    directorViewObject(scan + VIEWOBJ_AIRCRAFT, 1);
                }
            }
        }
    }
}

/* Ground weapons go for the locked target, or else the nearest suitable one. */
static void trackGroundTarget(int16 rocketNo, struct MissileTrack *t) {
    int16 scan, seekerLocked;

    if (projectiles[rocketNo].targetLock == -1) {
        for (scan = 0; scan < mapObjTotal; scan++) {
            if ((t->mode != WCLASS_ANTI_RADAR || targetObjectTable[scan].threatType != 0) &&
                (((t->mode == WCLASS_ANTI_SHIP || t->mode == WCLASS_AIR_TO_GROUND) && (targetObjectTable[scan].flags & TARGETF_BOAT)) ||
                 (t->mode != WCLASS_ANTI_SHIP && !(targetObjectTable[scan].flags & TARGETF_BOAT)))) {
                seekerLocked = (int16)projectileCanTrack(rocketNo, targetObjectTable[scan].mapX,
                                                         targetObjectTable[scan].mapY, 0, t->mode);
                if ((unsigned)acqRange < t->bestDist && seekerLocked != 0) {
                    t->newBearing = seekerTargetBearing;
                    t->bestDist = acqRange;
                    t->bestIdx = scan;
                    t->bestAlt = 0;
                    t->locked = 1;
                }
            }
        }
    } else {
        scan = projectiles[rocketNo].targetLock;
        seekerLocked = (int16)projectileCanTrack(rocketNo, targetObjectTable[scan].mapX,
                                         targetObjectTable[scan].mapY, 0, t->mode);
        if (seekerLocked != 0) {
            t->newBearing = seekerTargetBearing;
            t->bestDist = acqRange;
            t->bestIdx = scan;
            t->bestAlt = 0;
            t->locked = 1;
            if (t->bestDist < 0xc0)
                directorViewObject(scan + VIEWOBJ_TARGET, 1);
        }
    }
}

/* Cockpit warning lights and sound for an incoming missile. */
static void warnMissileLock(int16 rocketNo, const struct MissileTrack *t) {
    if (t->locked != 0 && rocketNo < PROJECTILE_ENEMY_COUNT &&
        abs16Compat((int16)(seekerTargetBearing - projectiles[rocketNo].heading)) < 0x1000 && decoys[0].ttl == 0) {
        if (t->mode <= WCLASS_HEAT_REAR && (frameTick & 2))
            switchIndicatorColor(LAMP_HEAT_MISSILE, COLOR_LIGHTRED);
        if (t->mode != WCLASS_HEAT_REAR && !(frameTick & 2))
            switchIndicatorColor(LAMP_RADAR_MISSILE, COLOR_YELLOW);
        if ((frameTick & 3) == 0 && t->bestDist < (uint16)(projectiles[rocketNo].speed << 5)) {
            makeSound(SOUND_MISSILE_CLOSE, 1);
            directorViewObject(rocketNo, 2);
        }
    }
}

/* Turn towards the target, within the turn rate of the missile. */
static void steerMissile(int16 rocketNo, struct MissileTrack *t) {
    int16 turnBy, bear;

    /* Steer whenever a target is locked. newBearing is the target *bearing*, and
       0x0000 (due north) is a valid bearing — gating on newBearing != 0 dropped
       all guidance for a target lying due north, so a shot at a contact
       spawned directly ahead (mission start puts you dead astern of the
       locked target, bearing exactly 0) flew its launch attitude (pitched
       down 0x1000) ballistically into the ground. locked is the real
       have-a-target flag. */
    if (t->locked != 0) {
        turnBy = t->newBearing - projectiles[rocketNo].heading;
        if (rocketNo < PROJECTILE_ENEMY_COUNT)
            turnBy = clampRange(turnBy, (int16)(-(difficulty + 1) << 8),
                               (int16)((difficulty + 1) << 8));
        turnBy = clampRange(turnBy, (int16)(-(weaponSpecs[t->specIndex].turnRate * 0x80)),
                           weaponSpecs[t->specIndex].turnRate * 0x80);
        projectiles[rocketNo].heading = (int16)(projectiles[rocketNo].heading + ((turnBy << 2) / framesPerSecond));
        projectiles[rocketNo].bank = (int16)(turnBy << 1);
        if (rocketNo < PROJECTILE_ENEMY_COUNT && t->bestDist < 0x400) {
            t->newBearing = computeBearing((int16)((t->bestAlt - projectiles[rocketNo].alt) >> 4), (int16)abs((int16)t->bestDist));
        } else {
            t->newBearing = computeBearing((int16)(((t->bestAlt - projectiles[rocketNo].alt) >> WORLD_COORD_SHIFT) +
                                             (abs((int16)t->bestDist) > 0x140 ? abs((int16)t->bestDist) >> 3 : 0)),
                                     (int16)abs((int16)t->bestDist));
        }
        bear = t->newBearing - projectiles[rocketNo].pitch;
        bear = clampRange(bear, (int16)(-(weaponSpecs[t->specIndex].turnRate << 0xb)),
                          (int16)(weaponSpecs[t->specIndex].turnRate << 9));
        projectiles[rocketNo].pitch = (int16)(projectiles[rocketNo].pitch + ((bear << 2) / framesPerSecond));
    } else {
        if (projectiles[rocketNo].pitch > 0 && t->mode != WCLASS_FREE_FALL_BOMB)
            projectiles[rocketNo].pitch =
                (int16)(projectiles[rocketNo].pitch - (signOf(projectiles[rocketNo].pitch) << 0xc) / framesPerSecond);
    }
}

/* Pitch bombs down as they fall. */
static void dropBomb(int16 rocketNo, const struct MissileTrack *t) {
    if (t->mode == WCLASS_GUIDED_BOMB && projectiles[rocketNo].pitch > -0x800)
        projectiles[rocketNo].pitch = -0x800;
    if (t->mode == WCLASS_FREE_FALL_BOMB || projectiles[rocketNo].alt == 1) {
        projectiles[rocketNo].pitch = (int16)(projectiles[rocketNo].pitch - 0x800 / framesPerSecond);
        if (projectiles[rocketNo].pitch < projectiles[rocketNo].targetRef)
            projectiles[rocketNo].pitch = projectiles[rocketNo].targetRef;
    }
}

static void moveMissile(int16 rocketNo, const struct MissileTrack *t) {
    int16 flatRange;

    /* Advance the position at fine (mapX<<5) scale, keeping the fraction
     * the original truncated twice per flatRange (flatRange's <<3/framesPerSecond divide and
     * sinMul's whole-map-unit result) — slow or oblique flight otherwise
     * stair-steps a map unit at a time. mapX/mapY are derived (fine>>5). */
    flatRange = (int16)(((long)cosMul(projectiles[rocketNo].pitch, projectiles[rocketNo].speed) << 8) / framesPerSecond);
    if (t->mode == WCLASS_FREE_FALL_BOMB) {
        flatRange /= 2;
        projectiles[rocketNo].alt += sinMul(projectiles[rocketNo].pitch,
                                          (int16)((projectiles[rocketNo].speed << 7) / framesPerSecond));
    } else {
        projectiles[rocketNo].alt += sinMul(projectiles[rocketNo].pitch,
                                          (int16)((int16)(projectiles[rocketNo].speed << 8) / framesPerSecond));
    }
    projectiles[rocketNo].fineX = (projectiles[rocketNo].fineX +
                                 (int32)(((int64)sine(projectiles[rocketNo].heading) * flatRange) >> 15)) & 0x1FFFFF;
    projectiles[rocketNo].fineY = (projectiles[rocketNo].fineY -
                                 (int32)(((int64)cosine(projectiles[rocketNo].heading) * flatRange) >> 15)) & 0x1FFFFF;
    projectiles[rocketNo].mapX = (uint16)(projectiles[rocketNo].fineX >> WORLD_COORD_SHIFT);
    projectiles[rocketNo].mapY = (uint16)(projectiles[rocketNo].fineY >> WORLD_COORD_SHIFT);
    projectiles[rocketNo].ttl--;
}

/* Hit the ground or an object. Bombs still destroy a target close enough to the impact. */
static void missileGroundImpact(int16 rocketNo, const struct MissileTrack *t) {
    int16 siteX, siteY, groundNum;
    uint16 impactDist;

    recentBlastSiteXPos = projectiles[rocketNo].mapX;
    recentBlastSiteYPos = projectiles[rocketNo].mapY;
    recentBlastSiteZPos = projectiles[rocketNo].alt;
    /* -3 (DOS wrote 0xfffd into a 16-bit int; as a 32-bit int that
     * is +65533 and the impact burst lingers for ~65k frames). */
    detonationAnimTimer = -3;
    lastProjectileHitTimeLeft = projectiles[rocketNo].ttl;
    projectiles[rocketNo].ttl = 0;
    msgSet(playerWeapons[projectiles[rocketNo].weaponIdx].longName);
    if (t->mode == WCLASS_FREE_FALL_BOMB || t->mode == WCLASS_RETARDED_BOMB || t->mode == WCLASS_GUIDED_BOMB) {
        setDirectorView(VIEW_COCKPIT, 1);
        makeSound(SOUND_EXPLOSION, 2);
        msgAdd(" misses ");
        /* bombTargetIdx is only set for free-fall bombs, the other two are compared with the target of the last one of
         * those, or with entry 0. If that was dropped without a lock it is -1, which reads in front of
         * targetObjectTable. */
        impactDist = (uint16)rangeApprox(recentBlastSiteXPos - targetObjectTable[bombTargetIdx].mapX,
                                   recentBlastSiteYPos - targetObjectTable[bombTargetIdx].mapY);
        if (impactDist < (uint16)(0x100 / (difficulty + 1))) {
            destroyGroundTarget(bombTargetIdx);
            msgAdd(" destroyed by ");
            msgAdd(playerWeapons[projectiles[rocketNo].weaponIdx].longName);
            detonationAnimTimer = 8;
            recentBlastSiteZPos = 0;
        } else {
            groundNum = findOrPlaceTarget(recentBlastSiteXPos, recentBlastSiteYPos);
            if (groundNum != -1 && !(targetObjectTable[groundNum].flags & TARGETF_DESTROYED)) {
                siteX = (int16)(placedTileResult->x >> WORLD_COORD_SHIFT);
                siteY = (int16)(MAP_SIZE - (int16)(placedTileResult->y >> WORLD_COORD_SHIFT));
                impactDist = (uint16)rangeApprox(recentBlastSiteXPos - siteX, recentBlastSiteYPos - siteY);
                if (impactDist < (uint16)(0x180 / (difficulty + 2))) {
                    destroyGroundTarget(groundNum);
                    msgAdd(" destroyed by ");
                    msgAdd(playerWeapons[projectiles[rocketNo].weaponIdx].longName);
                    detonationAnimTimer = 8;
                    recentBlastSiteZPos = 0;
                }
            }
        }
        showTopMessage(stringBuffer);
    } else if (rocketNo >= PROJECTILE_ENEMY_COUNT && projectiles[rocketNo].ttl > framesPerSecond * 2) {
        msgAdd(" ground impact");
        showTopMessage(stringBuffer);
    }
}

/* Distance at which the missile counts as a hit, from its speed and the target's size. */
static long missileDetonationRadius(int16 rocketNo, const struct MissileTrack *t) {
    long baseDetR = (long)(projectiles[rocketNo].speed << 4) / framesPerSecond;
    long detR = baseDetR;
    if (t->locked != 0 && rocketNo >= PROJECTILE_ENEMY_COUNT) {
        int tr = 0;
        detR = (baseDetR * MISSILE_PROX_SCALE_Q8) >> 8;
        if (t->mode == WCLASS_AIR_TO_AIR)
            tr = aircraftModelRadius(mapPlaneList[t->bestIdx].spec) >> 4;
        else if (t->mode == WCLASS_ANTI_RADAR || t->mode == WCLASS_ANTI_SHIP || t->mode == WCLASS_AIR_TO_GROUND || t->mode == WCLASS_GUIDED_BOMB)
            tr = groundModelRadius(targetObjectTable[t->bestIdx].objectIdx) >> 4;
        if (detR < tr) detR = tr;
    }
    return detR;
}

static void missileHit(int16 rocketNo, const struct MissileTrack *t) {
    int16 smokeNum;

    recentBlastSiteXPos = projectiles[rocketNo].mapX;
    recentBlastSiteYPos = projectiles[rocketNo].mapY;
    recentBlastSiteZPos = projectiles[rocketNo].alt;
    detonationAnimTimer = 8;
    if (projectiles[rocketNo].ttl != 0)
        lastProjectileHitTimeLeft = projectiles[rocketNo].ttl;
    projectiles[rocketNo].ttl = 0;
    if (rocketNo < PROJECTILE_ENEMY_COUNT) {
        if (decoys[0].ttl == 0) {
            msgSet("Hit by ");
            msgAdd(weaponSpecs[t->specIndex].name);
            showTopMessage(stringBuffer);
            damagePlayer();
            smokeNum = (frameTick >> 1) & 7;
            particles[smokeNum].mapX = recentBlastSiteXPos;
            particles[smokeNum].mapY = recentBlastSiteYPos;
            particles[smokeNum].alt = recentBlastSiteZPos;
            if (!(ownAircraftFlags & PLAYERF_TRAINING))
                logMissionEvent(EVENT_HIT_BY_MISSILE, t->specIndex);
        }
    } else {
        if (t->mode == WCLASS_AIR_TO_AIR) {
            destroyAircraft(t->bestIdx);
            smokeNum = (frameTick >> 1) & 7;
            particles[smokeNum].mapX = recentBlastSiteXPos =
                mapPlaneList[t->bestIdx].mapX;
            particles[smokeNum].mapY = recentBlastSiteYPos =
                mapPlaneList[t->bestIdx].mapY;
            particles[smokeNum].alt = recentBlastSiteZPos =
                mapPlaneList[t->bestIdx].alt;
        } else {
            if (weaponEffectOnTarget(projectiles[rocketNo].weaponIdx, t->bestIdx) >
                    randomRange(4) ||
                (uint16)(framesPerSecond * 10) <= lastProjectileHitTimeLeft) {
                destroyGroundTarget(t->bestIdx);
            } else {
                msgSet("Ineffective");
            }
            projectiles[rocketNo].ttl = 0;
            alertTimer = alertStateFrames;
            aimPointX = recentBlastSiteXPos;
            aimPointY = recentBlastSiteYPos;
            aimPointZ = 3000;
        }
        msgAdd(" hit by ");
        msgAdd(weaponSpecs[t->specIndex].name);
        showTopMessage(stringBuffer);
    }
}

void updateProjectiles(void) {
    int16 quarryPosY, rocketNo, quarryPosX;
    struct MissileTrack t = {};

    switchIndicatorColor(LAMP_RADAR_MISSILE, COLOR_DARKGRAY);
    switchIndicatorColor(LAMP_HEAT_MISSILE, COLOR_DARKGRAY);
    if (decoys[0].ttl != 0) {
        quarryPosX = decoys[0].mapX;
        quarryPosY = decoys[0].mapY;
    } else {
        quarryPosX = jetCoarsePosX;
        quarryPosY = jetCoarsePosY;
    }

    for (rocketNo = 0; rocketNo < PROJECTILE_COUNT; rocketNo++) {
        if (projectiles[rocketNo].ttl != 0) {
            t.specIndex = projectiles[rocketNo].specIdx;
            t.locked = 0;
            t.newBearing = 0;
            t.mode = weaponSpecs[t.specIndex].weaponClass;

            if (rocketNo < PROJECTILE_ENEMY_COUNT) {
                trackPlayer(rocketNo, quarryPosX, quarryPosY, &t);
            } else {
                t.bestDist = 0x7fff;
                if (t.mode == WCLASS_AIR_TO_AIR) {
                    trackAircraft(rocketNo, &t);
                }
                if (projectiles[rocketNo].speed < (weaponSpecs[t.specIndex].maxSpeed >> 6) && (frameTick & 1)) {
                    projectiles[rocketNo].speed++;
                    t.newBearing = projectiles[rocketNo].heading;
                }
                if (t.mode == WCLASS_ANTI_RADAR || t.mode == WCLASS_AIR_TO_GROUND || t.mode == WCLASS_ANTI_SHIP || t.mode == WCLASS_GUIDED_BOMB) {
                    trackGroundTarget(rocketNo, &t);
                }
            }

            warnMissileLock(rocketNo, &t);
            steerMissile(rocketNo, &t);
            dropBomb(rocketNo, &t);
            moveMissile(rocketNo, &t);
            if (rocketNo < PROJECTILE_ENEMY_COUNT) {
                if (t.locked == 0)
                    projectiles[rocketNo].alt &= ~1;
                else
                    projectiles[rocketNo].alt |= 1;
            }
            insideObjectCount = 0;
            if ((rocketNo & 3) == (frameTick & 3))
                testInsideObject(projectiles[rocketNo].mapX, projectiles[rocketNo].mapY, projectiles[rocketNo].alt);

            if (projectiles[rocketNo].alt < 0 || insideObjectCount != 0) {
                missileGroundImpact(rocketNo, &t);
            }

            if ((uint16)((abs(t.bestAlt - projectiles[rocketNo].alt) >> WORLD_COORD_SHIFT) + t.bestDist) < (uint16)missileDetonationRadius(rocketNo, &t) &&
                t.locked != 0) {
                missileHit(rocketNo, &t);
            }

            if (rocketNo < PROJECTILE_ENEMY_COUNT && projectiles[rocketNo].ttl != 0) {
                projectiles[rocketNo].targetLock =
                    (int16)readMapPixelColor(projectiles[rocketNo].mapX, projectiles[rocketNo].mapY);
                if (frameTick & 1)
                    plotMapObject(projectiles[rocketNo].mapX, projectiles[rocketNo].mapY, 0xe, 0);
            }
        }
    }
}

int projectileCanTrack(int slot, int targetX, int targetY, int targetAlt, int weaponClass) {
    int bearDiff, targetDist, dx, dy;

    dx = targetX - projectiles[slot].mapX;
    dy = targetY - projectiles[slot].mapY;
    targetDist = rangeApprox(dx, dy);
    seekerTargetBearing = computeBearing((int16)dx, (int16)(-dy));
    if (projectiles[slot].speed * 24 / framesPerSecond > targetDist) {
        acqRange = (int16)targetDist;
        return 1;
    }
    bearDiff = abs16Compat((int16)(seekerTargetBearing - projectiles[slot].heading));
    if (bearDiff > 0x1000 && weaponClass != WCLASS_RADAR_3) {
        if (bearDiff > 0x6000 && slot < PROJECTILE_ENEMY_COUNT && (projectiles[slot].speed << 4) / framesPerSecond < targetDist) {
            projectiles[slot].ttl = clampRange(projectiles[slot].ttl, 0, (int16)(framesPerSecond << 4));
        }
        return 0;
    }
    if (weaponClass == WCLASS_HEAT_REAR && abs16Compat((int16)(projectiles[slot].heading - ourHeading)) > 0x2000) {
        return 0;
    }
    if (weaponClass == WCLASS_HEAT_REAR) {
        acqRange = (int16)targetDist;
        return 1;
    }
    bearDiff = abs16Compat((int16)(projectiles[slot].heading - ourHeading));
    if (abs(bearDiff - 0x4000) >= 0x2000 - difficulty * 2048) {
        acqRange = (int16)targetDist;
        return 1;
    }
    return 0;
}

/* The same values as ammoCountX in egtacmap.c, for the count after firing. The original has both. */
extern const int16 ammoCountX2[3] = {65, 26, 101};

void destroyAircraft(int16 objIdx) {
    int16 eventType;

    if (!(mapPlaneList[objIdx].flags & AIRCRAFTF_SHOT_DOWN)) {
        aircraftTypes[mapPlaneList[objIdx].spec].killCount += 1;
        if (objIdx == escortAircraftSlot) {
            escortAircraftSlot = -1;
        }
        mapPlaneList[objIdx].flags |= AIRCRAFTF_SHOT_DOWN;
        smokeSourceIdx = -1;
        shotDownPlaneX = mapPlaneList[objIdx].mapX;
        shotDownPlaneY = mapPlaneList[objIdx].mapY;
        shotDownPlaneHeight = mapPlaneList[objIdx].alt;
        debrisClimbRate = 0x80;
        eventType = EVENT_AIRCRAFT_SHOT_DOWN;
        logMissionEvent(eventType, (mapPlaneList[objIdx].flags & AIRCRAFTF_DETECTED_PLAYER ? EVENT_ARG_DETECTED_PLAYER : 0) + mapPlaneList[objIdx].spec);
        if (mapPlaneList[objIdx].speed == 0) {
            mapPlaneList[objIdx].flags &= AIRCRAFTF_PERSISTENT;
        }
    }
    msgSet(aircraftTypes[mapPlaneList[objIdx].spec].name);
    makeSound(SOUND_EXPLOSION, 2);
    if (curCombatMode == WEAPONTYPE_AIR_TO_AIR && objIdx == airTargetLock) {
        trackedTargetIsKilled = 1;
    }
}

void destroyGroundTarget(int16 targetIdx) {
    int16 missionSlot, eventType, symbol;

    buildTargetLabel(targetIdx);
    eventType = EVENT_TARGET_DESTROYED;
    if ((targetObjectTable[targetIdx].flags & TARGETF_DESTROYED) == 0) {
        placedTileResult = findNearestTileObject(
            (int32)targetObjectTable[targetIdx].mapX << WORLD_COORD_SHIFT,
            (uint32)((MAP_SIZE - (int32)targetObjectTable[targetIdx].mapY) << WORLD_COORD_SHIFT));

        if (targetIdx != 0) {
            if (targetObjectTable[targetIdx].threatType == 0) {
                eventType = EVENT_UNARMED_TARGET_DESTROYED;
            }
            targetObjectTable[targetIdx].flags |= TARGETF_DESTROYED;
            targetObjectTable[targetIdx].threatType = 0;
            for (missionSlot = 0; missionSlot < 2; missionSlot++) {
                if (targetData[missionSlot].targetIdx == targetIdx) {
                    markObjectiveDone(missionSlot);
                    eventType |= (missionSlot != 0 ? STATUS_SECONDARY_HIT : STATUS_PRIMARY_HIT);
                    destroyedCueDeadline = frameTick + framesPerSecond;
                    makeSound(SOUND_BIG_EXPLOSION, 2);
                }
            }
            logMissionEvent(eventType, targetIdx);
            symbol = getTargetShape(targetIdx);
        } else {
            if (isTargetOverWater(targetIdx) != 0) {
                symbol = (int16)(char)waterWreckShape[0];
            } else {
                symbol = (int16)(char)groundWreckageObjectShape[0];
            }
            if (symbol != placedTileResult->id) {
                worldUnitFlags[placedTileResult->id]++;
                logMissionEvent(EVENT_OBJECT_DESTROYED, placedTileResult->id);
            }
            symbol |= SHAPEF_REGION;
            targetObjectTable[targetIdx].objectIdx = symbol;
        }

        if (placedTileResult != 0) {
            replaceTileObject(placedTileResult, (int16)shapeDataOffset(symbol), (char)symbol);
        }
    }

    smokeSourceIdx = targetIdx;
    makeSound(SOUND_EXPLOSION, 2);
    if (curCombatMode == WEAPONTYPE_AIR_TO_GROUND && targetIdx == groundTargetLock) {
        trackedTargetIsKilled = 1;
    }
    if (leftScreenDisplayState == MAPMODE_MAP) {
        redrawTacMap(jetCoarsePosX, jetCoarsePosY);
    }
    if (difficulty < DIFFICULTY_VETERAN) {
        raiseAlert();
    }
}

int16 markObjectiveDone(int16 objective) {
    if (ownAircraftFlags & (PLAYERF_PRIMARY_DONE >> objective)) {
        return 0;
    }
    if (targetData[objective].missionType == MISSION_LANDING || targetData[objective].missionType == MISSION_SUPPLY_DROP) {
        logMissionEvent((objective != 0 ? STATUS_SECONDARY_HIT : STATUS_PRIMARY_HIT) + EVENT_DELIVERY_DONE, 0);
    }
    if (objective != 0) {
        msgSet("Second. target");
        waypointIndex = WAYPT_PRIMARY;
        ownAircraftFlags |= PLAYERF_SECONDARY_DONE;
    } else {
        msgSet("Primary target");
        waypointIndex = WAYPT_SECONDARY;
        ownAircraftFlags |= PLAYERF_PRIMARY_DONE;
    }
    if ((ownAircraftFlags & (PLAYERF_SECONDARY_DONE | PLAYERF_PRIMARY_DONE)) == (PLAYERF_SECONDARY_DONE | PLAYERF_PRIMARY_DONE)) {
        waypointIndex = WAYPT_BASE;
    }
    return 1;
}

void damagePlayer(void) {
    int16 hit;
    if (!(ownAircraftFlags & PLAYERF_TRAINING) && demoMode != -1) {
        for (hit = 0; hit <= difficulty; hit++) {
            playerDamageMask = (int16)(playerDamageMask | (1 << randomRange(8)));
            gunDamageTally++;
        }
        refreshActivePanel(PANEL_DAMAGE);
        playerHitReceivedFlag = 1;
        makeSound(SOUND_BIG_EXPLOSION, 2);
    }
}

void fireWeapon() {
    int16 spec, n, newIdx, weaponIdx;

    if (abs(ourRoll) > 0x3000 || inLandingCorridor != 0 || ejected != 0) return;

    weaponIdx = weaponSlots[weaponSlotIndex].weaponIdx;
    spec = playerWeapons[weaponIdx].specIndex;

    if (weaponSlots[weaponSlotIndex].ammo == 0) {
        msgSet(playerWeapons[weaponIdx].longName);
        msgAdd(":0");
        showBottomMessage(stringBuffer);
        return;
    }

    if (spec == 0 || spec == -1) return;

    /* The round is spent before looking for a free slot, so with four missiles already in flight it is lost without
     * being fired. */
    weaponSlots[weaponSlotIndex].ammo--;

    if (cockpitVisible != 0) {
        setDrawColor(COLOR_BLACK);
        n = ammoCountX2[weaponSlotIndex];
        fillRectBoth(n - 1, 190, n + 2, 194);
        drawNumber(weaponSlots[weaponSlotIndex].ammo, n, 190, COLOR_LIGHTRED);
        msgSet(playerWeapons[weaponIdx].longName);
        msgAdd(":");
        msgAddInt(weaponSlots[weaponSlotIndex].ammo);
        showBottomMessage(stringBuffer);
    }

    newIdx = -1;
    for (n = PROJECTILE_ENEMY_COUNT; n < PROJECTILE_COUNT; n++) {
        if (projectiles[n].ttl == 0) {
            newIdx = n;
        }
    }

    if (newIdx != -1) {
        projectiles[newIdx].mapX = jetCoarsePosX;
        projectiles[newIdx].mapY = jetCoarsePosY;
        /* Seed the fine position with the player's sub-map-unit remainder so the
         * missile doesn't visibly snap to the 32-fine-unit map grid on the first
         * frame. Both keep fine>>5 == the coarse coord set above (jetCoarsePosX =
         * (playerJetFinePosX+0x10)>>5, jetCoarsePosY = 0x8000-((playerJetFinePosY+0x10)>>5)). */
        projectiles[newIdx].fineX = (((int32)(uint16)jetCoarsePosX << WORLD_COORD_SHIFT) + ((playerJetFinePosX + 0x10) & 0x1f)) & 0x1FFFFF;
        projectiles[newIdx].fineY = (((int32)(uint16)jetCoarsePosY << WORLD_COORD_SHIFT) + (0x1f - ((playerJetFinePosY + 0x10) & 0x1f))) & 0x1FFFFF;
        projectiles[newIdx].alt = scaledAltitude - 20;
        projectiles[newIdx].speed = (uint16)airspeed >> 11;
        projectiles[newIdx].heading = ourHeading;
        projectiles[newIdx].pitch = ourPitch;
        projectiles[newIdx].bank = ourRoll;

        projectiles[newIdx].ttl = (int16)(((int32)weaponSpecs[spec].lockRange << (6 - (weaponSpecs[spec].weaponClass == WCLASS_AIR_TO_GROUND ? 3 : 2))) * (int32)framesPerSecond / (int32)((weaponSpecs[spec].maxSpeed >> 6) + 1)) + 6;

        if (projectiles[newIdx].ttl <= 6) {
            projectiles[newIdx].ttl = 999;
        }

        projectiles[newIdx].specIdx = spec;
        projectiles[newIdx].weaponIdx = weaponIdx;
        projectiles[newIdx].targetLock = -1;

        if (spec != WEAPONSPEC_FFBOMB) {
            projectiles[newIdx].pitch -= 0x1000;
        } else {
            projectiles[newIdx].targetRef = computeBombFallPitch() - 0x400;
            bombTargetIdx = groundTargetLock;
        }

        if (groundTargetLock >= 0 && weaponSpecs[spec].weaponClass == WCLASS_AIR_TO_GROUND) {
            projectiles[newIdx].targetLock = groundTargetLock;
        }

        if (groundTargetLock >= 0 && weaponSpecs[spec].weaponClass == WCLASS_ANTI_SHIP && (targetObjectTable[groundTargetLock].flags & TARGETF_BOAT)) {
            projectiles[newIdx].targetLock = groundTargetLock;
        }

        /* A2A missiles (WCLASS_AIR_TO_AIR): remember the air contact the HUD had locked
           (airTargetLock, a mapPlaneList index) so the shot tracks that specific
           target for its whole flight — trackAircraft() reuses this rather than
           re-acquiring the nearest contact each frame. Firing without an air lock
           (airTargetLock == -1) leaves targetLock -1 → boresight nearest-scan. */
        if (airTargetLock >= 0 && weaponSpecs[spec].weaponClass == WCLASS_AIR_TO_AIR) {
            projectiles[newIdx].targetLock = airTargetLock;
        }

        if (spec == WEAPONSPEC_RTBOMB) {
            projectiles[newIdx].pitch = (int16)0xc000;
            projectiles[newIdx].speed = 1;
        }

        firedMissileSlot = newIdx;
        msgSet(playerWeapons[weaponIdx].longName);
        msgAdd(" fired");
        showTopMessage(stringBuffer);

        makeSound(weaponSpecs[spec].lockRange != 0 ? SOUND_MISSILE_FIRED : SOUND_BOMB_RELEASED, 2);

        directorViewObject(newIdx, 1);
    }

    if (rightPanelState == PANEL_WEAPONS) {
        refreshActivePanel(PANEL_WEAPONS);
    }
}

void testInsideObject(int16 mapX, int16 mapY, int16 alt) {
    insideObjectCount = 0;
    testInsideNearestObject((int32)mapX << WORLD_COORD_SHIFT, (uint32)(((int32)MAP_SIZE - mapY) << WORLD_COORD_SHIFT), (int32)alt);
}
