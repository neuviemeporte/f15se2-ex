/* egtarget.c — target lock, HUD overlay, world->HUD projection and range/bearing helpers */
#include "eg3dmap.h"
#include "eg3dview.h"
#include "egcode.h"
#include "egcombat.h"
#include "egdata.h"
#include "egflight.h"
#include "egframe.h"
#include "egmath.h"
#include "egmsg.h"
#include "egdraw.h"
#include "egtacmap.h"
#include "egtarget.h"
#include "egthreat.h"
#include "egtypes.h"
#include "egscope.h"
#include "log.h"
#include "r2d.h"
#include "r3dmesh.h"
#include "const.h"

#include "comm.h"

#include <dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <memory.h>

int16 hasLock = 0;
int16 targetRange = 0;
int16 targetDir = 0;

/* Private helpers for this translation unit. */
int32 rotateVectorComponent(int16 axis, int16 vecX, int16 vecY, int16 vecZ);
void drawTargetBox(int16, int16, int16, int16);
void drawTargetBoxF(float centerX, float centerY, int size, int mode);
void drawMissileLock(void);
void drawTargetLabel(const char *, int16, int16);
void buildRangeString(int16 rangeRaw);
void projectWorldToHudFine(int32 fineX, int32 fineY, int fineZ);

/* Ground target select, once per sim step. Searches when there is no lock or the T key
 * asked for the next target (both have TARGETLOCK_NEXT set). An automatic lock is renewed
 * every 16th step, one the player designated is kept. */
void selectGroundTarget(void) {
    int16 objIndex, targetScore, maxRange, best;

    if (autoLockPauseFrames != 0) {
        autoLockPauseFrames--;
    }

    if (!(groundTargetLock & TARGETLOCK_NEXT)) {
        if (frameTick & 0x0f) return;
        if (lockHeldFlag != 0) return;
    }
    if (rightPanelState != PANEL_TRACKCAM) return;
    if (autoLockPauseFrames != 0) return;
    if (curCombatMode == WEAPONTYPE_AIR_TO_AIR) return;
    if (curViewNo & VIEWF_EXTERNAL) return;

    if (!(groundTargetLock & TARGETLOCK_NEXT)) {
        groundTargetLock = -1;
    }

    maxRange = (int16)(100 << (6 - (uint8)nightMode));

    if (groundTargetLock != -1) {
        objIndex = groundTargetLock - TARGETLOCK_NEXT;
        targetScore = computeMapTargetRange(objIndex) - 1;
        if (targetObjectTable[objIndex].threatType != 0) {
            targetScore -= 0x280;
        }
        if (objIndex < FIRST_REAL_ITEM) {
            targetScore -= 0x0a00;
        }
        if (abs((int16)(ourHeading + eyeDirectionDelta - targetDir)) > 0x2000) {
            targetScore = -32000;
        } else {
            lockHeldFlag = 1;
        }
    } else {
        lockHeldFlag = 0;
        targetScore = -32000;
    }

    best = -1;
    for (objIndex = 1; objIndex < mapObjTotal; objIndex++) {
        computeMapTargetRange(objIndex);
        if (abs((int16)(ourHeading + eyeDirectionDelta - targetDir)) < 0x1800 &&
            objIndex + TARGETLOCK_NEXT != groundTargetLock && !(targetObjectTable[objIndex].flags & TARGETF_DESTROYED)) {
            if (targetObjectTable[objIndex].threatType != 0) {
                targetRange -= 0x280;
            }
            if (objIndex == targetData[0].targetIdx || objIndex == targetData[1].targetIdx) {
                targetRange -= 0x0a00;
            }
            if (maxRange > targetRange && targetScore < targetRange) {
                best = objIndex;
                maxRange = targetRange;
            }
        }
    }

    if (best & TARGETLOCK_NEXT) {
        if (groundTargetLock == -1) {
            autoLockPauseFrames = 4;
        } else {
            groundTargetLock = -1;
        }
    } else {
        groundTargetLock = best;
        trackedTargetIsKilled = 0;
    }
}

/* Air target select, once per sim step. */
void selectAirTarget(void) {
    int16 objIndex, targetScore, maxRange, best, airSelect;

    maxRange = (int16)(0x4b << (6 - (uint8)nightMode));

    /* TARGETLOCK_NEXT means "(re)acquire": either no current
       lock (-1) or the T key just requested the next target. With an A2A missile
       selected the lock is then sticky (T cycles, like the ground-target lock);
       other weapons keep auto-acquiring the nearest contact every step. */
    if (airTargetLock & TARGETLOCK_NEXT) {
        airSelect = 1;
        /* Asked for the next target: only look further away than the current one */
        if (airTargetLock != -1) {
            objIndex = airTargetLock - TARGETLOCK_NEXT;
            targetScore = computePlayerRange(mapPlaneList[objIndex].mapX, mapPlaneList[objIndex].mapY, 1);
            if (abs((int16)(ourHeading + eyeDirectionDelta - targetDir)) > 0x2000) {
                targetScore = 0;
            }
        } else {
            targetScore = 0;
        }
    } else if (curCombatMode == WEAPONTYPE_AIR_TO_AIR &&
               (mapPlaneList[airTargetLock].flags & (AIRCRAFTF_PRESENT | AIRCRAFTF_SHOT_DOWN)) == AIRCRAFTF_PRESENT) {
        /* A2A missile selected and the designated target is still a live
           contact: hold the lock (T cycles to the next one). */
        airSelect = 0;
        targetScore = 0;
    } else {
        airSelect = 1;
        targetScore = 0;
    }

    best = -1;
    if (airSelect && !(curViewNo & VIEWF_EXTERNAL)) {
        for (objIndex = 0; objIndex < mapPlanesNumber; objIndex++) {
            if ((mapPlaneList[objIndex].flags & (AIRCRAFTF_PRESENT | AIRCRAFTF_SHOT_DOWN)) != AIRCRAFTF_PRESENT) continue;
            if (mapPlaneList[objIndex].speed == 0) continue;

            computePlayerRange(mapPlaneList[objIndex].mapX, mapPlaneList[objIndex].mapY, 1);
            if (targetRange >= 4800 && directorMode == 0) continue;
            if (maxRange > targetRange && targetScore < targetRange &&
                abs((int16)(ourHeading + eyeDirectionDelta - targetDir)) < 0x2000) {
                maxRange = targetRange;
                best = objIndex;
            }
        }
    }

    if (best != -1) {
        airTargetLock = best;
        trackedTargetIsKilled = 0;
    }
    if (airTargetLock & TARGETLOCK_NEXT) {
        airTargetLock = -1;
    }
}

/* Draw the aircraft, missiles, smoke and wreck. */
void updateTargetsAndDrawObjects(void) {
    int16 depthShift, objIndex, deckAltitude;
    int16 lodM, planeModelDepth, planeFineDepth;

    /* The target view draws the player's plane here instead of further down. */
    if (curViewNo == VIEW_TARGET) {
        drawWorldObject(MODEL_F15, (int32)playerJetFinePosX, DRAW_WORLD_SIZE - playerJetFinePosY,
                        scaledAltitude + 0x10, ourHeading, ourPitch, ourRoll, 2);
    }

    /* Smoke */
    for (objIndex = 0; objIndex < 8; objIndex++) {
        if (particles[objIndex].mapX != 0) {
            projectWorldToHud(particles[objIndex].mapX,
                              particles[objIndex].mapY,
                              particles[objIndex].alt);
            if (screenProjectedDist < 0 && screenProjectedDist > -0x100) {
                drawWorldObject(
                    ((smokeParticleSlot - objIndex) & 7) < 4 ? MODEL_SMOKE_NEW : MODEL_SMOKE_OLD,
                    (int32)(uint16)particles[objIndex].mapX << WORLD_COORD_SHIFT,
                    (int32)(uint16)particles[objIndex].mapY << WORLD_COORD_SHIFT,
                    particles[objIndex].alt, 0,
                    particles[objIndex].spin, 0, 0);
            }
        }
    }

    /* depthShift is the original distance/altitude "spottability" zoom: with a far
       target (or high altitude) it right-shifts world objects' positions in
       drawWorldObject to draw them as if closer — bigger — without scaling their
       geometry, so distant aircraft/scenery balloon and then shrink to true size as
       the range closes. Detail level 4 ("no LOD tricks") disables it, so world
       objects hold true perspective size at any range (far ones resolve to the
       spottable single-pixel dot via the model-depth gate instead of ballooning). */
    if (graphicsDetails >= 4) {
        depthShift = 0;
    } else {
        depthShift = (cockpitVisible != 0 && (uint16)(nearestBaseRangeFound + scaledAltitude) > 1500) ? 1 : 0;
        if (cockpitVisible != 0 && (uint16)(nearestBaseRangeFound + scaledAltitude) > 4000) {
            depthShift = 2;
        }
    }

    /* Detail level 4 widens the depth band over which an air contact resolves
       from a single pixel (the drawViewportLine fallback below) to a full model,
       reaching -0x100 — the engine's established far model range (cf. the
       particle/wreck loops, which draw models out to -0x100). Levels 0-3 keep the
       original -0x20 gate. */
    lodM = (graphicsDetails >= 4) ? 8 : 1;
    planeModelDepth = -0x20 * lodM; /* dot -> model gate: -0x20 (normal) / -0x100 (detail 4) */
    planeFineDepth = -0x10 * lodM;  /* coarse -> fine model: -0x10 (normal) / -0x80 (detail 4) */

    for (objIndex = 0; objIndex < mapPlanesNumber; objIndex++) {
        if (!(mapPlaneList[objIndex].flags & AIRCRAFTF_PRESENT))
            continue;

        if (computeAircraftRange(objIndex) >= 4800 && directorMode == 0)
            continue;

        projectWorldToHud(mapPlaneList[objIndex].mapX, mapPlaneList[objIndex].mapY, mapPlaneList[objIndex].alt);

        if (screenProjectedDist >= 0)
            continue;

        screenProjectedDist = (int16)(screenProjectedDist >> depthShift);

        if (screenProjectedDist > planeModelDepth) {
            if (mapPlaneList[objIndex].alt < 999 && nightMode == 0) {
                deckAltitude = 0;
                if ((targetObjectTable[landingBaseIndex].flags & TARGETF_CARRIER) &&
                    abs(mapPlaneList[objIndex].mapX - targetObjectTable[landingBaseIndex].mapX) < landingStripHalfSizeX >> WORLD_COORD_SHIFT &&
                    abs(mapPlaneList[objIndex].mapY - targetObjectTable[landingBaseIndex].mapY) < landingStripHalfSizeY >> WORLD_COORD_SHIFT) {
                    deckAltitude = CARRIER_DECK_ALTITUDE;
                }
                if (scaledAltitude != CARRIER_DECK_ALTITUDE || deckAltitude == CARRIER_DECK_ALTITUDE) {
                    drawAircraftShadow(
                                    aircraftTypes[mapPlaneList[objIndex].spec].viewModelId[(screenProjectedDist > planeFineDepth) ? 0 : 1],
                                    mapPlaneList[objIndex].worldX, mapPlaneList[objIndex].worldY,
                                    deckAltitude, mapPlaneList[objIndex].heading,
                                    mapPlaneList[objIndex].pitch, mapPlaneList[objIndex].bank,
                                    (int16)(2 - signOf(depthShift)));
                }
            }

            /* Draw the target */
            drawWorldObject(
                aircraftTypes[mapPlaneList[objIndex].spec].viewModelId[(screenProjectedDist > planeFineDepth) ? 0 : 1],
                mapPlaneList[objIndex].worldX, mapPlaneList[objIndex].worldY, mapPlaneList[objIndex].alt,
                mapPlaneList[objIndex].heading, mapPlaneList[objIndex].pitch,
                mapPlaneList[objIndex].bank, 2 - depthShift);
        } else {
            setDrawColor(COLOR_WHITE);
            drawViewportLine(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
        }
    }

    /* Missiles and bombs */
    for (objIndex = 0; objIndex < PROJECTILE_COUNT; objIndex++) {
        if (projectiles[objIndex].ttl != 0) {
            projectWorldToHud(projectiles[objIndex].mapX, projectiles[objIndex].mapY, projectiles[objIndex].alt);

            if (vtxScratch.vproj.x.lo == -1) continue;

            if (screenProjectedDist > -0x20) {
                drawWorldObject(weaponSpecs[projectiles[objIndex].specIdx].modelId,
                                g_projInterpX[objIndex],
                                g_projInterpY[objIndex],
                                projectiles[objIndex].alt,
                                projectiles[objIndex].heading, projectiles[objIndex].pitch,
                                projectiles[objIndex].bank + 0x2000,
                                ((curViewNo & VIEWF_EXTERNAL) && curViewNo != VIEW_TARGET) ? 3 : 1);
            } else {
                setDrawColor(objIndex < PROJECTILE_ENEMY_COUNT ? COLOR_LIGHTRED : COLOR_FLAMING);
                drawViewportLine(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
            }
        }
    }

    /* The parachute of the last aircraft that was shot down */
    if (shotDownPlaneHeight > 0) {
        projectWorldToHud(shotDownPlaneX, shotDownPlaneY, shotDownPlaneHeight);
        if (screenProjectedDist < 0 && screenProjectedDist > -0x100) {
            drawWorldObject(MODEL_PARACHUTE,
                            (int32)(uint16)shotDownPlaneX << WORLD_COORD_SHIFT,
                            (int32)(uint16)shotDownPlaneY << WORLD_COORD_SHIFT,
                            shotDownPlaneHeight, 0, 0, 0,
                            debrisClimbRate > 0 ? 4 : 3);
        }
    }

    /* The player's aircraft and its shadow */
    if (!(curViewNo & VIEWF_EXTERNAL)) return;
    if (curViewNo == VIEW_TARGET) return;
    if (scaledAltitude == 0 && ejected != 0) return;

    drawWorldObject(((ownAircraftFlags & PLAYERF_GEAR_UP) == 0) + MODEL_F15, (int32)playerJetFinePosX,
                    DRAW_WORLD_SIZE - playerJetFinePosY, scaledAltitude + 0x10, ourHeading, ourPitch, ourRoll,
                    2 - depthShift);

    if ((uint16)scaledAltitude < 1000 && nightMode == 0) {
        drawAircraftShadow(((ownAircraftFlags & PLAYERF_GEAR_UP) == 0) + MODEL_F15,
                        (int32)playerJetFinePosX, DRAW_WORLD_SIZE - playerJetFinePosY,
                        surfaceGroundHeight, ourHeading, ourPitch, ourRoll, 2);
    }
}

/* World-space radius of an explosion burst, in fine map units (the alt axis
 * shares the same 1/32-coarse scale). Tunable by eye. */
static const int EXPLOSION_WORLD_RADIUS = 0x20;

/* Gun hit box for aircraft, sized to the actual model. The original hit test
 * used a flat radius (0x200/isqrt(framesPerSecond*4+8), ~64 map units at full
 * rate / difficulty 0) for every target, so a bomber and a fighter shared the
 * same oversized box and shots well off-target still scored. Instead we derive
 * the box from each type's 3D model bounding size, computed once at load.
 *
 * s_aircraftModelRadius[spec] is the model-space bounding-cube half-extent of
 * the type's near view model, in model units; 1 model unit == 2 fine world units
 * (drawWorldObject scale at true size), so *2 converts to the fine units the
 * swept hit test works in. Fighters come out ~30 (=>~60 fine), bombers ~64.
 *
 * The hit test is a point-to-segment distance: because rounds are only sampled
 * once per 15 Hz sim step they leap many units between samples, so a box that
 * exactly hugs a ~60-fine plane is nearly unhittable by point sampling. Testing
 * the round's swept path this step (pos-vel .. pos) against the target sphere
 * makes the tight, model-sized box actually connect. GUN_AIRCRAFT_HIT_SCALE_Q8
 * is a Q8 slack on the radius (256 = exactly the model bound). */
static const int GUN_AIRCRAFT_HIT_SCALE_Q8 = 256;
/* Gun-vs-ground box, Q8 slack on the ground target's world-shape footprint.
 * GROUND_HIT_MIN_MAP keeps tiny/point-model targets (footprint ~0) hittable
 * against the coarse ground-impact sampling, while staying far tighter than the
 * original flat 12-map radius. */
static const int GUN_GROUND_HIT_SCALE_Q8 = 256;
static const int GROUND_HIT_MIN_MAP = 6;

/* Model-space bounding half-extents (model units). Aircraft models come from the
 * constant 15FLT.3D3, world (ground/tile) shapes from the per-theater region, so
 * both are refilled each mission by computeHitRadii(). */
static int16 s_aircraftModelRadius[19];
static int16 s_worldShapeRadius[OBJECT_KIND_COUNT]; /* indexed by (objectIdx & OBJECT_ID_MASK), cf. regionShapeOffsets[] */

void computeHitRadii(void) {
    const uint8 *base = (const uint8 *)world3dData;
    const uint8 *limit = base + WORLD3D_DATA_SIZE;
    int i;
    for (i = 0; i < 19; i++)
        s_aircraftModelRadius[i] =
            (int16)r3dmesh_boundRadius(base + shapeDataOffset(aircraftTypes[i].viewModelId[0]), limit);
    /* Cover the appended photo/target models too: they sit at regionShapeOffsets[regionShapeCount]
     * and [regionShapeCount+1] (eg3dload.c), past the main region shapes, and ground
     * targets reference them by objectIdx. */
    for (i = 0; i <= (int)regionShapeCount + 1 && i < 100; i++)
        s_worldShapeRadius[i] = (int16)r3dmesh_boundRadius(base + regionShapeOffsets[i], limit);
}

/* Model bounding half-extent (model units) of an aircraft type / a ground
 * (tile-object) target's world shape, for hit-box sizing across weapons. */
int aircraftModelRadius(int spec) {
    if (spec < 0 || spec >= 19) spec = 0;
    return s_aircraftModelRadius[spec];
}
int groundModelRadius(int objectIdx) {
    int s = objectIdx & OBJECT_ID_MASK;
    return (s >= 0 && s < 100) ? s_worldShapeRadius[s] : 0;
}

/* Ground target gun/impact radius in map units, Q8-scaled and difficulty-tightened. */
static int groundHitRadiusMap(int objectIdx) {
    int r = (groundModelRadius(objectIdx) * GUN_GROUND_HIT_SCALE_Q8) >> (8 + 4);
    if (r < GROUND_HIT_MIN_MAP) r = GROUND_HIT_MIN_MAP;
    r /= (difficulty + 1);
    return r < 1 ? 1 : r;
}

/* Model-derived gun hit radius (fine world units) for a target, with the
 * original difficulty tightening kept (higher difficulty -> smaller). */
static int aircraftGunRadiusFine(int spec) {
    int r;
    if (spec < 0 || spec >= 19) spec = 0;
    r = ((int)s_aircraftModelRadius[spec] * 2 * GUN_AIRCRAFT_HIT_SCALE_Q8) >> 8;
    r /= (difficulty + 1);
    return r < 1 ? 1 : r;
}

/* Shortest wrapped delta on the 21-bit fine world torus (BULLET_FINE_MASK). */
static long fineWrapDelta(long d) {
    d &= BULLET_FINE_MASK;
    if (d & ((BULLET_FINE_MASK + 1) >> 1)) d -= (BULLET_FINE_MASK + 1);
    return d;
}

/* Squared closest-approach distance (fine units) between the round trackNo's swept
 * path this step (previous pos = pos-vel, to current pos) and target planeSlot's
 * center. X/Y wrap on the world torus; alt does not. */
static long roundToTargetDist2(int trackNo, int planeSlot) {
    long ax = fineWrapDelta((long)tracerTrailList[trackNo].posX - ((long)mapPlaneList[planeSlot].mapX << 5));
    long ay = fineWrapDelta((long)tracerTrailList[trackNo].posY - ((long)mapPlaneList[planeSlot].mapY << 5));
    long az = (long)tracerTrailList[trackNo].alt - (long)mapPlaneList[planeSlot].alt;
    /* segment vector = the round's per-step travel (= velocity) */
    long vx = tracerTrailList[trackNo].velX, vy = tracerTrailList[trackNo].velY, vz = tracerTrailList[trackNo].velZ;
    long seg2 = vx * vx + vy * vy + vz * vz;
    long cx, cy, cz;
    if (seg2 == 0) {
        cx = ax; cy = ay; cz = az;
    } else {
        /* project the previous endpoint (a - v) onto the segment, clamped */
        long dot = -((ax - vx) * vx + (ay - vy) * vy + (az - vz) * vz);
        long t256 = dot <= 0 ? 0 : (dot >= seg2 ? 256 : (dot * 256 / seg2));
        cx = (ax - vx) + vx * t256 / 256;
        cy = (ay - vy) + vy * t256 / 256;
        cz = (az - vz) + vz * t256 / 256;
    }
    return cx * cx + cy * cy + cz * cz;
}

/* Test a round against an aircraft; nonzero when it hits. Only a hit near the
 * center brings the aircraft down. */
static int hitAircraft(int trackNo, int planeSlot) {
    int rFine = aircraftGunRadiusFine(mapPlaneList[planeSlot].spec);
    long d2 = roundToTargetDist2(trackNo, planeSlot);
    long r2 = (long)rFine * rFine;

    if (d2 >= r2) return 0;

    mapPlaneList[planeSlot].flags |= AIRCRAFTF_NEAR_MISS;
    detonationAnimTimer = 1;

    if (d2 * 4 < r2) {
        destroyAircraft((int16)planeSlot);
        msgAdd(" destroyed by gunfire");
        showTopMessage(stringBuffer);
        detonationAnimTimer = 8;
        tracerTrailList[trackNo].posX = 0;
    }
    return 1;
}

/* Test an enemy round against the player; nonzero when it hits. */
static int hitPlayer(int trackNo, int16 bx, int16 by) {
    int dist = (abs((int16)(tracerTrailList[trackNo].alt - scaledAltitude)) >> WORLD_COORD_SHIFT) + abs((int16)(bx - jetCoarsePosX)) + abs((int16)(by - jetCoarsePosY));

    if (dist >= 0x20) return 0;

    showTopMessage("Hit by gunfire");
    if (0x20 / (4 - difficulty) > dist) {
        damagePlayer();
    }
    return 1;
}

/* A round reaching the ground at recentBlastSiteXPos/recentBlastSiteYPos. */
static void hitGround(void) {
    int pointX, pointY, featureIdx;

    featureIdx = findOrPlaceTarget(recentBlastSiteXPos, recentBlastSiteYPos);
    if (featureIdx != -1 && !(targetObjectTable[featureIdx].flags & TARGETF_DESTROYED)) {
        pointX = (int16)(placedTileResult->x >> WORLD_COORD_SHIFT);
        pointY = MAP_SIZE - (int16)(placedTileResult->y >> WORLD_COORD_SHIFT);

        if (rangeApprox(recentBlastSiteXPos - pointX, recentBlastSiteYPos - pointY) <
                groundHitRadiusMap(targetObjectTable[featureIdx].objectIdx) &&
            (targetObjectTable[featureIdx].objectIdx & OBJECT_ID_MASK) != groundWreckageObjectShape[0]) {
            destroyGroundTarget((int16)featureIdx);
            msgAdd(" destroyed by gunfire");
            showTopMessage(stringBuffer);
            detonationAnimTimer = 8;
            recentBlastSiteZPos = 0;
        }
    }
}

/* Gun hits, once per sim step after the rounds have moved. The original tested
 * them while drawing, so a round off the screen passed through everything. */
void checkBulletHits(void) {
    int isHit, trackNo, planeSlot, dist, gunSize;
    int16 bx, by;

    gunSize = 0x200 / isqrt((int16)(framesPerSecond * 4 + 8));

    for (trackNo = 0; trackNo < bulletEntryCount + 4; trackNo++) {
        if (tracerTrailList[trackNo].posX == 0) continue;

        isHit = 0;
        bx = (int16)(tracerTrailList[trackNo].posX >> 5);
        by = (int16)(tracerTrailList[trackNo].posY >> 5);

        if (trackNo < bulletEntryCount) {
            for (planeSlot = 0; planeSlot < mapPlanesNumber; planeSlot++) {
                if ((mapPlaneList[planeSlot].flags & (AIRCRAFTF_PRESENT | AIRCRAFTF_SHOT_DOWN)) == AIRCRAFTF_PRESENT) {
                    dist = (abs((int16)(tracerTrailList[trackNo].alt - mapPlaneList[planeSlot].alt)) >> WORLD_COORD_SHIFT) +
                           abs((int16)(bx - mapPlaneList[planeSlot].mapX)) +
                           abs((int16)(by - mapPlaneList[planeSlot].mapY));

                    /* Broad phase (cheap, and bounds the squared math below): only
                     * targets within the old generous radius are worth the precise
                     * swept-path test against the model-sized box. */
                    if (dist < gunSize / (difficulty + 1)) {
                        isHit |= hitAircraft(trackNo, planeSlot);
                    }
                }
            }
        } else {
            isHit = hitPlayer(trackNo, bx, by);
        }

        if (isHit) {
            recentBlastSiteXPos = bx;
            recentBlastSiteYPos = by;
            recentBlastSiteZPos = (int16)tracerTrailList[trackNo].alt;
            detonationAnimTimer = -1;
        }

        if (tracerTrailList[trackNo].alt < 0) {
            if (detonationAnimTimer <= 0) {
                recentBlastSiteXPos = bx;
                recentBlastSiteYPos = by;
                recentBlastSiteZPos = (int16)tracerTrailList[trackNo].alt;
                detonationAnimTimer = -1;
            }
            tracerTrailList[trackNo].posX = 0;
            hitGround();
        }
    }
}

/* Age the explosion burst by one sim step. Runs before anything in the step can
 * start a new burst, so a burst of 1 is still drawn until the next step. */
void tickHitEffect(void) {
    if (detonationAnimTimer != 0) {
        detonationAnimTimer -= signOf((int16)detonationAnimTimer);
    }
    if (detonationAnimTimer == 0) {
        trackedTargetIsKilled = 0;
    }
}

/* Cannon tracers + explosion sparks as real world-space 3D line geometry
 * (drawWorldLine): submitted into the scene BEFORE r3d_endScene so the software
 * depth sort occludes them and the GL backend z-tests + fogs them. Kept separate
 * from drawHudAndResolveGunfire (which does the 2D HUD symbology) so the effects join
 * the 3D pass. */
void drawWorldEffects(void) {
    int tmp, trackNo, radius, dist, prevX;

    for (trackNo = 0; trackNo < bulletEntryCount + 4; trackNo++) {
        long ax, ay, az, ex, ey, ez;
        if (tracerTrailList[trackNo].posX == 0) continue;

        /* Render-interpolated position: rounds fly straight at constant speed,
         * so pos + vel*alpha is exact between sim steps (no snapshots needed). */
        ax = (tracerTrailList[trackNo].posX + (((int32)tracerTrailList[trackNo].velX * g_renderAlphaQ12) >> 12)) & BULLET_FINE_MASK;
        ay = (tracerTrailList[trackNo].posY + (((int32)tracerTrailList[trackNo].velY * g_renderAlphaQ12) >> 12)) & BULLET_FINE_MASK;
        az = tracerTrailList[trackNo].alt + (((int32)tracerTrailList[trackNo].velZ * g_renderAlphaQ12) >> 12);
        ex = (ax + (tracerTrailList[trackNo].velX >> 1)) & BULLET_FINE_MASK;
        ey = (ay + (tracerTrailList[trackNo].velY >> 1)) & BULLET_FINE_MASK;
        ez = az + (tracerTrailList[trackNo].velZ >> 1);

        projectWorldToHudFine((int32)ax, (int32)ay, (int)az);
        prevX = vtxScratch.vproj.x.lo;
        projectWorldToHudFine((int32)ex, (int32)ey, (int)ez);
        if (vtxScratch.vproj.x.lo == -1 || prevX == -1) continue;

        /* The projectWorldToHudFine pair above gates on-screen visibility (as the
         * original did); the tracer itself is a real world-space 3D segment
         * (round -> half a velocity-step ahead) so it perspective-projects,
         * occludes and hazes with the scene instead of overlaying a flat line. */
        drawWorldLine(ax, ay, (int)az, ex, ey, (int)ez,
                      trackNo < bulletEntryCount ? 0x0d : 0x0c);
    }

    if (detonationAnimTimer != 0) {
        /* Explosion burst as world-space 3D sparks radiating from the hit point:
         * each is a real line (drawWorldLine) so the star has perspective, occludes
         * and hazes — not a flat screen-space starburst. The projectWorldToHud call
         * only gates on-screen visibility (the sparks are re-randomised every frame
         * the timer is active, giving the flicker). radius is a WORLD radius (fine
         * map units), so the burst shrinks with distance instead of a screen-px fan. */
        projectWorldToHud(recentBlastSiteXPos, recentBlastSiteYPos, recentBlastSiteZPos);
        if (vtxScratch.vproj.x.lo != -1) {
            long hx = (long)(uint16)recentBlastSiteXPos << 5;
            long hy = (long)(uint16)recentBlastSiteYPos << 5;
            radius = EXPLOSION_WORLD_RADIUS;
            for (trackNo = 0; trackNo < 8; trackNo++) {
                int color = randomRange(4) + COLOR_LIGHTRED;
                long ex, ey, ez;
                if (recentBlastSiteZPos > 0) {
                    /* airburst: scatter in a world-space sphere around the hit */
                    ex = hx + randomRange(radius << 1) - radius;
                    ey = hy + randomRange(radius << 1) - radius;
                    ez = recentBlastSiteZPos + randomRange(radius << 1) - radius;
                } else {
                    /* ground burst: fan horizontally and plume upward */
                    tmp = randomRange(0x8000) - 0x4000;
                    dist = randomRange(radius);
                    ex = hx + sinMul((int16)tmp, (int16)dist);
                    ey = hy - cosMul((int16)tmp, (int16)dist);
                    ez = recentBlastSiteZPos + randomRange(radius);
                }
                drawWorldLine(hx, hy, recentBlastSiteZPos, ex, ey, (int)ez, color);
            }
        }
    }
}

/* Box on the locked ground target, and whether the selected weapon can hit it. */
static void drawGroundLock(void) {
    int targetFlag, missileSpec, canFit;

    projectWorldToHudFine((int32)targetObjectTable[groundTargetLock].mapX << 5,
                          (int32)targetObjectTable[groundTargetLock].mapY << 5, 0);

    missileSpec = playerWeapons[weaponSlots[weaponSlotIndex].weaponIdx].specIndex;

    if (missileSpec == WEAPONSPEC_LGBOMB && computeMapTargetRange(groundTargetLock) < (scaledAltitude >> WORLD_COORD_SHIFT) * 5 && screenProjectedDist < 0) {
        hasLock = 1;
    }

    if (vtxScratch.vproj.x.lo != -1) {

        setDrawColor(nightMode != 0 ? COLOR_DARKGRAY : COLOR_BLACK);
        targetFlag = 0;

        canFit = weaponEffectOnTarget(weaponSlots[weaponSlotIndex].weaponIdx, groundTargetLock) != 0 ? 4 : 0;

        // The HARM only homes in on active targets.
        if (canFit != 0 && (weaponSpecs[missileSpec].weaponClass != WCLASS_ANTI_RADAR || targetObjectTable[groundTargetLock].threatType != 0)) {
            if (weaponSlots[weaponSlotIndex].ammo != 0) {
                setDrawColor(COLOR_WHITE);
                if ((rangeApprox(vtxScratch.vproj.x.lo - 160, vtxScratch.vproj.y.lo - 56) < 48 || hasLock != 0) &&
                    -screenProjectedDist / 7 < weaponSpecs[missileSpec].lockRange &&
                    weaponSpecs[missileSpec].weaponClass != WCLASS_AIR_TO_AIR) {
                    if (weaponSpecs[missileSpec].weaponClass != WCLASS_GUIDED_BOMB || hasLock != 0) {
                        hasLock = 1;
                        targetFlag = 1;
                        if (weaponSpecs[missileSpec].lockRange > (-screenProjectedDist >> 2)) {
                            setDrawColor(COLOR_LIGHTRED);
                        }
                    }
                } else {
                    hasLock = 0;
                }
            }
        } else {
            if (missileSpec != -1) {
                setDrawColor(nightMode != 0 ? COLOR_DARKGRAY : COLOR_BLACK);
            }
            hasLock = 0;
        }

        drawTargetBoxF(g_hudProjXf, g_hudProjYf, canFit != 0 ? canFit + 5 : 9, targetFlag);
    }
}

static void drawTrackedGroundTarget(void) {
    int targetNo;

    targetNo = groundTargetLock & TARGETLOCK_MASK;

    /* Ground targets only carry coarse map coords; scale to the fine
     * (mapX<<5) space drawTargetView now differences against playerJetFinePosX. */
    drawTargetView(getTargetShape((int16)targetNo),
                   (int32)targetObjectTable[targetNo].mapX << 5,
                   (int32)targetObjectTable[targetNo].mapY << 5,
                   0, 0, 0, 0, 1, -1);
    drawMissileLock();
    buildRangeString(computeMapTargetRange((int16)targetNo));
    drawStringActivePage(stringBuffer, 244, 170, COLOR_WHITE);

    msgSet(placeNames[targetObjectTable[targetNo].objectIdx & OBJECT_ID_MASK]);
    drawStringActivePage(stringBuffer, 268 - (int16)strlen(stringBuffer) * 2, 130, COLOR_WHITE);

    if ((int16)strlen(placeNames[targetObjectTable[targetNo].placeIdx]) != 0) {
        msgSet(strlen(placeNames[targetObjectTable[targetNo].objectIdx & OBJECT_ID_MASK]) != 0 ? " at " : "");
        msgAdd(placeNames[targetObjectTable[targetNo].placeIdx]);
        drawStringActivePage(stringBuffer, 268 - (int16)strlen(stringBuffer) * 2, 136, COLOR_WHITE);
    }

    if (curCombatMode == WEAPONTYPE_UNUSED) {
        projectWorldToHudFine((int32)targetObjectTable[groundTargetLock].mapX << 5,
                              (int32)targetObjectTable[groundTargetLock].mapY << 5, 0);
        setDrawColor(COLOR_WHITE);
        drawTargetBoxF(g_hudProjXf, g_hudProjYf, 8, 0);
    } else if (targetData[0].targetIdx == groundTargetLock) {
        drawStringActivePage(egPrimaryTarget, 236, 142, COLOR_WHITE);
    } else if (targetData[1].targetIdx == groundTargetLock) {
        drawStringActivePage("Secondary Target", 236, 142, COLOR_WHITE);
    } else if (!(frameTick & 1) &&
               ((difficultyTier < 2 && (unitSideTable[targetObjectTable[targetNo].objectIdx & OBJECT_ID_MASK] & (UNITSIDE_FRIENDLY | UNITSIDE_RESTRICTED)) != 0) ||
                (targetObjectTable[targetNo].flags & (TARGETF_NEUTRAL | TARGETF_FRIENDLY)) != 0 ||
                (mapCellSides[(uint16)targetObjectTable[targetNo].mapY >> MAP_CELL_SHIFT][(uint16)targetObjectTable[targetNo].mapX >> MAP_CELL_SHIFT] &
                 MAPCELL_NO_TARGETS) != 0)) {
        drawStringActivePage("No Target", 252, 142, COLOR_WHITE);
    }

    if (abs((int16)((ourHeading + eyeDirectionDelta) - targetDir)) > 0x2000) {
        groundTargetLock = -1;
    }
}

/* Box on the locked aircraft, and whether the selected missile can hit it. */
static void drawAirLock(void) {
    int targetFlag, missileSpec;

    projectWorldToHudFine(mapPlaneList[airTargetLock].worldX,
                          mapPlaneList[airTargetLock].worldY,
                          mapPlaneList[airTargetLock].alt);

    if (vtxScratch.vproj.x.lo != -1) {

        setDrawColor(nightMode != 0 ? COLOR_DARKGRAY : COLOR_BLACK);
        targetFlag = 0;

        missileSpec = playerWeapons[weaponSlots[weaponSlotIndex].weaponIdx].specIndex;

        if (weaponSlots[weaponSlotIndex].ammo != 0 && weaponSpecs[missileSpec].weaponClass == WCLASS_AIR_TO_AIR) {
            setDrawColor(COLOR_WHITE);
            if (rangeApprox(vtxScratch.vproj.x.lo - 160, vtxScratch.vproj.y.lo - 56) < 48) {
                if (-screenProjectedDist >> 3 < weaponSpecs[missileSpec].lockRange) {
                    hasLock = 1;
                    targetFlag = 1;
                    if (-screenProjectedDist >> 2 < weaponSpecs[missileSpec].lockRange) {
                        setDrawColor(COLOR_LIGHTRED);
                    }
                }
            }
        }
        drawTargetBoxF(g_hudProjXf, g_hudProjYf, 9, targetFlag);
    }
}

static void drawTrackedAircraft(void) {
    int targetNo, trackNo;

    targetNo = airTargetLock & TARGETLOCK_MASK;

    /* Fine (integrated) world position, not the coarse mapX/mapY, so the
     * tracked model doesn't jitter on the ÷32 grid as the view interpolates. */
    drawTargetView(aircraftTypes[mapPlaneList[targetNo].spec].viewModelId[0],
                   mapPlaneList[targetNo].worldX,
                   mapPlaneList[targetNo].worldY,
                   mapPlaneList[targetNo].alt,
                   mapPlaneList[targetNo].heading,
                   mapPlaneList[targetNo].pitch,
                   mapPlaneList[targetNo].bank,
                   1, 1);
    drawMissileLock();
    buildRangeString((int16)rangeApprox(jetCoarsePosX - mapPlaneList[targetNo].mapX,
                                        jetCoarsePosY - mapPlaneList[targetNo].mapY));
    drawStringActivePage(stringBuffer, 244, 170, COLOR_WHITE);

    trackNo = mapPlaneList[targetNo].spec;
    msgSet(aircraftTypes[trackNo].name);
    msgAdd(aircraftTypes[trackNo].altName);
    drawStringActivePage(stringBuffer, 248, 134, COLOR_WHITE);

    if (aircraftTypes[trackNo].radarType == -1 && !(frameTick & 1)) {
        drawStringActivePage("No Target", 252, 140, COLOR_WHITE);
    }
}

/* Where a free-fall bomb released now would land. */
static void predictBombImpact(int *pointX, int *pointY) {
    int fallPitch, throwRange;

    fallPitch = computeBombFallPitch();
    throwRange = cosMul((int16)fallPitch, (int16)altitude) / (sinMul((int16)(-fallPitch), 0x20) + 1);
    *pointX = sinMul(ourHeading, (int16)throwRange) + jetCoarsePosX;
    *pointY = jetCoarsePosY - cosMul(ourHeading, (int16)throwRange);
}

/* Bomb sight: the impact point, and range bars that close in on the locked target.
 * Diverges from the original, which left the impact point unset when banked over
 * 45 degrees and then measured the range bars from it. */
void drawBombSight(void) {
    int samNum, pointX = 0, pointY = 0;

    samNum = playerWeapons[weaponSlots[weaponSlotIndex].weaponIdx].specIndex;

    if (samNum == WEAPONSPEC_FFBOMB) {
        predictBombImpact(&pointX, &pointY);
    }

    if (samNum == WEAPONSPEC_FFBOMB && abs((int16)ourRoll) < 0x2000) {
        projectWorldToHud((int16)pointX, (int16)pointY, 0);
        if (vtxScratch.vproj.x.lo == -1) {
            vtxScratch.vproj.x.lo = (int16)((sinMul(ourRoll, 96 - flightPathCueRow) << 2) / 3 + 160);
            vtxScratch.vproj.y.lo = 96;
        } else {
            setDrawColor(COLOR_LIGHTRED);
            drawTargetBox(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, 5, 1);
        }
        setDrawColor(COLOR_WHITE);
        drawHudViewLine(160, flightPathCueRow, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
    }

    if ((samNum == WEAPONSPEC_FFBOMB || samNum == WEAPONSPEC_RTBOMB) && groundTargetLock >= 0) {
        projectWorldToHud((int16)(targetObjectTable[groundTargetLock].mapX + sinMul(ourHeading, 0x80)),
                          (int16)(targetObjectTable[groundTargetLock].mapY - cosMul(ourHeading, 0x80)),
                          scaledAltitude);

        if (vtxScratch.vproj.x.lo != -1) {
            if (samNum == WEAPONSPEC_FFBOMB) {
                screenProjectedDist = clampRange(
                    (int16)(rangeApprox(pointX - targetObjectTable[groundTargetLock].mapX,
                                        pointY - targetObjectTable[groundTargetLock].mapY) >>
                            3),
                    0x0000, 0x0040);
            } else {
                screenProjectedDist = clampRange(computeMapTargetRange(groundTargetLock) >> 3, 0x0000, 0x0040);
            }
            setDrawColor(COLOR_LIGHTRED);
            drawViewportLine(159 - screenProjectedDist, 33, 159 - screenProjectedDist, 30);
            drawViewportLine(screenProjectedDist + 160, 33, screenProjectedDist + 160, 30);
            drawViewportLine(159 - screenProjectedDist, 30, screenProjectedDist + 160, 30);
            setDrawColor(COLOR_WHITE);
            drawHudViewLine(vtxScratch.vproj.x.lo - 4, vtxScratch.vproj.y.lo, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo - 4);
            drawHudViewLine(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo - 4, vtxScratch.vproj.x.lo + 4, vtxScratch.vproj.y.lo);
            drawHudViewLine(vtxScratch.vproj.x.lo + 4, vtxScratch.vproj.y.lo, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo + 4);
            drawHudViewLine(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo + 4, vtxScratch.vproj.x.lo - 4, vtxScratch.vproj.y.lo);
        }
    }
}

void drawHudAndResolveGunfire(void) {
    int trackNo, burstLeft;

    targetPanelWasShown = targetPanelShown;
    targetPanelShown = 0;

    for (trackNo = 0; trackNo < PROJECTILE_COUNT; trackNo++) {
        if (projectiles[trackNo].ttl != 0) {
            projectWorldToHudFine(g_projInterpX[trackNo], g_projInterpY[trackNo], projectiles[trackNo].alt);
            if (vtxScratch.vproj.x.lo != -1) {
                setDrawColor(trackNo < PROJECTILE_ENEMY_COUNT ? COLOR_YELLOW : COLOR_LIGHTGREEN);
                drawTargetBoxF(g_hudProjXf, g_hudProjYf, 6, 0);
            }
        }
    }

    if (cockpitVisible == 0) return;

    selectColorLut(nightMode != 0 ? 2 : nightMode);
    setDrawColor(COLOR_WHITE);
    drawScreenLineBothPages(SCREEN_MAXX, SCREEN_MAXY, SCREEN_MAXX, SCREEN_MAXY);
    hasLock = 0;

    if (curCombatMode == WEAPONTYPE_AIR_TO_GROUND && curViewNo == VIEW_COCKPIT && groundTargetLock >= 0) {
        drawGroundLock();
    }

    if (scopeSweepTimer > 0 && arcLabelTarget >= 0) {
        projectWorldToHudFine((int32)targetObjectTable[arcLabelTarget].mapX << 5,
                              (int32)targetObjectTable[arcLabelTarget].mapY << 5, 0);
        drawTargetLabel(placeNames[targetObjectTable[arcLabelTarget].placeIdx], (int16)arcLineColor, framesPerSecond - scopeSweepTimer);
    }

    ownAircraftFlags &= ~0x200;
    pageFront->textMode = TEXTMODE_OPAQUE_CGA;

    if (rightPanelState == PANEL_TRACKCAM && groundTargetLock != -1 &&
        (curCombatMode == WEAPONTYPE_AIR_TO_GROUND || curCombatMode == WEAPONTYPE_UNUSED)) {
        drawTrackedGroundTarget();
    }

    if (curCombatMode == WEAPONTYPE_AIR_TO_AIR && curViewNo == VIEW_COCKPIT && !(airTargetLock & TARGETLOCK_NEXT)) {
        drawAirLock();
    }

    if (rightPanelState == PANEL_TRACKCAM && curCombatMode == WEAPONTYPE_AIR_TO_AIR && airTargetLock != -1) {
        drawTrackedAircraft();
    }

    pageFront->textMode = TEXTMODE_VIEW;

    if (scopeSweepTimer > 0 && arcLabelTarget < 0) {
        trackNo = -1 - arcLabelTarget;
        projectWorldToHudFine(mapPlaneList[trackNo].worldX,
                              mapPlaneList[trackNo].worldY,
                              mapPlaneList[trackNo].alt);
        drawTargetLabel(aircraftTypes[mapPlaneList[trackNo].spec].name,
                        (int16)arcLineColor, framesPerSecond - scopeSweepTimer);
    }

    if (curCombatMode == WEAPONTYPE_AIR_TO_GROUND && curViewNo == VIEW_COCKPIT) {
        drawBombSight();
    }

    /* The animation runs one step ahead of the burst: 7 frames for a timer of 8. */
    burstLeft = abs(detonationAnimTimer) - 1;
    if (burstLeft > 0 && rightPanelState == PANEL_TRACKCAM && trackedTargetIsKilled != 0 && targetPanelShown != 0) {
        blitSprite(252, 140, (burstLeft - 8) * -32, 0x3f, 32, 32, 0);
    }

    if (rightPanelState == PANEL_TRACKCAM && targetPanelWasShown != 0 && targetPanelShown == 0) {
        fillPanelBox(TARGET_PANEL, COLOR_CYAN);
    }
}

void drawTargetBox(int16 centerX, int16 centerY, int16 size, int16 mode) {
    int16 halfHeight, left, boxTop, boxBottom, right;
    if (cockpitVisible == 0) {
        return;
    }
    if (halfScaleRender != 0) {
        size >>= 1;
    }
    halfHeight = size - (size >> 2);
    right = centerX + size;
    left = centerX - size;
    boxBottom = centerY + halfHeight;
    boxTop = centerY - halfHeight;
    if (mode == 0) {
        drawHudViewLine(left, boxTop, left, boxBottom);
        drawHudViewLine(left, boxBottom, right, boxBottom);
        drawHudViewLine(right, boxBottom, right, boxTop);
        drawHudViewLine(right, boxTop, left, boxTop);
    } else {
        drawHudViewLine(centerX, boxTop, right, centerY - (halfHeight >> 1));
        drawHudViewLine(right, centerY - (halfHeight >> 1), right, centerY + (halfHeight >> 1));
        drawHudViewLine(right, (halfHeight >> 1) + centerY, centerX, boxBottom);
        drawHudViewLine(centerX, boxBottom, left, (halfHeight >> 1) + centerY);
        drawHudViewLine(left, centerY + (halfHeight >> 1), left, centerY - (halfHeight >> 1));
        drawHudViewLine(left, centerY - (halfHeight >> 1), centerX, boxTop);
    }
}

/* Sub-pixel target box for the GL native-res overlay: identical geometry to
 * drawTargetBox but the corners are offset from the projector's fractional 320-space
 * centre (g_hudProjXf/Yf), so the box glides instead of snapping to the 320x200 grid
 * when the object is close. Box dimensions stay whole-pixel — only the centre is
 * fractional. Without a vector overlay (software backend) it falls back to the
 * integer drawTargetBox on the exact projected pixel, the faithful 320x200 raster. */
void drawTargetBoxF(float centerX, float centerY, int size, int mode) {
    int halfHeight, sz;
    float left, boxTop, right, boxBottom, hq;

    if (cockpitVisible == 0) {
        return;
    }
    if (!r2d_vectorActive()) {
        drawTargetBox(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, (int16)size, (int16)mode);
        return;
    }
    sz = size;
    if (halfScaleRender != 0) {
        sz >>= 1;
    }
    halfHeight = sz - (sz >> 2);
    right = centerX + (float)sz;
    left = centerX - (float)sz;
    boxBottom = centerY + (float)halfHeight;
    boxTop = centerY - (float)halfHeight;
    if (mode == 0) {
        drawHudViewLineF(left, boxTop, left, boxBottom);
        drawHudViewLineF(left, boxBottom, right, boxBottom);
        drawHudViewLineF(right, boxBottom, right, boxTop);
        drawHudViewLineF(right, boxTop, left, boxTop);
    } else {
        hq = (float)(halfHeight >> 1);
        drawHudViewLineF(centerX, boxTop, right, centerY - hq);
        drawHudViewLineF(right, centerY - hq, right, centerY + hq);
        drawHudViewLineF(right, centerY + hq, centerX, boxBottom);
        drawHudViewLineF(centerX, boxBottom, left, centerY + hq);
        drawHudViewLineF(left, centerY + hq, left, centerY - hq);
        drawHudViewLineF(left, centerY - hq, centerX, boxTop);
    }
}

void drawMissileLock(void) {
    int16 markX, markY;
    if (hasLock != 0 && cockpitVisible != 0) {
        drawStringActivePage("Missile Lock", 244, 150, COLOR_YELLOW);
        setDrawColor(COLOR_YELLOW);
        markX = 268;
        markY = 156;
        drawScreenLineBothPages(258, 156, 278, 156);
        drawScreenLineBothPages(markX, markY - 8, markX, markY + 8);
    }
}

void drawTargetLabel(const char *text, int16 color, int16 size) {
    if (vtxScratch.vproj.x.lo == -1) {
        return;
    }
    setDrawColor(color);
    if (size < vtxScratch.vproj.x.lo && SCREEN_MAXX - size > vtxScratch.vproj.x.lo &&
        size < vtxScratch.vproj.y.lo && 88 - size > vtxScratch.vproj.y.lo) {
        drawTargetBoxF(g_hudProjXf, g_hudProjYf, size, 1);
    }
    if (vtxScratch.vproj.x.lo > 20 && vtxScratch.vproj.x.lo < 280 &&
        vtxScratch.vproj.y.lo > 0 && vtxScratch.vproj.y.lo < 82) {
        drawStringActivePage(text, vtxScratch.vproj.x.lo - (int16)strlen(text) * 2, vtxScratch.vproj.y.lo + 5, arcLineColor);
    }
}

void buildRangeString(int16 rangeRaw) {
    msgSet("Range ");
    msgAddInt(rangeRaw >> 6);
    msgAdd(".");
    msgAddInt((rangeRaw & 0x3f) * 2 / 13);
    msgAdd(" km");
}

void projectWorldToHud(int16 mapX, int16 mapY, int16 alt) {
    int32 eyeX;
    int16 relX;
    int32 eyeY;
    int16 relY;
    int32 eyeZ;
    int16 relZ;

    relX = jetCoarsePosX - mapX;
    relY = mapY - jetCoarsePosY;
    relZ = (int16)((alt - scaledAltitude) >> WORLD_COORD_SHIFT);

    if (curViewNo & VIEWF_EXTERNAL) {
        relX -= (int16)((playerJetFinePosX - camWorldX) >> WORLD_COORD_SHIFT);
        relY -= (int16)((playerJetFinePosY - camWorldY) >> WORLD_COORD_SHIFT);
        relZ -= (int16)(((int32)camWorldZ - (int32)(uint16)scaledAltitude) >> WORLD_COORD_SHIFT);
    }

    eyeX = rotateVectorComponent(0, relX, relY, relZ);
    eyeY = rotateVectorComponent(1, relX, relY, relZ);
    eyeZ = rotateVectorComponent(2, relX, relY, relZ);

    if (eyeZ >= 0) {
        vtxScratch.vproj.x.lo = -1;
        return;
    }

    if (halfScaleRender) {
        eyeX >>= 1;
        eyeY >>= 1;
    }

    if (-eyeZ < eyeX || eyeX < eyeZ) {
        vtxScratch.vproj.x.lo = -1;
        return;
    }

    vtxScratch.vproj.x.lo = (int16)((eyeX << 8) / eyeZ) + 160;
    vtxScratch.vproj.y.lo = (int16)((eyeY << 8) / eyeZ);
    vtxScratch.vproj.y.lo = (int16)(vtxScratch.vproj.y.lo - (vtxScratch.vproj.y.lo >> 2));
    vtxScratch.vproj.y.lo = (int16)(vtxScratch.vproj.y.lo + ((pageFront->clipBottom == SCREEN_MAXY) ? 100 : 56));

    screenProjectedDist = (int16)(eyeZ >> 3);

    if (vtxScratch.vproj.x.lo < 0 || vtxScratch.vproj.x.lo > SCREEN_MAXX) {
        vtxScratch.vproj.x.lo = -1;
    }
    if (vtxScratch.vproj.y.lo < 0 || pageFront->clipBottom < vtxScratch.vproj.y.lo) {
        vtxScratch.vproj.x.lo = -1;
    }
}

/* Fine-precision projectWorldToHud. Takes the object's *fine* world position
 * (mapX<<5 scale on X/Y, altitude on Z — the same integrated coords the 3D model
 * is drawn from) rather than the coarse mapX/mapY (÷32).
 * The coarse path rounds the viewer and the object to the ÷32 grid independently,
 * so under the render/sim decouple the two roundings beat ±1 against each other
 * between sim ticks and the target box jumped around — worst up close, where one
 * grid cell spans many screen pixels. Differencing the interpolated fine coords
 * once and rotating at the finest power-of-two scale whose components still fit the
 * int16 rotate inputs keeps sub-grid precision through the perspective divide (the
 * projected ratio is scale-invariant), so the box glides with the model. */
void projectWorldToHudFine(int32 fineX, int32 fineY, int fineZ) {
    long relX, relY, relZ, am, eyeX, eyeY, eyeZ;
    int rx, ry, rz, sh;

    relX = playerJetFinePosX - fineX;
    relY = fineY + playerJetFinePosY - 0x100000L; /* (relY >> 5) == object mapY - jetCoarsePosY */
    relZ = (long)fineZ - (long)scaledAltitude;

    if (curViewNo & VIEWF_EXTERNAL) {
        relX -= playerJetFinePosX - camWorldX;
        relY -= playerJetFinePosY - camWorldY;
        relZ += (long)(unsigned)scaledAltitude - (long)camWorldZ;
    }

    am = labs(relX) | labs(relY) | labs(relZ);
    sh = 0;
    while ((am >> sh) > 0x3fff)
        sh++;
    rx = (int)(relX >> sh);
    ry = (int)(relY >> sh);
    rz = (int)(relZ >> sh);

    eyeX = rotateVectorComponent(0, (int16)rx, (int16)ry, (int16)rz);
    eyeY = rotateVectorComponent(1, (int16)rx, (int16)ry, (int16)rz);
    eyeZ = rotateVectorComponent(2, (int16)rx, (int16)ry, (int16)rz);

    if (eyeZ >= 0) {
        vtxScratch.vproj.x.lo = -1;
        return;
    }

    if (halfScaleRender) {
        eyeX >>= 1;
        eyeY >>= 1;
    }

    if (-eyeZ < eyeX || eyeX < eyeZ) {
        vtxScratch.vproj.x.lo = -1;
        return;
    }

    vtxScratch.vproj.x.lo = (int16)((int)((eyeX << 8) / eyeZ) + 160);
    vtxScratch.vproj.y.lo = (int16)((eyeY << 8) / eyeZ);
    vtxScratch.vproj.y.lo = (int16)(vtxScratch.vproj.y.lo - (vtxScratch.vproj.y.lo >> 2));
    vtxScratch.vproj.y.lo = (int16)(vtxScratch.vproj.y.lo + ((pageFront->clipBottom == SCREEN_MAXY) ? 100 : 56));

    /* Same perspective divide in float: the box draws from these on the GL overlay
     * so its centre isn't quantized to the 320x200 grid (worst up close). The GL 3D
     * pass projects with a 5/6 vertical grid-aspect (buildProjection) — 10/9 taller
     * than the software raster's 3/4 — so the box's fractional Y uses 5/6 too, or it
     * would drift vertically from the 3D target proportional to screen Y. The integer
     * vproj.y.lo keeps 3/4 for the software backend and the reticle range tests. */
    g_hudProjXf = (float)(eyeX << 8) / (float)eyeZ + 160.0f;
    g_hudProjYf = (float)(eyeY << 8) / (float)eyeZ * (5.0f / 6.0f) + ((pageFront->clipBottom == SCREEN_MAXY) ? 100.0f : 56.0f);

    /* eyeZ is in 2^sh-fine units; the coarse depth is eyeZ * 2^(sh-5) and
     * screenProjectedDist is that >> 3, i.e. eyeZ >> (8 - sh). */
    screenProjectedDist = (int16)((sh <= 8) ? (int)(eyeZ >> (8 - sh)) : (int)(eyeZ << (sh - 8)));

    if (vtxScratch.vproj.x.lo < 0 || vtxScratch.vproj.x.lo > SCREEN_MAXX) {
        vtxScratch.vproj.x.lo = -1;
    }
    if (vtxScratch.vproj.y.lo < 0 || pageFront->clipBottom < vtxScratch.vproj.y.lo) {
        vtxScratch.vproj.x.lo = -1;
    }
}

int32 rotateVectorComponent(int16 axis, int16 vecX, int16 vecY, int16 vecZ) {
    int32 sum;

    sum = (int32)fixedMulQ15Round(camOrientMatrix[axis], vecX);
    sum += (int32)fixedMulQ15Round(camOrientMatrix[3 + axis], vecZ);
    sum += (int32)fixedMulQ15Round(camOrientMatrix[6 + axis], vecY);
    return sum;
}

int16 findOrPlaceTarget(int16 mapX, int16 mapY) {
    int16 idx;

    if ((placedTileResult = findNearestTileObject((int32)mapX << WORLD_COORD_SHIFT, (uint32)((MAP_SIZE - (int32)mapY) << WORLD_COORD_SHIFT)))) {
        mapX = (int16)(placedTileResult->x >> WORLD_COORD_SHIFT);
        mapY = (int16)(MAP_SIZE - (int16)(placedTileResult->y >> WORLD_COORD_SHIFT));
        for (idx = 1; idx < mapObjTotal; idx++) {
            if (targetObjectTable[idx].mapX == mapX && targetObjectTable[idx].mapY == mapY) {
                return idx;
            }
        }
        targetObjectTable[0].mapX = mapX;
        targetObjectTable[0].mapY = mapY;
        targetObjectTable[0].objectIdx = placedTileResult->id + SHAPEF_REGION;
        if (smokeSourceIdx == 0) {
            smokeSourceIdx = -1;
        }
        return 0;
    } else {
        return -1;
    }
}

int16 computeMapTargetRange(int16 targetIdx) {
    return computePlayerRange(targetObjectTable[targetIdx].mapX, targetObjectTable[targetIdx].mapY, 1);
}

int16 computeAircraftRange(int16 objIdx) {
    return computePlayerRange(mapPlaneList[objIdx].mapX, mapPlaneList[objIdx].mapY, 0);
}

int16 computePlayerRange(int16 targetX, int16 targetY, int16 wantBearing) {
    int16 dx, dy;
    dx = jetCoarsePosX - targetX;
    dy = jetCoarsePosY - targetY;
    if (wantBearing != 0) {
        targetDir = computeBearing((int16)(-dx), dy);
    }
    targetRange = (int16)rangeApprox(dx, dy);
    return targetRange;
}

int16 computeBombFallPitch() {
    return (int16)((uint32)((int32)(0x4000 - abs(ourPitch)) << 12) / (uint32)(uint16)(scaledAltitude + 0x1000)) - 0x4000;
}

int16 getTargetShape(int16 targetIdx) {
    if (targetObjectTable[targetIdx].flags & TARGETF_DESTROYED) {
        return (isTargetOverWater(targetIdx) ? (int16)(char)waterWreckShape[0] : (int16)(char)groundWreckageObjectShape[0]) + SHAPEF_REGION;
    } else {
        return targetObjectTable[targetIdx].objectIdx;
    }
}

int16 isTargetOverWater(int16 targetIdx) {
    int16 category;

    category = unitSideTable[targetObjectTable[targetIdx].objectIdx & OBJECT_ID_MASK] & UNITSIDE_KIND_MASK;
    return (category == TARGETKIND_SHIP || category == TARGETKIND_OIL_RIG || category == TARGETKIND_SUB_PEN) ? 1 : 0;
}
