// seg000 optimized code (/Ot)
#include "eg3dmap.h"
#include "egcode.h"
#include "egcombat.h"
#include "egdata.h"
#include "egframe.h"
#include "egkeys.h"
#include "egmath.h"
#include "egtacmap.h"
#include "egtarget.h"
#include "egthreat.h"
#include "egtypes.h"
#include "offsets.h"
#include "log.h"
#include "const.h"
#include "comm.h"

#include <dos.h>
#include <memory.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Private helpers for this translation unit. */
int samCanAcquireTarget(int slot, int targetX, int targetY, int targetAlt, int mode);
int16 markTargetReached(int16 targetIdx);

/* Player-missile proximity fuze, Q8 scale on the original speed-derived
 * detonation radius (256 = original). Shrinks how close-but-not-touching counts
 * as a hit so shots have to be pressed a bit harder; the target's model size is
 * a floor so a round never "misses" while inside the airframe. Incoming enemy
 * missiles (slot < 8) keep the original radius. */
static const int MISSILE_PROX_SCALE_Q8 = 176;

void fireAirThreat(int16 objIdx) {
    int16 p, a, b, c, bearing, e, f;
    uint16 acqRange;
    int16 h, idx, slot, k, l, range, n;

    idx = aircraftTypes[g_threatSpec].modelId;

    range = computeThreatRangeBearing(
        g_simObjects[objIdx].posX,
        g_simObjects[objIdx].posY,
        g_simObjects[objIdx].alt,
        idx,
        &bearing, (int16 *)&acqRange);

    g_threatToneLevel = 4;

    if ((uint16)range > acqRange) {
        /* close enough — increment heat */
        g_simObjects[objIdx].damage += ((g_difficultyTier + g_difficulty) * 16 + 0x20) >> ((g_playerPlaneFlags & 0x10) != 0);

        if (g_simObjects[objIdx].damage > 0xc0) {
            g_enemyAlertFlag++;
            g_simObjects[objIdx].flags.b[1] |= AIRCRAFTF_DETECTED_PLAYER >> 8;
            updateThreatAlert();

            slot = objIdx % (g_difficulty + 1);

            if (g_difficulty * 2 >= g_enemyAircraftCount &&
                g_projectiles[slot].ttl == 0 &&
                acqRange > 8 &&
                abs16Compat((int16)(bearing - g_simObjects[objIdx].heading.w)) < 0x1800) {

                idx = g_simObjects[objIdx].weaponType;

                if ((unsigned)sams[idx].lockRange > (acqRange >> 1)) {
                    if ((uint16)(-(g_difficulty * 3 - 0x10)) < acqRange) {
                        if (acqRange < 0x1000) {
                            if (idx != 0) {

                                /* launch missile into slot j */
                                g_projectiles[slot].mapX = g_simObjects[objIdx].posX;
                                g_projectiles[slot].mapY = g_simObjects[objIdx].posY;
                                /* seed the fine position from the launcher's fine
                                 * coords (posX/Y are worldX/Y>>5, so fine>>5 == map) */
                                g_projectiles[slot].fineX = g_simObjects[objIdx].worldX & 0x1FFFFF;
                                g_projectiles[slot].fineY = g_simObjects[objIdx].worldY & 0x1FFFFF;
                                g_projectiles[slot].alt = g_simObjects[objIdx].alt - 25;
                                g_projectiles[slot].speed = sams[idx].maxSpeed >> 6;
                                g_projectiles[slot].heading = g_simObjects[objIdx].heading.w;
                                g_projectiles[slot].pitch = g_simObjects[objIdx].pitch - 0x400;
                                g_projectiles[slot].bank = g_simObjects[objIdx].bank.w;

                                g_projectiles[slot].ttl = (int16)((((int32)sams[idx].lockRange << 3) * (int32)g_frameRateScaling) / (int32)g_projectiles[slot].speed);

                                g_projectiles[slot].specIdx = idx;
                                g_projectiles[slot].targetRef = -objIdx;

                                strcpy(strBuf, sams[idx].name);
                                strcat(strBuf, " fired by ");
                                strcat(strBuf, aircraftTypes[g_threatSpec].name);
                                hudMessage(strBuf);

                                makeSound(SOUND_ENEMY_LAUNCH, 2);
                                scheduleEventCheck(objIdx + VIEWOBJ_AIRCRAFT, 2);

                                if (randomRange(4) == 0) {
                                    g_simObjects[objIdx].flags.b[0] |= AIRCRAFTF_RETURNING;
                                }
                            }
                        }
                    }
                }
            }
        }
        g_simObjects[objIdx].flags.b[0] |= AIRCRAFTF_TRACKING;
    } else {
        g_simObjects[objIdx].flags.b[0] &= ~AIRCRAFTF_TRACKING;
        g_simObjects[objIdx].damage -= 0x20;
    }

    g_simObjects[objIdx].damage =
        clampRange(g_simObjects[objIdx].damage, 0, 0xff);
}

// ==== seg000:0x783A ====
void spawnEnemyAircraft(int16 slot, int16 objType) {
    int16 spec;

    spec = g_simObjects[slot].spec;
    g_simObjects[slot].heading.w = (g_takeoffNorthDir == 1) ? 0 : (int16)0x8000;
    if (g_mapTargets[objType].flags & TARGETF_CARRIER) {
        g_simObjects[slot].posX = g_takeoffNorthDir * 3 + g_mapTargets[objType].mapX;
        g_simObjects[slot].posY = g_mapTargets[objType].mapY - g_takeoffNorthDir * 12;
        g_simObjects[slot].alt = 140;
        g_simObjects[slot].speed = 100;
        g_simObjects[slot].heading.b[1] += 0xfc;
    } else {
        g_simObjects[slot].posX = g_mapTargets[objType].mapX;
        g_simObjects[slot].posY = 30 * g_takeoffNorthDir + g_mapTargets[objType].mapY;
        g_simObjects[slot].alt = 12;
        g_simObjects[slot].speed = 10;
    }
    g_simObjects[slot].worldX = (int32)(uint16)g_simObjects[slot].posX << 5;
    g_simObjects[slot].worldY = (int32)(uint16)g_simObjects[slot].posY << 5;
    g_simObjects[slot].pitch = 0;
    g_simObjects[slot].bank.w = 0;
    g_simObjects[slot].flags.w |= AIRCRAFTF_IN_USE | AIRCRAFTF_PRESENT | AIRCRAFTF_TAKEOFF;
    g_simObjects[slot].objType = objType;
    g_simObjects[slot].timer = (int16)(((int32)aircraftTypes[spec].range << 11) * (int32)g_frameRateScaling / (int32)aircraftTypes[spec].maxSpeed);
    if (g_padlockAircraft == -1) {
        g_simObjects[slot].flags.b[1] &= ~(AIRCRAFTF_ESCORT >> 8);
    }
    placeString(objType);
    strcat(strBuf, " - ");
    strcat(strBuf, aircraftTypes[g_simObjects[slot].spec].name);
    strcat(strBuf, " taking off");
    if (slot < g_mapPlaneCount - 4) {
        hudMessage(strBuf);
    }
}

// ==== seg000:0x79ee ====
void updateThreatTargeting(void) {
    int16 slot, scan, mode, spec, locked, aimY, bestIdx, step, delta;
    int16 viewX, viewY, alt0, bear, wpX, wpY, ring, acq, wp;
    uint16 best, dist;

    switchIndicatorColor(0, 8);
    switchIndicatorColor(1, 8);
    if (mapEvents[0].ttl != 0) {
        viewX = mapEvents[0].mapX;
        viewY = mapEvents[0].mapY;
    } else {
        viewX = g_playerMapX;
        viewY = g_playerMapY;
    }

    for (slot = 0; slot < 12; slot++) {
        if (g_projectiles[slot].ttl != 0) {
            spec = g_projectiles[slot].specIdx;
            locked = 0;
            aimY = 0;
            mode = sams[spec].weaponClass;

            if (slot < 8) {
                plotMapObject(g_projectiles[slot].mapX, g_projectiles[slot].mapY, g_projectiles[slot].targetLock, 0);
                alt0 = g_playerViewAlt;
                locked = samCanAcquireTarget(slot, viewX, viewY, g_playerViewAlt, mode);
                best = g_acqRange;
                aimY = g_acqAimY;
                scan = 1;
                do {
                    if ((mapEvents[scan].type == DECOY_FLARE && mode <= WCLASS_HEAT_REAR) ||
                        (mapEvents[scan].type == DECOY_CHAFF &&
                         (mode == WCLASS_RADAR_1 || mode == WCLASS_RADAR_2 ||
                          (mode == WCLASS_RADAR_3 &&
                           -(g_difficulty * 12 - 0x40) >
                               abs(abs((int16)(aimY - g_ourHead) >> 8) - 0x40))))) {
                        acq = samCanAcquireTarget(slot, mapEvents[scan].mapX,
                                                  mapEvents[scan].mapY, g_playerViewAlt, mode);
                        if (acq != 0) {
                            aimY = acq;
                            locked = 0;
                        }
                    }
                    scan++;
                } while (scan < 4);

                if (best > 0x200) {
                    if (g_projectiles[slot].targetRef > 2 &&
                        !(g_mapTargets[g_projectiles[slot].targetRef].flags & TARGETF_TRACKING))
                        locked = 0;
                    if (g_projectiles[slot].targetRef <= 0 &&
                        !(g_simObjects[-g_projectiles[slot].targetRef].flags.b[0] & AIRCRAFTF_TRACKING))
                        locked = 0;
                }
                if (g_projectiles[slot].speed < (sams[spec].maxSpeed >> 6) && (frameTick & 1))
                    g_projectiles[slot].speed++;
            } else {
                best = 0x7fff;
                if (mode == WCLASS_AIR_TO_AIR) {
                    for (scan = 0; scan < g_mapPlaneCount; scan++) {
                        /* A2A: once the shot has a remembered launch target
                           (targetLock, a g_simObjects index) only that contact is
                           eligible, so the missile tracks the target that was
                           locked at fire time instead of re-acquiring the nearest
                           one each frame. targetLock == -1 (boresight shot) keeps
                           the original nearest-contact scan. */
                        if (g_projectiles[slot].targetLock != -1 &&
                            scan != g_projectiles[slot].targetLock)
                            continue;
                        if ((g_simObjects[scan].flags.b[0] & AIRCRAFTF_PRESENT) &&
                            g_simObjects[scan].speed != 0) {
                            acq = samCanAcquireTarget(slot, g_simObjects[scan].posX,
                                                      g_simObjects[scan].posY,
                                                      g_simObjects[scan].alt, mode);
                            if ((unsigned)g_acqRange < best && acq != 0) {
                                aimY = g_acqAimY;
                                best = g_acqRange;
                                bestIdx = scan;
                                alt0 = g_simObjects[scan].alt;
                                locked = 1;
                                if (best < 0x180) {
                                    g_simObjects[scan].flags.b[0] |= AIRCRAFTF_NEAR_MISS;
                                    scheduleEventCheck(scan + VIEWOBJ_AIRCRAFT, 1);
                                }
                            }
                        }
                    }
                }
                if (g_projectiles[slot].speed < (sams[spec].maxSpeed >> 6) && (frameTick & 1)) {
                    g_projectiles[slot].speed++;
                    aimY = g_projectiles[slot].heading;
                }
                if (mode == WCLASS_ANTI_RADAR || mode == WCLASS_AIR_TO_GROUND || mode == WCLASS_ANTI_SHIP || mode == WCLASS_GUIDED_BOMB) {
                    if (g_projectiles[slot].targetLock == -1) {
                        for (scan = 0; scan < g_mapTargetCount; scan++) {
                            if ((mode != WCLASS_ANTI_RADAR || g_mapTargets[scan].active != 0) &&
                                (((mode == WCLASS_ANTI_SHIP || mode == WCLASS_AIR_TO_GROUND) && (g_mapTargets[scan].flags & TARGETF_BOAT)) ||
                                 (mode != WCLASS_ANTI_SHIP && !(g_mapTargets[scan].flags & TARGETF_BOAT))) &&
                                (acq = samCanAcquireTarget(slot, g_mapTargets[scan].mapX,
                                                           g_mapTargets[scan].mapY, 0, mode),
                                 (unsigned)g_acqRange < best && acq != 0)) {
                                aimY = g_acqAimY;
                                best = g_acqRange;
                                bestIdx = scan;
                                alt0 = 0;
                                locked = 1;
                            }
                        }
                    } else {
                        scan = g_projectiles[slot].targetLock;
                        acq = samCanAcquireTarget(slot, g_mapTargets[scan].mapX,
                                                  g_mapTargets[scan].mapY, 0, mode);
                        if (acq != 0) {
                            aimY = g_acqAimY;
                            best = g_acqRange;
                            bestIdx = scan;
                            alt0 = 0;
                            locked = 1;
                            if (best < 0xc0)
                                scheduleEventCheck(scan + VIEWOBJ_TARGET, 1);
                        }
                    }
                }
            }

            if (locked != 0 && slot < 8 &&
                abs16Compat((int16)(g_acqAimY - g_projectiles[slot].heading)) < 0x1000 && mapEvents[0].ttl == 0) {
                if (mode <= 0 && (frameTick & 2))
                    switchIndicatorColor(1, 0xc);
                if (mode != WCLASS_HEAT_REAR && !(frameTick & 2))
                    switchIndicatorColor(0, 0xe);
                if ((frameTick & 3) == 0 && best < (uint16)(g_projectiles[slot].speed << 5)) {
                    makeSound(SOUND_MISSILE_CLOSE, 1);
                    scheduleEventCheck(slot, 2);
                }
            }

            /* Steer whenever a target is locked. aimY is the target *bearing*, and
               0x0000 (due north) is a valid bearing — gating on aimY != 0 dropped
               all guidance for a target lying due north, so a shot at a contact
               spawned directly ahead (mission start puts you dead astern of the
               locked target, bearing exactly 0) flew its launch attitude (pitched
               down 0x1000) ballistically into the ground. locked is the real
               have-a-target flag. */
            if (locked != 0) {
                delta = aimY - g_projectiles[slot].heading;
                if (slot < 8)
                    delta = clampRange(delta, -(g_difficulty + 1) << 8,
                                       (g_difficulty + 1) << 8);
                delta = clampRange(delta, -(sams[spec].turnRate * 0x80),
                                   sams[spec].turnRate * 0x80);
                g_projectiles[slot].heading += (delta << 2) / g_frameRateScaling;
                g_projectiles[slot].bank = delta << 1;
                if (slot < 8 && best < 0x400) {
                    aimY = computeBearing((alt0 - g_projectiles[slot].alt) >> 4, abs((int16)best));
                } else {
                    aimY = computeBearing(((alt0 - g_projectiles[slot].alt) >> 5) +
                                              (abs((int16)best) > 0x140 ? abs((int16)best) >> 3 : 0),
                                          abs((int16)best));
                }
                bear = aimY - g_projectiles[slot].pitch;
                bear = clampRange(bear, -(sams[spec].turnRate << 0xb),
                                  sams[spec].turnRate << 9);
                g_projectiles[slot].pitch += (bear << 2) / g_frameRateScaling;
            } else {
                if (g_projectiles[slot].pitch > 0 && mode != WCLASS_FREE_FALL_BOMB)
                    g_projectiles[slot].pitch -=
                        (signOf(g_projectiles[slot].pitch) << 0xc) / g_frameRateScaling;
            }

            if (mode == WCLASS_GUIDED_BOMB && g_projectiles[slot].pitch > -0x800)
                g_projectiles[slot].pitch = -0x800;
            if (mode == WCLASS_FREE_FALL_BOMB || g_projectiles[slot].alt == 1) {
                if ((g_projectiles[slot].pitch -= 0x800 / g_frameRateScaling) <
                    g_projectiles[slot].targetRef)
                    g_projectiles[slot].pitch = g_projectiles[slot].targetRef;
            }

            /* Advance the position at fine (mapX<<5) scale, keeping the fraction
             * the original truncated twice per step (step's <<3/scaling divide and
             * sinMul's whole-map-unit result) — slow or oblique flight otherwise
             * stair-steps a map unit at a time. mapX/mapY are derived (fine>>5). */
            step = (int)(((long)cosMul(g_projectiles[slot].pitch, g_projectiles[slot].speed) << 8) / g_frameRateScaling);
            if (mode == 30) {
                step /= 2;
                g_projectiles[slot].alt += sinMul(g_projectiles[slot].pitch,
                                                  (g_projectiles[slot].speed << 7) / g_frameRateScaling);
            } else {
                g_projectiles[slot].alt += sinMul(g_projectiles[slot].pitch,
                                                  (int16)(*(uint8 *)&g_projectiles[slot].speed << 8) / g_frameRateScaling);
            }
            g_projectiles[slot].fineX = (g_projectiles[slot].fineX +
                                         (int32)(((int64)sine(g_projectiles[slot].heading) * step) >> 15)) & 0x1FFFFF;
            g_projectiles[slot].fineY = (g_projectiles[slot].fineY -
                                         (int32)(((int64)cosine(g_projectiles[slot].heading) * step) >> 15)) & 0x1FFFFF;
            g_projectiles[slot].mapX = (uint16)(g_projectiles[slot].fineX >> 5);
            g_projectiles[slot].mapY = (uint16)(g_projectiles[slot].fineY >> 5);
            (g_projectiles + slot)->ttl--;
            if (slot < 8) {
                if (locked == 0)
                    *(uint8 *)&g_projectiles[slot].alt &= 0xfe;
                else
                    *(uint8 *)&g_projectiles[slot].alt |= 1;
            }
            *(char *)&g_posVisibleFlag = 0;
            if ((slot & 3) == (frameTick & 3))
                testWorldPosVisible(g_projectiles[slot].mapX, g_projectiles[slot].mapY, g_projectiles[slot].alt);

            if (g_projectiles[slot].alt < 0 || *(int8 *)&g_posVisibleFlag != 0) {
                g_hitMapX = g_projectiles[slot].mapX;
                g_hitMapY = g_projectiles[slot].mapY;
                g_hitAlt = g_projectiles[slot].alt;
                /* -3 (DOS wrote 0xfffd into a 16-bit int; as a 32-bit int that
                 * is +65533 and the impact burst lingers for ~65k frames). */
                g_hitEffectTimer = -3;
                g_savedSamTtl = g_projectiles[slot].ttl;
                (g_projectiles + slot)->ttl = 0;
                strcpy(strBuf,
                       missiles[g_projectiles[slot].weaponIdx].longName);
                if (mode == WCLASS_FREE_FALL_BOMB || mode == WCLASS_RETARDED_BOMB || mode == WCLASS_GUIDED_BOMB) {
                    scheduleTimedEvent(VIEW_COCKPIT, 1);
                    makeSound(SOUND_EXPLOSION, 2);
                    strcat(strBuf, " misses ");
                    dist = rangeApprox(g_hitMapX - g_mapTargets[g_loftTargetIdx].mapX,
                                       g_hitMapY - g_mapTargets[g_loftTargetIdx].mapY);
                    if (dist < (uint16)(0x100 / (g_difficulty + 1))) {
                        destroyGroundTarget(g_loftTargetIdx);
                        strcat(strBuf, " destroyed by ");
                        strcat(strBuf,
                               missiles[g_projectiles[slot].weaponIdx].longName);
                        g_hitEffectTimer = 8;
                        g_hitAlt = 0;
                    } else {
                        wp = findWaypointEntry(g_hitMapX, g_hitMapY);
                        if (wp == -1 || (g_mapTargets[wp].flags & TARGETF_DESTROYED))
                            goto msg_done;
                        wpX = (int16)(g_nearestTileObj->x >> 5);
                        wpY = -((int16)(g_nearestTileObj->y >> 5) - 0x8000);
                        dist = rangeApprox(g_hitMapX - wpX, g_hitMapY - wpY);
                        if (dist >= (uint16)(0x180 / (g_difficulty + 2)))
                            goto msg_done;
                        destroyGroundTarget(wp);
                        strcat(strBuf, " destroyed by ");
                        strcat(strBuf,
                               missiles[g_projectiles[slot].weaponIdx].longName);
                        g_hitEffectTimer = 8;
                        g_hitAlt = 0;
                    }
                msg_done:
                    hudMessage(strBuf);
                } else if (slot >= 8 && g_projectiles[slot].ttl > g_frameRateScaling * 2) {
                    strcat(strBuf, " ground impact");
                    hudMessage(strBuf);
                }
            }

            long baseDetR = (long)(g_projectiles[slot].speed << 4) / g_frameRateScaling;
            long detR = baseDetR;
            if (locked != 0 && slot >= 8) {
                int tr = 0;
                detR = (baseDetR * MISSILE_PROX_SCALE_Q8) >> 8;
                if (mode == 7)
                    tr = aircraftModelRadius(g_simObjects[bestIdx].spec) >> 4;
                else if (mode == 4 || mode == 5 || mode == 6 || mode == 28)
                    tr = groundModelRadius(g_mapTargets[bestIdx].nameIndex) >> 4;
                if (detR < tr) detR = tr;
            }

            if ((uint16)((abs(alt0 - g_projectiles[slot].alt) >> 5) + best) < (uint16)detR &&
                locked != 0) {
                g_hitMapX = g_projectiles[slot].mapX;
                g_hitMapY = g_projectiles[slot].mapY;
                g_hitAlt = g_projectiles[slot].alt;
                g_hitEffectTimer = 8;
                if (g_projectiles[slot].ttl != 0)
                    g_savedSamTtl = g_projectiles[slot].ttl;
                g_projectiles[slot].ttl = 0;
                if (slot < 8) {
                    if (mapEvents[0].ttl == 0) {
                        strcpy(strBuf, "Hit by ");
                        strcat(strBuf, sams[spec].name);
                        hudMessage(strBuf);
                        bombTarget();
                        ring = (frameTick >> 1) & 7;
                        g_particles[ring].posX = g_hitMapX;
                        g_particles[ring].posY = g_hitMapY;
                        g_particles[ring].alt = g_hitAlt;
                        if (!(g_playerPlaneFlags & PLAYERF_TRAINING))
                            appendMapEvent(5, spec);
                    }
                } else {
                    if (mode == WCLASS_AIR_TO_AIR) {
                        destroyAircraft(bestIdx);
                        ring = (frameTick >> 1) & 7;
                        g_particles[ring].posX = g_hitMapX =
                            g_simObjects[bestIdx].posX;
                        g_particles[ring].posY = g_hitMapY =
                            g_simObjects[bestIdx].posY;
                        g_particles[ring].alt = g_hitAlt =
                            g_simObjects[bestIdx].alt;
                    } else {
                        if (missileTargetCompat(g_projectiles[slot].weaponIdx, bestIdx) >
                                randomRange(4) ||
                            (uint16)(g_frameRateScaling * 10) <= g_savedSamTtl) {
                            destroyGroundTarget(bestIdx);
                        } else {
                            strcpy(strBuf, "Ineffective");
                        }
                        g_projectiles[slot].ttl = 0;
                        g_threatActiveTimer = g_threatTimerInit;
                        g_threatRefX = g_hitMapX;
                        g_threatRefY = g_hitMapY;
                        g_threatRefZ = 3000;
                    }
                    strcat(strBuf, " hit by ");
                    strcat(strBuf, sams[spec].name);
                    hudMessage(strBuf);
                }
            }

            if (slot < 8 && g_projectiles[slot].ttl != 0) {
                g_projectiles[slot].targetLock =
                    readMapPixelColor(g_projectiles[slot].mapX, g_projectiles[slot].mapY);
                if (frameTick & 1)
                    plotMapObject(g_projectiles[slot].mapX, g_projectiles[slot].mapY, 0xe, 0);
            }
        }
    }
}

// ==== seg000:0x85be ====
int samCanAcquireTarget(int slot, int targetX, int targetY, int targetAlt, int mode) {
    int bearDiff, range, dx, dy;

    dx = targetX - g_projectiles[slot].mapX;
    dy = targetY - g_projectiles[slot].mapY;
    range = rangeApprox(dx, dy);
    g_acqAimY = computeBearing(dx, -dy);
    if (g_projectiles[slot].speed * 24 / g_frameRateScaling > range) {
        g_acqRange = range;
        return 1;
    }
    bearDiff = abs16Compat((int16)(g_acqAimY - g_projectiles[slot].heading));
    if (bearDiff > 0x1000 && mode != 3) {
        if (bearDiff > 0x6000 && slot < 8) {
            if ((g_projectiles[slot].speed << 4) / g_frameRateScaling < range) {
                g_projectiles[slot].ttl = clampRange(g_projectiles[slot].ttl, 0, g_frameRateScaling << 4);
            }
        }
        return 0;
    }
    if (mode == 0) {
        if (abs16Compat((int16)(g_projectiles[slot].heading - g_ourHead)) > 0x2000) {
            return 0;
        }
    }
    if (mode == WCLASS_HEAT_REAR) {
        g_acqRange = range;
        return 1;
    }
    bearDiff = abs16Compat((int16)(g_projectiles[slot].heading - g_ourHead));
    if (abs(bearDiff - 0x4000) >= 0x2000 - g_difficulty * 2048) {
        g_acqRange = range;
        return 1;
    }
    return 0;
}

// ==== seg000:0x86f8 ====
void destroyAircraft(int16 objIdx) {
    int16 eventType;

    if (!(g_simObjects[objIdx].flags.b[0] & AIRCRAFTF_SHOT_DOWN)) {
        aircraftTypes[g_simObjects[objIdx].spec].killCount += 1;
        if (g_simObjects[objIdx].flags.w & 0x800) {
            g_enemyAirRemaining--;
        }
        if (objIdx == g_padlockAircraft) {
            g_padlockAircraft = -1;
        }
        g_simObjects[objIdx].flags.b[0] |= AIRCRAFTF_SHOT_DOWN;
        g_smokeSourceIdx = -1;
        g_wreckX = g_simObjects[objIdx].posX;
        g_wreckY = g_simObjects[objIdx].posY;
        g_wreckAlt = g_simObjects[objIdx].alt;
        g_wreckFallVel = 0x80;
        eventType = 3;
        appendMapEvent(eventType, (g_simObjects[objIdx].flags.w & AIRCRAFTF_DETECTED_PLAYER ? 0x80 : 0) + g_simObjects[objIdx].spec);
        if (g_simObjects[objIdx].speed != 0) goto done;
        g_simObjects[objIdx].flags.w &= AIRCRAFTF_PERSISTENT;
    done:;
    }
    strcpy(strBuf, aircraftTypes[g_simObjects[objIdx].spec].name);
    makeSound(SOUND_EXPLOSION, 2);
    if (g_currentWeaponType == WEAPONTYPE_AIR_TO_AIR && objIdx == g_airTargetLock) {
        g_lockedTargetKilled = 1;
    }
}

void destroyGroundTarget(int16 targetIdx) {
    int16 eventType, slot, symbol;

    placeString(targetIdx);
    eventType = 1;
    if ((g_mapTargets[targetIdx].flags & TARGETF_DESTROYED) == 0) {
        if (g_mapTargets[targetIdx].flags & 0x1000) {
            g_enemyGroundRemaining--;
        }

        g_nearestTileObj = findNearestTileObject(
            (int32)g_mapTargets[targetIdx].mapX << 5,
            (0x8000L - (int32)g_mapTargets[targetIdx].mapY) << 5);

        if (targetIdx != 0) {
            if (g_mapTargets[targetIdx].active == 0) {
                eventType = 12;
            }
            *((uint8 *)&g_mapTargets[targetIdx].flags) |= TARGETF_DESTROYED;
            g_mapTargets[targetIdx].active = 0;
            for (slot = 0; slot < 2; slot++) {
                if (g_targetSlots[slot].targetIndex == targetIdx) {
                    markTargetReached(slot);
                    eventType |= (slot != 0 ? 0x40 : 0x80);
                    g_destroyedCueDeadline = frameTick + g_frameRateScaling;
                    makeSound(SOUND_BIG_EXPLOSION, 2);
                }
            }
            appendMapEvent(eventType, targetIdx);
            symbol = getTargetSymbol(targetIdx);
        } else {
            if (isTargetOverWater(targetIdx) != 0) {
                symbol = (int16)(char)g_waterTargetId[0];
            } else {
                symbol = (int16)(char)g_landTargetId[0];
            }
            if (symbol != g_nearestTileObj->id) {
                g_tileKillTally[g_nearestTileObj->id]++;
                appendMapEvent(2, g_nearestTileObj->id);
            }
            *(((uint8 *)&symbol) + 1) |= 1;
            g_mapTargets[targetIdx].nameIndex = symbol;
        }

        if (g_nearestTileObj != 0) {
            addTileEntry(g_nearestTileObj, shapeDataOffset(symbol), symbol);
        }
    }

    g_smokeSourceIdx = targetIdx;
    makeSound(SOUND_EXPLOSION, 2);
    if (g_currentWeaponType == WEAPONTYPE_AIR_TO_GROUND && targetIdx == g_groundTargetLock) {
        g_lockedTargetKilled = 1;
    }
    if (g_mapMode == MAPMODE_MAP) {
        redrawTacMap(g_playerMapX, g_playerMapY);
    }
    if (g_difficulty < DIFFICULTY_VETERAN) {
        updateThreatAlert();
    }
}

// ==== seg000:0x89aa ====
int16 markTargetReached(int16 targetIdx) {
    if (g_playerPlaneFlags & (PLAYERF_PRIMARY_DONE >> targetIdx)) {
        return 0;
    }
    if (g_targetSlots[targetIdx].state == 4 || g_targetSlots[targetIdx].state == 3) {
        appendMapEvent((targetIdx != 0 ? 0x40 : 0x80) + 0x0b, 0);
    }
    if (targetIdx != 0) {
        strcpy(strBuf, "Second. target");
        waypointIndex = 1;
        g_playerPlaneFlags |= PLAYERF_SECONDARY_DONE;
    } else {
        strcpy(strBuf, "Primary target");
        waypointIndex = 2;
        g_playerPlaneFlags |= PLAYERF_PRIMARY_DONE;
    }
    if ((g_playerPlaneFlags & (PLAYERF_SECONDARY_DONE | PLAYERF_PRIMARY_DONE)) == (PLAYERF_SECONDARY_DONE | PLAYERF_PRIMARY_DONE)) {
        waypointIndex = 3;
    }
    return 1;
}

extern int16 randomRange(int16);
void bombTarget(void) {
    int16 hit;
    if (!(g_playerPlaneFlags & PLAYERF_TRAINING) && g_autopilotEngaged != -1) {
        hit = 0;
        goto check;
        do {
            g_bombDamageMask |= (1 << randomRange(8));
            g_gunHits++;
            hit++;
        check:;
        } while (hit <= g_difficulty);
        refreshActivePanel(PANEL_DAMAGE);
        g_damageTakenFlag = 1;
        makeSound(SOUND_BIG_EXPLOSION, 2);
    }
}

// ==== seg000:0x8aa6 ====

void fireMissile() {
    int16 spec, tmp, weaponIdx, slot;

    if (abs(g_ourRoll) > 0x3000) return;
    if (g_inLandingCorridor != 0) return;
    if (g_ejectState != 0) return;

    weaponIdx = missleSpec[missileSpecIndex].weaponIdx;
    spec = missiles[weaponIdx].specIndex;

    if (missleSpec[missileSpecIndex].ammo == 0) {
        strcpy(strBuf, missiles[weaponIdx].longName);
        strcat(strBuf, ":0");
        setTimedMessage(strBuf);
        goto end;
    }

    if (spec == 0) return;
    if (spec == -1) return;

    missleSpec[missileSpecIndex].ammo--;

    if (g_hudVisible != 0) {
        setDrawColor(COLOR_BLACK);
        tmp = ammoNumX[missileSpecIndex];
        fillRectBoth(tmp - 1, 190, tmp + 2, 194);
        drawNumber(missleSpec[missileSpecIndex].ammo, tmp, 190, 0x0c);
        strcpy(strBuf, missiles[weaponIdx].longName);
        strcat(strBuf, ":");
        strcat(strBuf, itoa(missleSpec[missileSpecIndex].ammo, g_itoaScratch, 10));
        setTimedMessage(strBuf);
    }

    slot = -1;
    tmp = 8;
    do {
        if (g_projectiles[tmp].ttl == 0) {
            slot = tmp;
        }
        tmp++;
    } while (tmp < 12);

    if (slot == -1) goto check_end;

    g_projectiles[slot].mapX = g_playerMapX;
    g_projectiles[slot].mapY = g_playerMapY;
    /* Seed the fine position with the player's sub-map-unit remainder so the
     * missile doesn't visibly snap to the 32-fine-unit map grid on the first
     * frame. Both keep fine>>5 == the coarse coord set above (g_playerMapX =
     * (g_playerWorldX+0x10)>>5, g_playerMapY = 0x8000-((g_playerWorldY+0x10)>>5)). */
    g_projectiles[slot].fineX = (((int32)(uint16)g_playerMapX << 5) + ((g_playerWorldX + 0x10) & 0x1f)) & 0x1FFFFF;
    g_projectiles[slot].fineY = (((int32)(uint16)g_playerMapY << 5) + (0x1f - ((g_playerWorldY + 0x10) & 0x1f))) & 0x1FFFFF;
    g_projectiles[slot].alt = g_playerViewAlt - 20;
    g_projectiles[slot].speed = (uint16)g_velocity >> 11;
    g_projectiles[slot].heading = g_ourHead;
    g_projectiles[slot].pitch = g_ourPitch;
    g_projectiles[slot].bank = g_ourRoll;

    g_projectiles[slot].ttl = (int16)(((int32)sams[spec].lockRange << (6 - (sams[spec].weaponClass == WCLASS_AIR_TO_GROUND ? 3 : 2))) * (int32)g_frameRateScaling / (int32)((sams[spec].maxSpeed >> 6) + 1)) + 6;

    if (g_projectiles[slot].ttl <= 6) {
        g_projectiles[slot].ttl = 999;
    }

    g_projectiles[slot].specIdx = spec;
    g_projectiles[slot].weaponIdx = weaponIdx;
    g_projectiles[slot].targetLock = -1;

    if (spec != SAM_IDX_FFBOMB) {
        g_projectiles[slot].pitch -= 0x1000;
    } else {
        g_projectiles[slot].targetRef = computeLoftAngle() - 0x400;
        g_loftTargetIdx = g_groundTargetLock;
    }

    if (g_groundTargetLock >= 0 && sams[spec].weaponClass == WCLASS_AIR_TO_GROUND) {
        g_projectiles[slot].targetLock = g_groundTargetLock;
    }

    if (g_groundTargetLock >= 0 && sams[spec].weaponClass == WCLASS_ANTI_SHIP && (g_mapTargets[g_groundTargetLock].flags & TARGETF_BOAT)) {
        g_projectiles[slot].targetLock = g_groundTargetLock;
    }

    /* A2A missiles (weaponClass 7): remember the air contact the HUD had locked
       (g_airTargetLock, a g_simObjects index) so the shot tracks that specific
       target for its whole flight — the mode-7 update reuses this rather than
       re-acquiring the nearest contact each frame. Firing without an air lock
       (g_airTargetLock == -1) leaves targetLock -1 → boresight nearest-scan. */
    if (g_airTargetLock >= 0 && sams[spec].weaponClass == WCLASS_AIR_TO_AIR) {
        g_projectiles[slot].targetLock = g_airTargetLock;
    }

    if (spec == 29) {
        g_projectiles[slot].pitch = (int16)0xc000;
        g_projectiles[slot].speed = 1;
    }

    g_lastMissileSlot = slot;
    strcpy(strBuf, missiles[weaponIdx].longName);
    strcat(strBuf, " fired");
    hudMessage(strBuf);

    makeSound(sams[spec].lockRange != 0 ? SOUND_MISSILE_FIRED : SOUND_BOMB_RELEASED, 2);

    scheduleEventCheck(slot, 1);

check_end:
    if (g_activePanelMode == PANEL_WEAPONS) {
        refreshActivePanel(PANEL_WEAPONS);
    }
end:;
}

// ==== seg000:0x8df4 ====
void testWorldPosVisible(int16 worldX, int16 worldY, int16 worldZ) {
    *(char *)&g_posVisibleFlag = 0;
    drawNearestTileObject((int32)worldX << 5, -((int32)worldY - 0x8000L) << 5, (int32)worldZ);
}
