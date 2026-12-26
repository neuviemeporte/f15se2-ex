/* egtarget.c — target lock + HUD overlay. */
#include "eg3dmap.h"
#include "eg3dview.h"
#include "egcode.h"
#include "egcombat.h"
#include "egdata.h"
#include "egflight.h"
#include "egframe.h"
#include "egmath.h"
#include "egmsg.h"
#include "egtacmap.h"
#include "egtarget.h"
#include "egthreat.h"
#include "egtypes.h"
#include "egui.h"
#include "offsets.h"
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

/* Private helpers for this translation unit. */
void drawTargetBox(int16, int16, int16, int16);
void drawTargetBoxF(float centerX, float centerY, int size, int mode);
void drawMissileLock(void);
void drawTargetLabel(const char *, int16, int16);
void buildRangeString(int16 rangeRaw);
void projectWorldToHud(int16 worldX, int16 worldY, int16 worldZ);
void projectWorldToHudFine(int32 fineX, int32 fineY, int fineZ);
int32 rotateVectorComponent(int16 axis, int16 vecX, int16 vecY, int16 vecZ);
int16 computeMapTargetRange(int16 targetIdx);
int16 computeSimObjectRange(int16 objIdx);
int16 computeTargetBearing(int16 targetX, int16 targetY, int16 wantBearing);

void projectWorldToHud(int16 worldX, int16 worldY, int16 worldZ);
int32 rotateVectorComponent(int16 axis, int16 vecX, int16 vecY, int16 vecZ);
int16 computeMapTargetRange(int16 targetIdx);
int16 computeSimObjectRange(int16 objIdx);
int16 computeTargetBearing(int16 targetX, int16 targetY, int16 wantBearing);

/* Ground target select, once per sim step. Searches when there is no lock or the T key
 * asked for the next target (both have the 0x80 bit set). An automatic lock is renewed
 * every 16th step, one the player designated is kept. */
void selectGroundTarget(void) {
    int16 range, idx, best, lockedRange;

    if (g_aamLockCooldown != 0) {
        g_aamLockCooldown--;
    }

    if (!(g_groundTargetLock & 0x80)) {
        if (frameTick & 0x0f) return;
        if (g_aamLockActive != 0) return;
    }
    if (g_activePanelMode != PANEL_TRACKCAM) return;
    if (g_aamLockCooldown != 0) return;
    if (g_currentWeaponType == WEAPONTYPE_AIR_TO_AIR) return;
    if (g_viewMode & VIEWF_EXTERNAL) return;

    if (!(g_groundTargetLock & 0x80)) {
        g_groundTargetLock = -1;
    }

    range = (int16)(100 << (6 - (uint8)g_nightMode));

    if (g_groundTargetLock != -1) {
        idx = g_groundTargetLock - 0x80;
        lockedRange = computeMapTargetRange(idx) - 1;
        if (g_mapTargets[idx].active != 0) {
            lockedRange -= 0x280;
        }
        if (idx < 3) {
            lockedRange -= 0x0a00;
        }
        if (abs((int16)(g_ourHead + g_viewHeadingOffset - g_targetBearing)) > 0x2000) {
            lockedRange = -32000;
        } else {
            g_aamLockActive = 1;
        }
    } else {
        g_aamLockActive = 0;
        lockedRange = -32000;
    }

    best = -1;
    for (idx = 1; idx < g_mapTargetCount; idx++) {
        computeMapTargetRange(idx);
        if (abs((int16)(g_ourHead + g_viewHeadingOffset - g_targetBearing)) < 0x1800 &&
            idx + 0x80 != g_groundTargetLock && !(g_mapTargets[idx].flags & TARGETF_DESTROYED)) {
            if (g_mapTargets[idx].active != 0) {
                g_targetRange -= 0x280;
            }
            if (idx == g_targetSlots[0].targetIndex || idx == g_targetSlots[1].targetIndex) {
                g_targetRange -= 0x0a00;
            }
            if (range > g_targetRange && lockedRange < g_targetRange) {
                best = idx;
                range = g_targetRange;
            }
        }
    }

    if (best & 0x80) {
        if (g_groundTargetLock == -1) {
            g_aamLockCooldown = 4;
        } else {
            g_groundTargetLock = -1;
        }
    } else {
        g_groundTargetLock = best;
        g_lockedTargetKilled = 0;
    }
}

/* Air target select, once per sim step. */
void selectAirTarget(void) {
    int16 range, idx, best, lockedRange, airSelect;

    range = (int16)(0x4b << (6 - (uint8)g_nightMode));

    /* Air-target select. The 0x80 bit means "(re)acquire": either no current
       lock (-1) or the T key just requested the next target. With an A2A missile
       selected the lock is then sticky (T cycles, like the ground-target lock);
       other weapons keep auto-acquiring the nearest contact every step. */
    if (g_airTargetLock & 0x80) {
        airSelect = 1;
        if (g_airTargetLock != -1) {
            idx = g_airTargetLock - 0x80;
            lockedRange = computeTargetBearing(g_simObjects[idx].posX, g_simObjects[idx].posY, 1);
            if (abs((int16)(g_ourHead + g_viewHeadingOffset - g_targetBearing)) > 0x2000) {
                lockedRange = 0;
            }
        } else {
            lockedRange = 0;
        }
    } else if (g_currentWeaponType == WEAPONTYPE_AIR_TO_AIR &&
               (g_simObjects[g_airTargetLock].flags.b[0] & (AIRCRAFTF_PRESENT | AIRCRAFTF_SHOT_DOWN)) == AIRCRAFTF_PRESENT) {
        /* A2A missile selected and the designated target is still a live
           contact: hold the lock (T cycles to the next one). */
        airSelect = 0;
        lockedRange = 0;
    } else {
        airSelect = 1;
        lockedRange = 0;
    }

    best = -1;
    if (airSelect && !(g_viewMode & VIEWF_EXTERNAL)) {
        for (idx = 0; idx < g_mapPlaneCount; idx++) {
            if ((g_simObjects[idx].flags.b[0] & (AIRCRAFTF_PRESENT | AIRCRAFTF_SHOT_DOWN)) != AIRCRAFTF_PRESENT) continue;
            if (g_simObjects[idx].speed == 0) continue;

            computeTargetBearing(g_simObjects[idx].posX, g_simObjects[idx].posY, 1);
            if (g_targetRange >= 4800 && g_directorMode == 0) continue;
            if (range > g_targetRange && lockedRange < g_targetRange &&
                abs((int16)(g_ourHead + g_viewHeadingOffset - g_targetBearing)) < 0x2000) {
                range = g_targetRange;
                best = idx;
            }
        }
    }

    if (best != -1) {
        g_airTargetLock = best;
        g_lockedTargetKilled = 0;
    }
    if (g_airTargetLock & 0x80) {
        g_airTargetLock = -1;
    }
}

/* Draw the aircraft, missiles, smoke and wreck. */
void updateTargetLock(void) {
    int16 marker, idx, depthShift;
    int16 lodM, planeModelDepth, planeFineDepth;

    /* The target view draws the player's plane here instead of further down. */
    if (g_viewMode == VIEW_TARGET) {
        drawWorldObject(6, (int32)g_playerWorldX, 0x01000000L - g_playerWorldY,
                        g_playerViewAlt + 0x10, g_ourHead, g_ourPitch, g_ourRoll, 2);
    }

    /* Missile/chaff loop (8 entries, stride 8) */
    for (idx = 0; idx < 8; idx++) {
        if (g_particles[idx].posX != 0) {
            projectWorldToHud(g_particles[idx].posX,
                              g_particles[idx].posY,
                              g_particles[idx].alt);
            if (g_projDepth < 0 && g_projDepth > -0x100) {
                drawWorldObject(
                    (uint8)(((uint8)g_smokeParticleSlot - (uint8)idx) & 7) < 4 ? 3 : 17,
                    (int32)(uint16)g_particles[idx].posX << 5,
                    (int32)(uint16)g_particles[idx].posY << 5,
                    g_particles[idx].alt, 0,
                    g_particles[idx].spin, 0, 0);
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
    if (g_detailLevel >= 4) {
        depthShift = 0;
    } else {
        depthShift = (g_hudVisible != 0 && (uint16)(g_friendlyBaseDistance + g_playerViewAlt) > 1500) ? 1 : 0;
        if (g_hudVisible != 0 && (uint16)(g_friendlyBaseDistance + g_playerViewAlt) > 4000) {
            depthShift = 2;
        }
    }

    /* Detail level 4 widens the depth band over which an air contact resolves
       from a single pixel (the drawViewportLine fallback below) to a full model,
       reaching -0x100 — the engine's established far model range (cf. the
       particle/wreck loops, which draw models out to -0x100). Levels 0-3 keep the
       original -0x20 gate. */
    lodM = (g_detailLevel >= 4) ? 8 : 1;
    planeModelDepth = -0x20 * lodM; /* dot -> model gate: -0x20 (normal) / -0x100 (detail 4) */
    planeFineDepth = -0x10 * lodM;  /* coarse -> fine model: -0x10 (normal) / -0x80 (detail 4) */

    for (idx = 0; idx < g_mapPlaneCount; idx++) {
        if (!(g_simObjects[idx].flags.b[0] & AIRCRAFTF_PRESENT))
            goto next2;

        if (computeSimObjectRange(idx) >= 4800 && g_directorMode == 0)
            goto next2;

        projectWorldToHud(g_simObjects[idx].posX, g_simObjects[idx].posY, g_simObjects[idx].alt);

        if (g_projDepth >= 0)
            goto next2;

        g_projDepth = (int16)(g_projDepth >> depthShift);

        if (g_projDepth > planeModelDepth) {
            if (g_simObjects[idx].alt < 999 && g_nightMode == 0) {
                marker = 0;
                if ((g_mapTargets[g_landingBaseIndex].flags & TARGETF_CARRIER) &&
                    abs(g_simObjects[idx].posX - g_mapTargets[g_landingBaseIndex].mapX) < g_attackRangeX >> 5 &&
                    abs(g_simObjects[idx].posY - g_mapTargets[g_landingBaseIndex].mapY) < g_attackRangeY >> 5) {
                    marker = 0x80;
                }
                if (g_playerViewAlt != 0x80 || marker == 0x80) {
                    drawAircraftShadow(
                                    (&aircraftTypes[g_simObjects[idx].spec].viewModelId)[(g_projDepth > planeFineDepth) ? 0 : 1],
                                    g_simObjects[idx].worldX, g_simObjects[idx].worldY,
                                    marker, g_simObjects[idx].heading.w,
                                    g_simObjects[idx].pitch, g_simObjects[idx].bank.w,
                                    (int16)(-(signOf(depthShift) - 2)));
                }
            }

            /* Draw the target */
            drawWorldObject(
                (&aircraftTypes[g_simObjects[idx].spec].viewModelId)[(g_projDepth > planeFineDepth) ? 0 : 1],
                g_simObjects[idx].worldX, g_simObjects[idx].worldY, g_simObjects[idx].alt,
                g_simObjects[idx].heading.w, g_simObjects[idx].pitch,
                g_simObjects[idx].bank.w, 2 - depthShift);
        } else {
            setDrawColor(COLOR_WHITE);;
            drawViewportLine(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
        }
    next2:;
    }

    /* SAM/missile visual loop (12 entries, stride 0x18) */
    for (idx = 0; idx < 12; idx++) {
        if (g_projectiles[idx].ttl != 0) {
            projectWorldToHud(g_projectiles[idx].mapX, g_projectiles[idx].mapY, g_projectiles[idx].alt);

            if (vtxScratch.vproj.x.lo == -1)
                goto next3;

            if (g_projDepth > -0x20) {
                drawWorldObject(sams[g_projectiles[idx].specIdx].modelId,
                                g_projInterpX[idx],
                                g_projInterpY[idx],
                                g_projectiles[idx].alt,
                                g_projectiles[idx].heading, g_projectiles[idx].pitch,
                                g_projectiles[idx].bank + 0x2000,
                                ((g_viewMode & VIEWF_EXTERNAL) && g_viewMode != VIEW_TARGET) ? 3 : 1);
            } else {
                setDrawColor(idx < 8 ? COLOR_LIGHTRED : COLOR_FLAMING);
                drawViewportLine(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
            }
        }
    next3:;
    }

    /* Runway/base visual */
    if (g_wreckAlt > 0) {
        projectWorldToHud(g_wreckX, g_wreckY, g_wreckAlt);
        if (g_projDepth < 0 && g_projDepth > -0x100) {
            drawWorldObject(14,
                            (int32)(uint16)g_wreckX << 5,
                            (int32)(uint16)g_wreckY << 5,
                            g_wreckAlt, 0, 0, 0,
                            g_wreckFallVel > 0 ? 4 : 3);
        }
    }

    /* Player's own aircraft fire */
    if (!(g_viewMode & VIEWF_EXTERNAL)) goto done;
    if (g_viewMode == VIEW_TARGET) goto done;
    if (g_playerViewAlt == 0 && g_ejectState != 0) goto done;

    drawWorldObject(((g_playerPlaneFlags & PLAYERF_GEAR_UP) == 0) + 6, (int32)g_playerWorldX,
                    0x01000000L - g_playerWorldY, g_playerViewAlt + 0x10, g_ourHead, g_ourPitch, g_ourRoll,
                    2 - depthShift);

    if ((uint16)g_playerViewAlt < 1000 && g_nightMode == 0) {
        drawAircraftShadow(((g_playerPlaneFlags & PLAYERF_GEAR_UP) == 0) + 6,
                        (int32)g_playerWorldX, 0x01000000L - g_playerWorldY,
                        g_groundAltitude, g_ourHead, g_ourPitch, g_ourRoll, 2);
    }

done:;
}

/* World-space radius of an explosion burst, in fine map units (the alt axis
 * shares the same 1/32-coarse scale). Tunable by eye. */
static const int EXPLOSION_WORLD_RADIUS = 0x20;

/* Gun hit box for aircraft, sized to the actual model. The original hit test
 * used a flat radius (0x200/isqrt(frameRateScaling*4+8), ~64 map units at full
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
static int16 s_worldShapeRadius[100]; /* indexed by (nameIndex & 0x7f), cf. buf3d3[] */

void computeHitRadii(void) {
    const uint8 *base = (const uint8 *)g_world3dData;
    const uint8 *limit = base + WORLD3D_DATA_SIZE;
    int i;
    for (i = 0; i < 19; i++)
        s_aircraftModelRadius[i] =
            (int16)r3dmesh_boundRadius(base + shapeDataOffset(aircraftTypes[i].viewModelId), limit);
    /* Cover the appended photo/target models too: they sit at buf3d3[size3d3]
     * and [size3d3+1] (eg3dload.c), past the main region shapes, and ground
     * targets reference them by nameIndex. */
    for (i = 0; i <= (int)size3d3 + 1 && i < 100; i++)
        s_worldShapeRadius[i] = (int16)r3dmesh_boundRadius(base + buf3d3[i], limit);
}

/* Model bounding half-extent (model units) of an aircraft type / a ground
 * (tile-object) target's world shape, for hit-box sizing across weapons. */
int aircraftModelRadius(int spec) {
    if (spec < 0 || spec >= 19) spec = 0;
    return s_aircraftModelRadius[spec];
}
int groundModelRadius(int nameIndex) {
    int s = nameIndex & 0x7f;
    return (s >= 0 && s < 100) ? s_worldShapeRadius[s] : 0;
}

/* Ground target gun/impact radius in map units, Q8-scaled and difficulty-tightened. */
static int groundHitRadiusMap(int nameIndex) {
    int r = (groundModelRadius(nameIndex) * GUN_GROUND_HIT_SCALE_Q8) >> (8 + 4);
    if (r < GROUND_HIT_MIN_MAP) r = GROUND_HIT_MIN_MAP;
    r /= (g_difficulty + 1);
    return r < 1 ? 1 : r;
}

/* Model-derived gun hit radius (fine world units) for a target, with the
 * original difficulty tightening kept (higher g_difficulty -> smaller). */
static int aircraftGunRadiusFine(int spec) {
    int r;
    if (spec < 0 || spec >= 19) spec = 0;
    r = ((int)s_aircraftModelRadius[spec] * 2 * GUN_AIRCRAFT_HIT_SCALE_Q8) >> 8;
    r /= (g_difficulty + 1);
    return r < 1 ? 1 : r;
}

/* Shortest wrapped delta on the 21-bit fine world torus (BULLET_FINE_MASK). */
static long fineWrapDelta(long d) {
    d &= BULLET_FINE_MASK;
    if (d & ((BULLET_FINE_MASK + 1) >> 1)) d -= (BULLET_FINE_MASK + 1);
    return d;
}

/* Squared closest-approach distance (fine units) between the round idx's swept
 * path this step (previous pos = pos-vel, to current pos) and target objIdx's
 * center. X/Y wrap on the world torus; alt does not. */
static long roundToTargetDist2(int idx, int objIdx) {
    long ax = fineWrapDelta((long)bulletTracks[idx].posX - ((long)g_simObjects[objIdx].posX << 5));
    long ay = fineWrapDelta((long)bulletTracks[idx].posY - ((long)g_simObjects[objIdx].posY << 5));
    long az = (long)bulletTracks[idx].alt - (long)g_simObjects[objIdx].alt;
    /* segment vector = the round's per-step travel (= velocity) */
    long vx = bulletTracks[idx].velX, vy = bulletTracks[idx].velY, vz = bulletTracks[idx].velZ;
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
static int hitAircraft(int idx, int objIdx) {
    int rFine = aircraftGunRadiusFine(g_simObjects[objIdx].spec);
    long d2 = roundToTargetDist2(idx, objIdx);
    long r2 = (long)rFine * rFine;

    if (d2 >= r2) return 0;

    g_simObjects[objIdx].flags.b[0] |= AIRCRAFTF_NEAR_MISS;
    g_hitEffectTimer = 1;

    if (d2 * 4 < r2) {
        destroyAircraft((int16)objIdx);
        msgAdd(" destroyed by gunfire");
        hudMessage(strBuf);
        g_hitEffectTimer = 8;
        bulletTracks[idx].posX = 0;
    }
    return 1;
}

/* Test an enemy round against the player; nonzero when it hits. */
static int hitPlayer(int idx, int16 bx, int16 by) {
    int dist = (abs((int16)(bulletTracks[idx].alt - g_playerViewAlt)) >> 5) + abs((int16)(bx - g_playerMapX)) + abs((int16)(by - g_playerMapY));

    if (dist >= 0x20) return 0;

    hudMessage("Hit by gunfire");
    if (0x20 / (4 - g_difficulty) > dist) {
        bombTarget();
    }
    return 1;
}

/* A round reaching the ground at g_hitMapX/g_hitMapY. */
static void hitGround(void) {
    int pointX, pointY, wpEntry;

    wpEntry = findWaypointEntry(g_hitMapX, g_hitMapY);
    if (wpEntry != -1 && !(g_mapTargets[wpEntry].flags & TARGETF_DESTROYED)) {
        pointX = (int16)(g_nearestTileObj->x >> 5);
        pointY = 0x8000 - (int16)(g_nearestTileObj->y >> 5);

        if (rangeApprox(g_hitMapX - pointX, g_hitMapY - pointY) <
                groundHitRadiusMap(g_mapTargets[wpEntry].nameIndex) &&
            (g_mapTargets[wpEntry].nameIndex & 0x7f) != *(uint8 *)g_landTargetId) {
            destroyGroundTarget((int16)wpEntry);
            msgAdd(" destroyed by gunfire");
            hudMessage(strBuf);
            g_hitEffectTimer = 8;
            g_hitAlt = 0;
        }
    }
}

/* Gun hits, once per sim step after the rounds have moved. The original tested
 * them while drawing, so a round off the screen passed through everything. */
void checkBulletHits(void) {
    int hitFlag, idx, objIdx, dist, gunRadius;
    int16 bx, by;

    gunRadius = 0x200 / isqrt((int16)(g_frameRateScaling * 4 + 8));

    for (idx = 0; idx < g_bulletTrackCount + 4; idx++) {
        if (bulletTracks[idx].posX == 0) continue;

        hitFlag = 0;
        bx = (int16)(bulletTracks[idx].posX >> 5);
        by = (int16)(bulletTracks[idx].posY >> 5);

        if (idx < g_bulletTrackCount) {
            for (objIdx = 0; objIdx < g_mapPlaneCount; objIdx++) {
                if ((g_simObjects[objIdx].flags.b[0] & (AIRCRAFTF_PRESENT | AIRCRAFTF_SHOT_DOWN)) == AIRCRAFTF_PRESENT) {
                    dist = (abs((int16)(bulletTracks[idx].alt - g_simObjects[objIdx].alt)) >> 5) +
                           abs((int16)(bx - g_simObjects[objIdx].posX)) +
                           abs((int16)(by - g_simObjects[objIdx].posY));

                    /* Broad phase (cheap, and bounds the squared math below): only
                     * targets within the old generous radius are worth the precise
                     * swept-path test against the model-sized box. */
                    if (dist < gunRadius / (g_difficulty + 1)) {
                        hitFlag |= hitAircraft(idx, objIdx);
                    }
                }
            }
        } else {
            hitFlag = hitPlayer(idx, bx, by);
        }

        if (hitFlag) {
            g_hitMapX = bx;
            g_hitMapY = by;
            g_hitAlt = (int16)bulletTracks[idx].alt;
            g_hitEffectTimer = -1;
        }

        if (bulletTracks[idx].alt < 0) {
            if (g_hitEffectTimer <= 0) {
                g_hitMapX = bx;
                g_hitMapY = by;
                g_hitAlt = (int16)bulletTracks[idx].alt;
                g_hitEffectTimer = -1;
            }
            bulletTracks[idx].posX = 0;
            hitGround();
        }
    }
}

/* Age the explosion burst by one sim step. Runs before anything in the step can
 * start a new burst, so a burst of 1 is still drawn until the next step. */
void tickHitEffect(void) {
    if (g_hitEffectTimer != 0) {
        g_hitEffectTimer -= signOf((int16)g_hitEffectTimer);
    }
    if (g_hitEffectTimer == 0) {
        g_lockedTargetKilled = 0;
    }
}

/* Cannon tracers + explosion sparks as real world-space 3D line geometry
 * (drawWorldLine): submitted into the scene BEFORE r3d_endScene so the software
 * depth sort occludes them and the GL backend z-tests + fogs them. Kept separate
 * from drawHudWorldOverlay (which does the 2D HUD symbology) so the effects join
 * the 3D pass. */
void drawWorldEffects(void) {
    int tmp, idx, radius, dist, prevX;

    for (idx = 0; idx < g_bulletTrackCount + 4; idx++) {
        long ax, ay, az, ex, ey, ez;
        if (bulletTracks[idx].posX == 0) continue;

        /* Render-interpolated position: rounds fly straight at constant speed,
         * so pos + vel*alpha is exact between sim steps (no snapshots needed). */
        ax = (bulletTracks[idx].posX + (((int32)bulletTracks[idx].velX * g_renderAlphaQ12) >> 12)) & BULLET_FINE_MASK;
        ay = (bulletTracks[idx].posY + (((int32)bulletTracks[idx].velY * g_renderAlphaQ12) >> 12)) & BULLET_FINE_MASK;
        az = bulletTracks[idx].alt + (((int32)bulletTracks[idx].velZ * g_renderAlphaQ12) >> 12);
        ex = (ax + (bulletTracks[idx].velX >> 1)) & BULLET_FINE_MASK;
        ey = (ay + (bulletTracks[idx].velY >> 1)) & BULLET_FINE_MASK;
        ez = az + (bulletTracks[idx].velZ >> 1);

        projectWorldToHudFine((int32)ax, (int32)ay, (int)az);
        prevX = vtxScratch.vproj.x.lo;
        projectWorldToHudFine((int32)ex, (int32)ey, (int)ez);
        if (vtxScratch.vproj.x.lo == -1 || prevX == -1) continue;

        /* The projectWorldToHudFine pair above gates on-screen visibility (as the
         * original did); the tracer itself is a real world-space 3D segment
         * (round -> half a velocity-step ahead) so it perspective-projects,
         * occludes and hazes with the scene instead of overlaying a flat line. */
        drawWorldLine(ax, ay, (int)az, ex, ey, (int)ez,
                      idx < g_bulletTrackCount ? 0x0d : 0x0c);
    }

    if (g_hitEffectTimer != 0) {
        /* Explosion burst as world-space 3D sparks radiating from the hit point:
         * each is a real line (drawWorldLine) so the star has perspective, occludes
         * and hazes — not a flat screen-space starburst. The projectWorldToHud call
         * only gates on-screen visibility (the sparks are re-randomised every frame
         * the timer is active, giving the flicker). radius is a WORLD radius (fine
         * map units), so the burst shrinks with distance instead of a screen-px fan. */
        projectWorldToHud(g_hitMapX, g_hitMapY, g_hitAlt);
        if (vtxScratch.vproj.x.lo != -1) {
            long hx = (long)(uint16)g_hitMapX << 5;
            long hy = (long)(uint16)g_hitMapY << 5;
            radius = EXPLOSION_WORLD_RADIUS;
            for (idx = 0; idx < 8; idx++) {
                int color = randomRange(4) + COLOR_LIGHTRED;
                long ex, ey, ez;
                if (g_hitAlt > 0) {
                    /* airburst: scatter in a world-space sphere around the hit */
                    ex = hx + randomRange(radius << 1) - radius;
                    ey = hy + randomRange(radius << 1) - radius;
                    ez = g_hitAlt + randomRange(radius << 1) - radius;
                } else {
                    /* ground burst: fan horizontally and plume upward */
                    tmp = randomRange(0x8000) - 0x4000;
                    dist = randomRange(radius);
                    ex = hx + sinMul((int16)tmp, (int16)dist);
                    ey = hy - cosMul((int16)tmp, (int16)dist);
                    ez = g_hitAlt + randomRange(radius);
                }
                drawWorldLine(hx, hy, g_hitAlt, ex, ey, (int)ez, color);
            }
        }
    }
}

/* Box on the locked ground target, and whether the selected weapon can hit it. */
static void drawGroundLock(void) {
    int lockFlag, missileSpec, compat;

    projectWorldToHudFine((int32)g_mapTargets[g_groundTargetLock].mapX << 5,
                          (int32)g_mapTargets[g_groundTargetLock].mapY << 5, 0);

    missileSpec = missiles[missleSpec[missileSpecIndex].weaponIdx].specIndex;

    if (missileSpec == SAM_IDX_LGBOMB && computeMapTargetRange(g_groundTargetLock) < (g_playerViewAlt >> 5) * 5 && g_projDepth < 0) {
        g_lockToneFlag = 1;
    }

    if (vtxScratch.vproj.x.lo != -1) {

        setDrawColor(g_nightMode != 0 ? COLOR_DARKGRAY : COLOR_BLACK);
        lockFlag = 0;

        compat = missileTargetCompat(missleSpec[missileSpecIndex].weaponIdx, g_groundTargetLock) != 0 ? 4 : 0;

        // The HARM only homes in on active targets.
        if (compat != 0 && (sams[missileSpec].weaponClass != WCLASS_ANTI_RADAR || g_mapTargets[g_groundTargetLock].active != 0)) {
            if (missleSpec[missileSpecIndex].ammo != 0) {
                setDrawColor(COLOR_WHITE);;
                if ((rangeApprox(vtxScratch.vproj.x.lo - 160, vtxScratch.vproj.y.lo - 56) < 48 || g_lockToneFlag != 0) &&
                    -g_projDepth / 7 < sams[missileSpec].lockRange &&
                    sams[missileSpec].weaponClass != WCLASS_AIR_TO_AIR) {
                    if (sams[missileSpec].weaponClass != WCLASS_GUIDED_BOMB || g_lockToneFlag != 0) {
                        g_lockToneFlag = 1;
                        lockFlag = 1;
                        if (sams[missileSpec].lockRange > (-g_projDepth >> 1 >> 1)) {
                            setDrawColor(COLOR_LIGHTRED);
                        }
                    }
                } else {
                    g_lockToneFlag = 0;
                }
            }
        } else {
            if (missileSpec != -1) {
                setDrawColor(g_nightMode != 0 ? COLOR_DARKGRAY : COLOR_BLACK);
            }
            g_lockToneFlag = 0;
        }

        drawTargetBoxF(g_hudProjXf, g_hudProjYf, compat != 0 ? compat + 5 : 9, lockFlag);
    }
}

static void drawTrackedGroundTarget(void) {
    int wpIdx;

    wpIdx = g_groundTargetLock & 0x7f;

    /* Ground targets only carry coarse map coords; scale to the fine
     * (mapX<<5) space drawTargetView now differences against g_playerWorldX. */
    drawTargetView(getTargetSymbol((int16)wpIdx),
                   (int32)g_mapTargets[wpIdx].mapX << 5,
                   (int32)g_mapTargets[wpIdx].mapY << 5,
                   0, 0, 0, 0, 1, -1);
    drawMissileLock();
    buildRangeString(computeMapTargetRange((int16)wpIdx));
    drawStringActivePage(strBuf, 244, 170, 0x0f);

    msgSet(g_targetNameTable[g_mapTargets[wpIdx].nameIndex & 0x7f]);
    drawStringActivePage(strBuf, -((int16)strlen(strBuf) * 2 - 268), 130, 0x0f);

    if ((int16)strlen(g_targetNameTable[g_mapTargets[wpIdx].placeIndex]) != 0) {
        msgSet(strlen(g_targetNameTable[g_mapTargets[wpIdx].nameIndex & 0x7f]) != 0 ? " at " : "");
        msgAdd(g_targetNameTable[g_mapTargets[wpIdx].placeIndex]);
        drawStringActivePage(strBuf, -((int16)strlen(strBuf) * 2 - 268), 136, 0x0f);
    }

    if (g_currentWeaponType == WEAPONTYPE_UNUSED) {
        projectWorldToHudFine((int32)g_mapTargets[g_groundTargetLock].mapX << 5,
                              (int32)g_mapTargets[g_groundTargetLock].mapY << 5, 0);
        setDrawColor(COLOR_WHITE);;
        drawTargetBoxF(g_hudProjXf, g_hudProjYf, 8, 0);
    } else if (g_targetSlots[0].targetIndex == g_groundTargetLock) {
        drawStringActivePage(egPrimaryTarget, 0xec, 0x8e, 0x0f);
    } else if (g_targetSlots[1].targetIndex == g_groundTargetLock) {
        drawStringActivePage("Secondary Target", 236, 142, 0x0f);
    } else if (!(frameTick & 1) &&
               ((g_difficultyTier < 2 && (g_unitSideTable[g_mapTargets[wpIdx].nameIndex & 0x7f] & 0xc0) != 0) ||
                (g_mapTargets[wpIdx].flags & (TARGETF_NEUTRAL | TARGETF_FRIENDLY)) != 0 ||
                (g_mapCellFlags[((uint16)g_mapTargets[wpIdx].mapX >> 11) +
                                ((uint16)g_mapTargets[wpIdx].mapY >> 11) * 16] &
                 1) != 0)) {
        drawStringActivePage("No Target", 252, 142, 0x0f);
    }

    if (abs((int16)((g_ourHead + g_viewHeadingOffset) - g_targetBearing)) > 0x2000) {
        g_groundTargetLock = -1;
    }
}

/* Box on the locked aircraft, and whether the selected missile can hit it. */
static void drawAirLock(void) {
    int lockFlag, missileSpec;

    projectWorldToHudFine(g_simObjects[g_airTargetLock].worldX,
                          g_simObjects[g_airTargetLock].worldY,
                          g_simObjects[g_airTargetLock].alt);

    if (vtxScratch.vproj.x.lo != -1) {

        setDrawColor(g_nightMode != 0 ? COLOR_DARKGRAY : COLOR_BLACK);
        lockFlag = 0;

        missileSpec = missiles[missleSpec[missileSpecIndex].weaponIdx].specIndex;

        if (missleSpec[missileSpecIndex].ammo != 0 && sams[missileSpec].weaponClass == WCLASS_AIR_TO_AIR) {
            setDrawColor(COLOR_WHITE);;
            if (rangeApprox(vtxScratch.vproj.x.lo - 160, vtxScratch.vproj.y.lo - 56) < 48) {
                if (-g_projDepth >> 3 < sams[missileSpec].lockRange) {
                    g_lockToneFlag = 1;
                    lockFlag = 1;
                    if (-g_projDepth >> 1 >> 1 < sams[missileSpec].lockRange) {
                        setDrawColor(COLOR_LIGHTRED);
                    }
                }
            }
        }
        drawTargetBoxF(g_hudProjXf, g_hudProjYf, 9, lockFlag);
    }
}

static void drawTrackedAircraft(void) {
    int wpIdx, idx;

    wpIdx = g_airTargetLock & 0x7f;

    /* Fine (integrated) world position, not the coarse posX/posY seed, so the
     * tracked model doesn't jitter on the ÷32 grid as the view interpolates. */
    drawTargetView(aircraftTypes[g_simObjects[wpIdx].spec].viewModelId,
                   g_simObjects[wpIdx].worldX,
                   g_simObjects[wpIdx].worldY,
                   g_simObjects[wpIdx].alt,
                   g_simObjects[wpIdx].heading.w,
                   g_simObjects[wpIdx].pitch,
                   g_simObjects[wpIdx].bank.w,
                   1, 1);
    drawMissileLock();
    buildRangeString((int16)rangeApprox(g_playerMapX - g_simObjects[wpIdx].posX,
                                        g_playerMapY - g_simObjects[wpIdx].posY));
    drawStringActivePage(strBuf, 244, 170, 0x0f);

    idx = g_simObjects[wpIdx].spec;
    msgSet(aircraftTypes[idx].name);
    msgAdd(aircraftTypes[idx].altName);
    drawStringActivePage(strBuf, 248, 134, 0x0f);

    if (aircraftTypes[idx].modelId == -1 && !(frameTick & 1)) {
        drawStringActivePage("No Target", 252, 140, 0x0f);
    }

    if (g_detailLevel != DETAIL_LOW && (frameTick & 1)) {
        g_aamLeadDist = (int16)(((uint32)(uint16)(0x8000 - g_simObjects[wpIdx].pitch) *
                                 (int32)g_simObjects[wpIdx].speed) >>
                                15);
        g_aamLeadDist = (int16)(g_aamLeadDist - (abs(sinMul(g_simObjects[wpIdx].bank.w, g_aamLeadDist)) >> 1));
    }
}

/* Where a free-fall bomb released now would land. */
static void predictBombImpact(int *pointX, int *pointY) {
    int loftAngle, loftDist;

    loftAngle = computeLoftAngle();
    loftDist = cosMul((int16)loftAngle, (int16)g_altitude) / (sinMul((int16)(-loftAngle), 0x20) + 1);
    *pointX = sinMul(g_ourHead, (int16)loftDist) + g_playerMapX;
    *pointY = g_playerMapY - cosMul(g_ourHead, (int16)loftDist);
}

/* Bomb sight: the impact point, and range bars that close in on the locked target.
 * Diverges from the original, which left the impact point unset when banked over
 * 45 degrees and then measured the range bars from it. */
void drawBombSight(void) {
    int missileSpecD, pointX = 0, pointY = 0;

    missileSpecD = missiles[missleSpec[missileSpecIndex].weaponIdx].specIndex;

    if (missileSpecD == SAM_IDX_FFBOMB) {
        predictBombImpact(&pointX, &pointY);
    }

    if (missileSpecD == SAM_IDX_FFBOMB && abs((int16)g_ourRoll) < 0x2000) {
        projectWorldToHud((int16)pointX, (int16)pointY, 0);
        if (vtxScratch.vproj.x.lo == -1) {
            vtxScratch.vproj.x.lo = (int16)((sinMul(g_ourRoll, 96 - g_flightPathMarkerY) << 2) / 3 + 160);
            vtxScratch.vproj.y.lo = 96;
        } else {
            setDrawColor(COLOR_LIGHTRED);
            drawTargetBox(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, 5, 1);
        }
        setDrawColor(COLOR_WHITE);;
        drawHudViewLine(160, g_flightPathMarkerY, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
    }

    if ((missileSpecD == SAM_IDX_FFBOMB || missileSpecD == SAM_IDX_RTBOMB) && g_groundTargetLock >= 0) {
        projectWorldToHud((int16)(g_mapTargets[g_groundTargetLock].mapX + sinMul(g_ourHead, 0x80)),
                          (int16)(g_mapTargets[g_groundTargetLock].mapY - cosMul(g_ourHead, 0x80)),
                          g_playerViewAlt);

        if (vtxScratch.vproj.x.lo != -1) {
            if (missileSpecD == SAM_IDX_FFBOMB) {
                g_projDepth = clampRange(
                    (int16)(rangeApprox(pointX - g_mapTargets[g_groundTargetLock].mapX,
                                        pointY - g_mapTargets[g_groundTargetLock].mapY) >>
                            3),
                    0x0000, 0x0040);
            } else {
                g_projDepth = clampRange(computeMapTargetRange(g_groundTargetLock) >> 3, 0x0000, 0x0040);
            }
            setDrawColor(COLOR_LIGHTRED);
            drawViewportLine(159 - g_projDepth, 33, 159 - g_projDepth, 30);
            drawViewportLine(g_projDepth + 160, 33, g_projDepth + 160, 30);
            drawViewportLine(159 - g_projDepth, 30, g_projDepth + 160, 30);
            setDrawColor(COLOR_WHITE);;
            drawHudViewLine(vtxScratch.vproj.x.lo - 4, vtxScratch.vproj.y.lo, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo - 4);
            drawHudViewLine(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo - 4, vtxScratch.vproj.x.lo + 4, vtxScratch.vproj.y.lo);
            drawHudViewLine(vtxScratch.vproj.x.lo + 4, vtxScratch.vproj.y.lo, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo + 4);
            drawHudViewLine(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo + 4, vtxScratch.vproj.x.lo - 4, vtxScratch.vproj.y.lo);
        }
    }
}

void drawHudWorldOverlay(void) {
    int idx, burstLeft;

    g_prevKillMarker = g_targetVisibleNow;
    g_targetVisibleNow = 0;

    for (idx = 0; idx < 12; idx++) {
        if (g_projectiles[idx].ttl != 0) {
            projectWorldToHudFine(g_projInterpX[idx], g_projInterpY[idx], g_projectiles[idx].alt);
            if (vtxScratch.vproj.x.lo != -1) {
                setDrawColor(idx < 8 ? 0x0e : 0x0a);
                drawTargetBoxF(g_hudProjXf, g_hudProjYf, 6, 0);
            }
        }
    }

    if (g_hudVisible == 0) return;

    if (g_unusedHudFlag != 0) {
        g_unusedHudFlag = 0;
    }

    loadColorPalette(g_nightMode != 0 ? 2 : g_nightMode);
    setDrawColor(COLOR_WHITE);;
    drawFullscreenLine(319, 199, 319, 199);
    g_lockToneFlag = 0;

    if (g_currentWeaponType == WEAPONTYPE_AIR_TO_GROUND && g_viewMode == VIEW_COCKPIT && g_groundTargetLock >= 0) {
        drawGroundLock();
    }

    if (g_scopeSweepTimer > 0 && g_threatLabelTarget >= 0) {
        projectWorldToHudFine((int32)g_mapTargets[g_threatLabelTarget].mapX << 5,
                              (int32)g_mapTargets[g_threatLabelTarget].mapY << 5, 0);
        drawTargetLabel(g_targetNameTable[g_mapTargets[g_threatLabelTarget].placeIndex], (int16)g_scopeArcColor, g_frameRateScaling - g_scopeSweepTimer);
    }

    g_playerPlaneFlags &= ~0x200;
    g_pageFront[1] = 4;

    if (g_activePanelMode == PANEL_TRACKCAM && g_groundTargetLock != -1 &&
        (g_currentWeaponType == WEAPONTYPE_AIR_TO_GROUND || g_currentWeaponType == WEAPONTYPE_UNUSED)) {
        drawTrackedGroundTarget();
    }

    g_axisInput1 = readAxisInput(1);

    if (g_currentWeaponType == WEAPONTYPE_AIR_TO_AIR && g_viewMode == VIEW_COCKPIT && !(g_airTargetLock & 0x80)) {
        drawAirLock();
    }

    if (g_activePanelMode == PANEL_TRACKCAM && g_currentWeaponType == WEAPONTYPE_AIR_TO_AIR && g_airTargetLock != -1) {
        drawTrackedAircraft();
    }

    g_pageFront[1] = 2;

    if (g_scopeSweepTimer > 0 && g_threatLabelTarget < 0) {
        idx = -1 - g_threatLabelTarget;
        projectWorldToHudFine(g_simObjects[idx].worldX,
                              g_simObjects[idx].worldY,
                              g_simObjects[idx].alt);
        drawTargetLabel(aircraftTypes[g_simObjects[idx].spec].name,
                        (int16)g_scopeArcColor, g_frameRateScaling - g_scopeSweepTimer);
    }

    if (g_currentWeaponType == WEAPONTYPE_AIR_TO_GROUND && g_viewMode == VIEW_COCKPIT) {
        drawBombSight();
    }

    /* The animation runs one step ahead of the burst: 7 frames for a timer of 8. */
    burstLeft = abs(g_hitEffectTimer) - 1;
    if (burstLeft > 0 && g_activePanelMode == PANEL_TRACKCAM && g_lockedTargetKilled != 0 && g_targetVisibleNow != 0) {
        blitSprite(252, 140, (burstLeft - 8) * -32, 0x3f, 32, 32, 0);
    }

    if (g_activePanelMode == PANEL_TRACKCAM && g_prevKillMarker != 0 && g_targetVisibleNow == 0) {
        fillPanelBox(3, 3);
    }
}

/* ---- merged from egwaypt.c ---- */
void drawTargetBox(int16 centerX, int16 centerY, int16 size, int16 mode) {
    int16 halfHeight, left, top, right, bottom;

    if (g_hudVisible == 0) {
        return;
    }
    if (g_halfScaleRender != 0) {
        size >>= 1;
    }
    halfHeight = size - (size >> 2);
    right = centerX + size;
    left = centerX - size;
    bottom = centerY + halfHeight;
    top = centerY - halfHeight;
    if (mode == 0) {
        drawHudViewLine(left, top, left, bottom);
        drawHudViewLine(left, bottom, right, bottom);
        drawHudViewLine(right, bottom, right, top);
        drawHudViewLine(right, top, left, top);
    } else {
        drawHudViewLine(centerX, top, right, centerY - (halfHeight >> 1));
        drawHudViewLine(right, centerY - (halfHeight >> 1), right, centerY + (halfHeight >> 1));
        drawHudViewLine(right, (halfHeight >> 1) + centerY, centerX, bottom);
        drawHudViewLine(centerX, bottom, left, (halfHeight >> 1) + centerY);
        drawHudViewLine(left, centerY + (halfHeight >> 1), left, centerY - (halfHeight >> 1));
        drawHudViewLine(left, centerY - (halfHeight >> 1), centerX, top);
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
    float left, top, right, bottom, hq;

    if (g_hudVisible == 0) {
        return;
    }
    if (!r2d_vectorActive()) {
        drawTargetBox(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, (int16)size, (int16)mode);
        return;
    }
    sz = size;
    if (g_halfScaleRender != 0) {
        sz >>= 1;
    }
    halfHeight = sz - (sz >> 2);
    right = centerX + (float)sz;
    left = centerX - (float)sz;
    bottom = centerY + (float)halfHeight;
    top = centerY - (float)halfHeight;
    if (mode == 0) {
        drawHudViewLineF(left, top, left, bottom);
        drawHudViewLineF(left, bottom, right, bottom);
        drawHudViewLineF(right, bottom, right, top);
        drawHudViewLineF(right, top, left, top);
    } else {
        hq = (float)(halfHeight >> 1);
        drawHudViewLineF(centerX, top, right, centerY - hq);
        drawHudViewLineF(right, centerY - hq, right, centerY + hq);
        drawHudViewLineF(right, centerY + hq, centerX, bottom);
        drawHudViewLineF(centerX, bottom, left, centerY + hq);
        drawHudViewLineF(left, centerY + hq, left, centerY - hq);
        drawHudViewLineF(left, centerY - hq, centerX, top);
    }
}

void drawMissileLock(void) {
    int16 markX, markY;
    if (g_lockToneFlag != 0 && g_hudVisible != 0) {
        drawStringActivePage("Missile Lock", 244, 150, 14);
        setDrawColor(COLOR_YELLOW);
        markX = 268;
        markY = 156;
        drawFullscreenLine(258, 156, 278, 156);
        drawFullscreenLine(markX, markY - 8, markX, markY + 8);
    }
}

void drawTargetLabel(const char *text, int16 color, int16 size) {
    if (vtxScratch.vproj.x.lo == -1) {
        return;
    }
    setDrawColor(color);
    if (size < vtxScratch.vproj.x.lo && 319 - size > vtxScratch.vproj.x.lo &&
        size < vtxScratch.vproj.y.lo && 88 - size > vtxScratch.vproj.y.lo) {
        drawTargetBoxF(g_hudProjXf, g_hudProjYf, size, 1);
    }
    if (vtxScratch.vproj.x.lo > 20 && vtxScratch.vproj.x.lo < 280 &&
        vtxScratch.vproj.y.lo > 0 && vtxScratch.vproj.y.lo < 82) {
        drawStringActivePage(text, vtxScratch.vproj.x.lo - (int16)strlen(text) * 2, vtxScratch.vproj.y.lo + 5, g_scopeArcColor);
    }
}

void buildRangeString(int16 rangeRaw) {
    msgSet("Range ");
    msgAddInt(rangeRaw >> 6);
    msgAdd(".");
    msgAddInt((rangeRaw & 0x3f) * 2 / 13);
    msgAdd(" km");
}
