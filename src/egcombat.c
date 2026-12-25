// seg000 optimized code (/Ot)
#include "eg3dmap.h"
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
#include "pointers.h"
#include "log.h"
#include "slot.h"
#include "const.h"
#include "comm.h"

#include <dos.h>
#include <memory.h>
#include <conio.h>
#include <bios.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Private helpers for this translation unit. */
int16 samCanAcquireTarget(int16 slot, int16 targetX, int16 targetY, int16 targetAlt, int16 mode);
int16 markTargetReached(int16 targetIdx);

void fireAirThreat(int16 objIdx) {
    char unusedL0[4];
    uint16 acqRange;
    int16 idx, missileSlot, range, threatBearing;
    char unusedL[8];
    int16 unused;
    char unusedG[4];
    int16 unusedJ;

    (void)unusedL;
    (void)unusedL0;
    (void)unused;
    (void)unusedG;
    (void)unusedJ;

    idx = aircraftTypes[g_threatSpec].modelId;

    range = computeThreatRangeBearing(
        g_simObjects[objIdx].posX,
        g_simObjects[objIdx].posY,
        g_simObjects[objIdx].alt,
        idx,
        &threatBearing, (int16 *)&acqRange);

    g_threatToneLevel = 4;

    if ((uint16)range > acqRange) {
        /* close enough — increment heat */
        g_simObjects[objIdx].damage += ((g_difficultyTier + g_difficulty) * 16 + 0x20) >> ((g_playerPlaneFlags & 0x10) != 0);

        if (g_simObjects[objIdx].damage > 0xc0) {
            g_enemyAlertFlag++;
            g_simObjects[objIdx].flags.b[1] |= AIRCRAFTF_DETECTED_PLAYER >> 8;
            updateThreatAlert();

            missileSlot = objIdx % (g_difficulty + 1);

            if (g_difficulty * 2 >= g_enemyThreatCount &&
                g_projectiles[missileSlot].ttl == 0 &&
                acqRange > 8 &&
                abs(threatBearing - g_simObjects[objIdx].heading.w) < 0x1800) {

                idx = g_simObjects[objIdx].weaponType;

                if (sams[idx].lockRange > (acqRange >> 1)) {
                    if ((uint16)(-(g_difficulty * 3 - 0x10)) < acqRange) {
                        if (acqRange < 0x1000) {
                            if (idx != 0) {

                                /* launch the missile */
                                idx = idx; /* needed to match */
                                g_projectiles[missileSlot].mapX = g_simObjects[objIdx].posX;
                                g_projectiles[missileSlot].mapY = g_simObjects[objIdx].posY;
                                missileSlot = missileSlot; /* needed to match */
                                objIdx = objIdx;           /* needed to match */
                                g_projectiles[missileSlot].alt = g_simObjects[objIdx].alt - 25;
                                g_projectiles[missileSlot].speed = sams[idx].maxSpeed >> 6;
                                g_projectiles[missileSlot].heading = g_simObjects[objIdx].heading.w;
                                g_projectiles[missileSlot].pitch = g_simObjects[objIdx].pitch - 0x400;
                                g_projectiles[missileSlot].bank = g_simObjects[objIdx].bank.w;

                                g_projectiles[missileSlot].ttl = (int16)((((int32)sams[idx].lockRange << 3) * (int32)g_frameRateScaling) / (int32)g_projectiles[missileSlot].speed);

                                g_projectiles[missileSlot].specIdx = idx;
                                missileSlot = missileSlot; /* needed to match */
                                g_projectiles[missileSlot].targetRef = -objIdx;

                                idx = idx; /* needed to match */
                                strcpy(strBuf, sams[idx].name);
                                strcat(strBuf, " fired by ");
                                strcat(strBuf, aircraftTypes[g_threatSpec].name);
                                hudMessage(strBuf);

                                makeSound(SOUND_ENEMY_LAUNCH, 2);
                                commData->restartFlag++;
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
    g_simObjects[slot].heading.w = (g_northSouthSign == 1) ? 0 : (int16)0x8000;
    if (g_mapTargets.targets[objType].flags & TARGETF_CARRIER) {
        g_simObjects[slot].posX = g_northSouthSign * 3 + g_mapTargets.targets[objType].mapX;
        g_simObjects[slot].posY = g_mapTargets.targets[objType].mapY - g_northSouthSign * 12;
        g_simObjects[slot].alt = 140;
        g_simObjects[slot].speed = 100;
        g_simObjects[slot].heading.b[1] += 0xfc;
    } else {
        g_simObjects[slot].posX = g_mapTargets.targets[objType].mapX;
        g_simObjects[slot].posY = 30 * g_northSouthSign + g_mapTargets.targets[objType].mapY;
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
    g_simObjects[slot].terrainColor = readMapPixelColor(g_mapTargets.targets[objType].mapX, g_mapTargets.targets[objType].mapY);
    if (g_padlockAircraft == -1) {
        g_simObjects[slot].flags.b[1] &= ~(AIRCRAFTF_ESCORT >> 8);
    }
    placeString(objType);
    strcat(strBuf, " - ");
    strcat(strBuf, aircraftTypes[g_simObjects[slot].spec].name);
    strcat(strBuf, " taking off");
    if (slot < g_groundUnitCount - 4) {
        hudMessage(strBuf);
    }
}

// ==== seg000:0x79ee ====
void updateThreatTargeting(void) {
    int16 mode, scan, unusedA, bestIdx;
    uint16 bestDist, impactDist;
    int16 samType, turnBy, unused, unusedJ, groundNum, smokeNum, bear, unusedI, siteY, bestAlt, seekerLocked, quarryPosY;
    char unusedN[6];
    int16 newBearing, locked, flatRange, rocketNo, siteX, quarryPosX;

    (void)unusedN;
    (void)unused;
    (void)unusedA;
    (void)unusedI;
    (void)unusedJ;

    switchIndicatorColor(0, 8);
    switchIndicatorColor(1, 8);
    if (mapEvents[0].ttl != 0) {
        quarryPosX = mapEvents[0].mapX;
        quarryPosY = mapEvents[0].mapY;
    } else {
        quarryPosX = g_playerMapX;
        quarryPosY = g_playerMapY;
    }

    for (rocketNo = 0; rocketNo < 12; rocketNo++) {
        if (g_projectiles[rocketNo].ttl != 0) {
            samType = g_projectiles[rocketNo].specIdx;
            locked = 0;
            newBearing = 0;
            mode = sams[samType].weaponClass;

            if (rocketNo < 8) {
                rocketNo = rocketNo; /* needed to match */

                // BUGFIX: the original leaves out the last argument, so whether the missile is plotted as
                // one pixel or as a 2x2 block depends on what happens to be on the stack.
#ifdef BUGFIX
                plotMapObject(g_projectiles[rocketNo].mapX, g_projectiles[rocketNo].mapY, g_projectiles[rocketNo].targetLock, 0);
#else
                plotMapObject(g_projectiles[rocketNo].mapX, g_projectiles[rocketNo].mapY, g_projectiles[rocketNo].targetLock);
#endif
                bestAlt = g_playerViewAlt;
                locked = samCanAcquireTarget(rocketNo, quarryPosX, quarryPosY, g_playerViewAlt, mode);
                bestDist = g_acqRange;
                newBearing = g_acqAimY;
                scan = 1;
                do {
                    if ((mapEvents[scan].type == DECOY_FLARE && mode <= WCLASS_HEAT_REAR) ||
                        (mapEvents[scan].type == DECOY_CHAFF &&
                         (mode == WCLASS_RADAR_1 || mode == WCLASS_RADAR_2 ||
                          (mode == WCLASS_RADAR_3 &&
                           -(g_difficulty * 12 - 0x40) >
                               abs(abs((int16)(newBearing - g_ourHead) >> 8) - 0x40))))) {
                        seekerLocked = samCanAcquireTarget(rocketNo, mapEvents[scan].mapX,
                                                           mapEvents[scan].mapY, g_playerViewAlt, mode);
                        if (seekerLocked != 0) {
                            newBearing = seekerLocked;
                            locked = 0;
                        }
                    }
                    scan++;
                } while (scan < 4);

                if (bestDist > 0x200) {
                    if (g_projectiles[rocketNo].targetRef > 2 &&
                        !(g_mapTargets.targets[g_projectiles[rocketNo].targetRef].flags & TARGETF_TRACKING))
                        locked = 0;
                    if (g_projectiles[rocketNo].targetRef <= 0 &&
                        !(g_simObjects[-g_projectiles[rocketNo].targetRef].flags.b[0] & AIRCRAFTF_TRACKING))
                        locked = 0;
                }
                if (g_projectiles[rocketNo].speed < (sams[samType].maxSpeed >> 6) && (frameTick & 1))
                    g_projectiles[rocketNo].speed++;
            } else {
                bestDist = 0x7fff;
                if (mode == WCLASS_AIR_TO_AIR) {
                    for (scan = 0; scan < g_groundUnitCount; scan++) {
                        if ((g_simObjects[scan].flags.b[0] & AIRCRAFTF_PRESENT) &&
                            g_simObjects[scan].speed != 0) {
                            seekerLocked = samCanAcquireTarget(rocketNo, g_simObjects[scan].posX,
                                                               g_simObjects[scan].posY,
                                                               g_simObjects[scan].alt, mode);
                            if (g_acqRange < bestDist && seekerLocked != 0) {
                                newBearing = g_acqAimY;
                                bestDist = g_acqRange;
                                bestIdx = scan;
                                bestAlt = g_simObjects[scan].alt;
                                locked = 1;
                                if (bestDist < 0x180) {
                                    g_simObjects[scan].flags.b[0] |= AIRCRAFTF_NEAR_MISS;
                                    scheduleEventCheck(scan + VIEWOBJ_AIRCRAFT, 1);
                                }
                            }
                        }
                    }
                }
                if (g_projectiles[rocketNo].speed < (sams[samType].maxSpeed >> 6) && (frameTick & 1)) {
                    g_projectiles[rocketNo].speed++;
                    newBearing = g_projectiles[rocketNo].heading;
                }
                if (mode == WCLASS_ANTI_RADAR || mode == WCLASS_AIR_TO_GROUND || mode == WCLASS_ANTI_SHIP || mode == WCLASS_GUIDED_BOMB) {
                    if (g_projectiles[rocketNo].targetLock == -1) {
                        for (scan = 0; scan < g_mapTargetCount; scan++) {
                            if ((mode != WCLASS_ANTI_RADAR || g_mapTargets.targets[scan].active != 0) &&
                                (((mode == WCLASS_ANTI_SHIP || mode == WCLASS_AIR_TO_GROUND) && (g_mapTargets.targets[scan].flags & TARGETF_BOAT)) ||
                                 (mode != WCLASS_ANTI_SHIP && !(g_mapTargets.targets[scan].flags & TARGETF_BOAT))) &&
                                (seekerLocked = samCanAcquireTarget(rocketNo, g_mapTargets.targets[scan].mapX,
                                                                    g_mapTargets.targets[scan].mapY, 0, mode),
                                 g_acqRange < bestDist && seekerLocked != 0)) {
                                newBearing = g_acqAimY;
                                bestDist = g_acqRange;
                                bestIdx = scan;
                                bestAlt = 0;
                                locked = 1;
                            }
                        }
                    } else {
                        scan = g_projectiles[rocketNo].targetLock;
                        seekerLocked = samCanAcquireTarget(rocketNo, g_mapTargets.targets[scan].mapX,
                                                           g_mapTargets.targets[scan].mapY, 0, mode);
                        if (seekerLocked != 0) {
                            newBearing = g_acqAimY;
                            bestDist = g_acqRange;
                            bestIdx = scan;
                            bestAlt = 0;
                            locked = 1;
                            if (bestDist < 0xc0)
                                scheduleEventCheck(scan + VIEWOBJ_TARGET, 1);
                        }
                    }
                }
            }

            if (locked != 0 && rocketNo < 8 &&
                abs(g_acqAimY - g_projectiles[rocketNo].heading) < 0x1000 && mapEvents[0].ttl == 0) {
                if (mode <= WCLASS_HEAT_REAR && (frameTick & 2))
                    switchIndicatorColor(1, 0xc);
                if (mode != WCLASS_HEAT_REAR && !(frameTick & 2))
                    switchIndicatorColor(0, 0xe);
                if ((frameTick & 3) == 0 && bestDist < (uint16)(g_projectiles[rocketNo].speed << 5)) {
                    makeSound(SOUND_MISSILE_CLOSE, 1);
                    scheduleEventCheck(rocketNo, 2);
                }
            }

            if (newBearing != 0 && locked != 0) {
                turnBy = newBearing - g_projectiles[rocketNo].heading;
                if (rocketNo < 8)
                    turnBy = clampRange(turnBy, -(g_difficulty + 1) << 8,
                                        (g_difficulty + 1) << 8);
                turnBy = clampRange(turnBy, -(sams[samType].turnRate * 0x80),
                                    sams[samType].turnRate * 0x80);
                g_projectiles[rocketNo].heading += (turnBy << 2) / g_frameRateScaling;
                g_projectiles[rocketNo].bank = turnBy << 1;
                if (rocketNo < 8 && bestDist < 0x400) {
                    newBearing = computeBearing((bestAlt - g_projectiles[rocketNo].alt) >> 4, abs((int16)bestDist));
                } else {
                    newBearing = computeBearing(((bestAlt - g_projectiles[rocketNo].alt) >> 5) +
                                                    (abs((int16)bestDist) > 0x140 ? abs((int16)bestDist) >> 3 : 0),
                                                abs((int16)bestDist));
                }
                bear = newBearing - g_projectiles[rocketNo].pitch;
                bear = clampRange(bear, -(sams[samType].turnRate << 0xb),
                                  sams[samType].turnRate << 9);
                g_projectiles[rocketNo].pitch += (bear << 2) / g_frameRateScaling;
            } else {
                if (g_projectiles[rocketNo].pitch > 0 && mode != WCLASS_FREE_FALL_BOMB)
                    g_projectiles[rocketNo].pitch -=
                        (signOf(g_projectiles[rocketNo].pitch) << 0xc) / g_frameRateScaling;
            }

            if (mode == WCLASS_GUIDED_BOMB && g_projectiles[rocketNo].pitch > -0x800)
                g_projectiles[rocketNo].pitch = -0x800;
            if (mode == WCLASS_FREE_FALL_BOMB || g_projectiles[rocketNo].alt == 1) {
                if ((g_projectiles[rocketNo].pitch -= 0x800 / g_frameRateScaling) <
                    g_projectiles[rocketNo].targetRef)
                    g_projectiles[rocketNo].pitch = g_projectiles[rocketNo].targetRef;
            }

            flatRange = (cosMul(g_projectiles[rocketNo].pitch, g_projectiles[rocketNo].speed) << 3) / g_frameRateScaling;
            if (mode == WCLASS_FREE_FALL_BOMB) {
                flatRange /= 2;
                g_projectiles[rocketNo].alt += sinMul(g_projectiles[rocketNo].pitch,
                                                      (g_projectiles[rocketNo].speed << 7) / g_frameRateScaling);
            } else {
                g_projectiles[rocketNo].alt += sinMul(g_projectiles[rocketNo].pitch,
                                                      (int16)(*(uint8 *)&g_projectiles[rocketNo].speed << 8) / g_frameRateScaling);
            }
            g_projectiles[rocketNo].mapX += sinMul(g_projectiles[rocketNo].heading, flatRange);
            g_projectiles[rocketNo].mapY -= cosMul(g_projectiles[rocketNo].heading, flatRange);
            (g_projectiles + rocketNo)->ttl--;
            if (rocketNo < 8) {
                if (locked == 0)
                    *(uint8 *)&g_projectiles[rocketNo].alt &= 0xfe;
                else
                    *(uint8 *)&g_projectiles[rocketNo].alt |= 1;
            }
            *(char *)&g_posVisibleFlag = 0;
            if ((rocketNo & 3) == (frameTick & 3))
                testWorldPosVisible(g_projectiles[rocketNo].mapX, g_projectiles[rocketNo].mapY, g_projectiles[rocketNo].alt);

            if (g_projectiles[rocketNo].alt < 0 || *(int8 *)&g_posVisibleFlag != 0) {
                g_hitMapX = g_projectiles[rocketNo].mapX;
                g_hitMapY = g_projectiles[rocketNo].mapY;
                g_hitAlt = g_projectiles[rocketNo].alt;
                g_hitEffectTimer = 0xfffd;
                g_savedSamTtl = g_projectiles[rocketNo].ttl;
                (g_projectiles + rocketNo)->ttl = 0;
                strcpy(strBuf,
                       missiles[g_projectiles[rocketNo].weaponIdx].longName);
                if (mode == WCLASS_FREE_FALL_BOMB || mode == WCLASS_RETARDED_BOMB || mode == WCLASS_GUIDED_BOMB) {
                    scheduleTimedEvent(VIEW_COCKPIT, 1);
                    makeSound(SOUND_EXPLOSION, 2);
                    strcat(strBuf, " misses ");
                    impactDist = rangeApprox(g_hitMapX - g_mapTargets.targets[g_loftTargetIdx].mapX,
                                             g_hitMapY - g_mapTargets.targets[g_loftTargetIdx].mapY);
                    if (impactDist < (uint16)(0x100 / (g_difficulty + 1))) {
                        destroyGroundTarget(g_loftTargetIdx);
                        strcat(strBuf, " destroyed by ");
                        strcat(strBuf,
                               missiles[g_projectiles[rocketNo].weaponIdx].longName);
                        g_hitEffectTimer = 8;
                        g_hitAlt = 0;
                    } else {
                        groundNum = findWaypointEntry(g_hitMapX, g_hitMapY);
                        if (groundNum == -1 || (g_mapTargets.targets[groundNum].flags & TARGETF_DESTROYED))
                            goto msg_done;
                        siteX = (int16)(g_nearestTileObj->x >> 5);
                        siteY = -((int16)(g_nearestTileObj->y >> 5) - 0x8000);
                        impactDist = rangeApprox(g_hitMapX - siteX, g_hitMapY - siteY);
                        if (impactDist >= (uint16)(0x180 / (g_difficulty + 2)))
                            goto msg_done;
                        destroyGroundTarget(groundNum);
                        strcat(strBuf, " destroyed by ");
                        strcat(strBuf,
                               missiles[g_projectiles[rocketNo].weaponIdx].longName);
                        g_hitEffectTimer = 8;
                        g_hitAlt = 0;
                    }
                msg_done:
                    hudMessage(strBuf);
                } else if (rocketNo >= 8 && g_projectiles[rocketNo].ttl > g_frameRateScaling * 2) {
                    strcat(strBuf, " ground impact");
                    hudMessage(strBuf);
                }
            }

            if ((uint16)((abs(bestAlt - g_projectiles[rocketNo].alt) >> 5) + bestDist) <
                    (uint16)((g_projectiles[rocketNo].speed << 4) / g_frameRateScaling) &&
                locked != 0) {
                g_hitMapX = g_projectiles[rocketNo].mapX;
                rocketNo = rocketNo; /* needed to match */
                g_hitMapY = g_projectiles[rocketNo].mapY;
                g_hitAlt = g_projectiles[rocketNo].alt;
                g_hitEffectTimer = 8;
                if (g_projectiles[rocketNo].ttl != 0)
                    g_savedSamTtl = g_projectiles[rocketNo].ttl;
                g_projectiles[rocketNo].ttl = 0;
                if (rocketNo < 8) {
                    if (mapEvents[0].ttl == 0) {
                        strcpy(strBuf, "Hit by ");
                        strcat(strBuf, sams[samType].name);
                        hudMessage(strBuf);
                        bombTarget();
                        smokeNum = (frameTick >> 1) & 7;
                        g_particles[smokeNum].posX = g_hitMapX;
                        g_particles[smokeNum].posY = g_hitMapY;
                        g_particles[smokeNum].alt = g_hitAlt;
                        if (!(g_playerPlaneFlags & PLAYERF_TRAINING))
                            appendMapEvent(5, samType);
                    }
                } else {
                    if (mode == WCLASS_AIR_TO_AIR) {
                        destroyAircraft(bestIdx);
                        smokeNum = (frameTick >> 1) & 7;
                        g_particles[smokeNum].posX = g_hitMapX =
                            g_simObjects[bestIdx].posX;
                        g_particles[smokeNum].posY = g_hitMapY =
                            g_simObjects[bestIdx].posY;
                        bestIdx = bestIdx;   /* needed to match */
                        smokeNum = smokeNum; /* needed to match */
                        g_particles[smokeNum].alt = g_hitAlt =
                            g_simObjects[bestIdx].alt;
                    } else {
                        if (missileTargetCompat(g_projectiles[rocketNo].weaponIdx, bestIdx) >
                                randomRange(4) ||
                            (uint16)(g_frameRateScaling * 10) <= g_savedSamTtl) {
                            destroyGroundTarget(bestIdx);
                        } else {
                            strcpy(strBuf, "Ineffective");
                        }
                        g_projectiles[rocketNo].ttl = 0;
                        g_threatActiveTimer = g_threatTimerInit;
                        g_threatRefX = g_hitMapX;
                        g_threatRefY = g_hitMapY;
                        g_threatRefZ = 3000;
                    }
                    strcat(strBuf, " hit by ");
                    strcat(strBuf, sams[samType].name);
                    hudMessage(strBuf);
                }
            }

            if (rocketNo < 8 && g_projectiles[rocketNo].ttl != 0) {
                g_projectiles[rocketNo].targetLock =
                    readMapPixelColor(g_projectiles[rocketNo].mapX, g_projectiles[rocketNo].mapY);
                if (frameTick & 1)
                // BUGFIX: the last argument is missing here too, see above.
#ifdef BUGFIX
                    plotMapObject(g_projectiles[rocketNo].mapX, g_projectiles[rocketNo].mapY, 0xe, 0);
#else
                    plotMapObject(g_projectiles[rocketNo].mapX, g_projectiles[rocketNo].mapY, 0xe);
#endif
            }
        }
    }
}

// ==== seg000:0x85be ====
int16 samCanAcquireTarget(int16 slot, int16 targetX, int16 targetY, int16 targetAlt, int16 mode) {
    int16 bearDiff, targetDist, dx, dy;
    dx = targetX - g_projectiles[slot].mapX;
    dy = targetY - g_projectiles[slot].mapY;
    targetDist = rangeApprox(dx, dy);
    g_acqAimY = computeBearing(dx, -dy);
    if (g_projectiles[slot].speed * 24 / g_frameRateScaling > targetDist) {
        g_acqRange = targetDist;
        return 1;
    }
    bearDiff = abs((int16)(g_acqAimY - g_projectiles[slot].heading));
    if (bearDiff > 0x1000 && mode != WCLASS_RADAR_3) {
        if (bearDiff > 0x6000 && slot < 8) {
            if ((g_projectiles[slot].speed << 4) / g_frameRateScaling < targetDist) {
                g_projectiles[slot].ttl = clampRange(g_projectiles[slot].ttl, 0, g_frameRateScaling << 4);
            }
        }
        return 0;
    }
    if (mode == WCLASS_HEAT_REAR) {
        if (abs((int16)(g_projectiles[slot].heading - g_ourHead)) > 0x2000) {
            return 0;
        }
    }
    if (mode == WCLASS_HEAT_REAR) {
        g_acqRange = targetDist;
        return 1;
    }
    bearDiff = abs((int16)(g_projectiles[slot].heading - g_ourHead));
    if (abs(bearDiff - 0x4000) >= 0x2000 - g_difficulty * 2048) {
        g_acqRange = targetDist;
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
    int16 missionSlot, eventType, symbol;
    placeString(targetIdx);
    eventType = 1;
    if ((g_mapTargets.targets[targetIdx].flags & TARGETF_DESTROYED) == 0) {
        if (g_mapTargets.targets[targetIdx].flags & 0x1000) {
            g_enemyGroundRemaining--;
        }

        g_nearestTileObj = findNearestTileObject(
            (int32)g_mapTargets.targets[targetIdx].mapX << 5,
            (0x8000L - (int32)g_mapTargets.targets[targetIdx].mapY) << 5);

        if (targetIdx != 0) {
            if (g_mapTargets.targets[targetIdx].active == 0) {
                eventType = 12;
            }
            *((uint8 *)&g_mapTargets.targets[targetIdx].flags) |= TARGETF_DESTROYED;
            g_mapTargets.targets[targetIdx].active = 0;
            for (missionSlot = 0; missionSlot < 2; missionSlot++) {
                if (g_targetSlots[missionSlot].targetIndex == targetIdx) {
                    markTargetReached(missionSlot);
                    eventType |= (missionSlot != 0 ? 0x40 : 0x80);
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
            g_mapTargets.targets[targetIdx].nameIndex = symbol;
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
    int16 spec, n, newIdx, weaponIdx;
    if (abs((int16)g_ourRoll) > 0x3000) return;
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
        setDrawColor(0);
        n = ammoNumX[missileSpecIndex];
        fillRectBoth(n - 1, 190, n + 2, 194);
        drawNumber(missleSpec[missileSpecIndex].ammo, n, 190, 0x0c);
        strcpy(strBuf, missiles[weaponIdx].longName);
        strcat(strBuf, ":");
        strcat(strBuf, itoa(missleSpec[missileSpecIndex].ammo, g_itoaScratch, 10));
        setTimedMessage(strBuf);
    }

    newIdx = -1;
    n = 8;
    do {
        if (g_projectiles[n].ttl == 0) {
            newIdx = n;
        }
        n++;
    } while (n < 12);

    if (newIdx == -1) goto check_end;

    g_projectiles[newIdx].mapX = g_playerMapX;
    g_projectiles[newIdx].mapY = g_playerMapY;
    g_projectiles[newIdx].alt = g_playerViewAlt - 20;
    g_projectiles[newIdx].speed = (uint16)g_velocity >> 11;
    newIdx = newIdx; /* needed to match */
    g_projectiles[newIdx].heading = g_ourHead;
    g_projectiles[newIdx].pitch = g_ourPitch;
    g_projectiles[newIdx].bank = g_ourRoll;

    g_projectiles[newIdx].ttl = (int16)(((int32)sams[spec].lockRange << (6 - (sams[spec].weaponClass == WCLASS_AIR_TO_GROUND ? 3 : 2))) * (int32)g_frameRateScaling / (int32)((sams[spec].maxSpeed >> 6) + 1)) + 6;

    newIdx = newIdx; /* needed to match */
    if (g_projectiles[newIdx].ttl <= 6) {
        g_projectiles[newIdx].ttl = 999;
    }

    g_projectiles[newIdx].specIdx = spec;
    g_projectiles[newIdx].weaponIdx = weaponIdx;
    g_projectiles[newIdx].targetLock = -1;

    if (spec != SAM_IDX_FFBOMB) {
        g_projectiles[newIdx].pitch -= 0x1000;
    } else {
        g_projectiles[newIdx].targetRef = computeLoftAngle() - 0x400;
        g_loftTargetIdx = g_groundTargetLock;
    }

    if (g_groundTargetLock >= 0 && sams[spec].weaponClass == WCLASS_AIR_TO_GROUND) {
        g_projectiles[newIdx].targetLock = g_groundTargetLock;
    }

    if (g_groundTargetLock >= 0 && sams[spec].weaponClass == WCLASS_ANTI_SHIP && (g_mapTargets.targets[g_groundTargetLock].flags & TARGETF_BOAT)) {
        g_projectiles[newIdx].targetLock = g_groundTargetLock;
    }

    if (spec == SAM_IDX_RTBOMB) {
        g_projectiles[newIdx].pitch = (int16)0xc000;
        g_projectiles[newIdx].speed = 1;
    }

    g_lastMissileSlot = newIdx;
    strcpy(strBuf, missiles[weaponIdx].longName);
    strcat(strBuf, " fired");
    hudMessage(strBuf);

    makeSound(sams[spec].lockRange != 0 ? SOUND_MISSILE_FIRED : SOUND_BOMB_RELEASED, 2);

    scheduleEventCheck(newIdx, 1);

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
