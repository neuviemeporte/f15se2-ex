// seg000 non-debug code (/Gs, no /Zi)
// Functions whose block scheduling only matches when compiled without /Zi.
#include "egcombat.h"
#include "egdata.h"
#include "egframe.h"
#include "egkeys.h"
#include "egmath.h"
#include "egtacmap.h"
#include "egthreat.h"
#include "egtypes.h"
#include "egui.h"
#include "offsets.h"
#include "pointers.h"
#include "log.h"
#include "slot.h"
#include "const.h"
#include "comm.h"

#include <dos.h>
#include <conio.h>
#include <bios.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Private helpers for this translation unit. */
void fireGroundThreat(int16 targetIdx);

// ==== seg000:0x6172 ====
void updateThreatSites() {
    int16 arcRange, siteIdx, unusedL;
    char unused[4];
    int16 unusedJ;

    (void)unusedL;
    (void)unused;
    (void)unusedJ;

    if ((g_scopeSweepTimer == 0 || g_prevScopeRange != g_threatScopeRange) && g_hudVisible != 0) {
        if (g_scopeSweepTimer == 0 && g_mapMode == MAPMODE_MAP) {
            restoreScopePanel();
            g_scopeArcStart = 0;
            g_scopeArcEnd = 0x100;
        }
    }

    for (siteIdx = 0; siteIdx < g_targetEntityCount; siteIdx++) {
        if (g_mapTargets.targets[siteIdx].active != 0 &&
            !(g_mapTargets.targets[siteIdx].flags & TARGETF_DESTROYED) &&
            ((siteIdx * (frameTick >> 10) * 7 & 7) <= 7 ||
             g_mapTargets.targets[siteIdx].alertLevel != 0 ||
             (g_mapTargets.targets[siteIdx].flags & TARGETF_NEUTRAL) != 0)) {
            g_mapTargets.targets[siteIdx].threatTimer -= 1;
            if (g_mapTargets.targets[siteIdx].threatTimer <= 0) {
                g_mapTargets.targets[siteIdx].threatTimer =
                    ((int16)(char)g_frameRateScaling << 8) /
                        ((g_mapTargets.targets[siteIdx].alertLevel >> 3) + 0x20) +
                    siteIdx / 2;
            }
            if (g_mapTargets.targets[siteIdx].threatTimer == 4 && g_scopeSweepTimer < 0) {
                fireGroundThreat(siteIdx);
                g_mapTargets.targets[siteIdx].flags |= 0x02;
            }
        } else {
            g_mapTargets.targets[siteIdx].flags &= ~0x02;
        }
    }

    if (commData->gfxModeNum == 0) {
        g_scopeArcColor = 0;
    }

    if (g_mapMode == MAPMODE_MAP && g_scopeSweepTimer > 0 && g_hudVisible != 0 && g_scopeArcRange > 1) {
        if (g_detailLevel != DETAIL_LOW && commData->gfxModeNum != 0) {
            captureScopePanel();
            arcRange = (int16)((int32)clampRange(g_frameRateScaling - g_scopeSweepTimer, 1, g_frameRateScaling) * (int32)g_scopeArcRange / (int32)g_frameRateScaling) << 6;
        } else {
            arcRange = g_scopeArcRange << 6;
            g_scopeArcRange = 0;
        }
        if (g_threatLabelTarget >= 0) {
            drawMapRangeArc(g_mapTargets.targets[g_threatLabelTarget].mapX,
                            g_mapTargets.targets[g_threatLabelTarget].mapY,
                            arcRange, g_scopeArcColor, g_threatRadarFlag,
                            g_scopeArcStart, g_scopeArcEnd);
        }
    }

    g_scopeSweepTimer--;
}

void fireGroundThreat(int16 targetIdx) {
    int16 sectorHeading[11];
    uint16 siteRange[4];
    int16 clampedRange, threatType;
    char unusedG[4];
    int16 score, missileIdx;

    (void)unusedG;

    threatType = g_mapTargets.targets[targetIdx].active;
    score = computeThreatRangeBearing(g_mapTargets.targets[targetIdx].mapX, g_mapTargets.targets[targetIdx].mapY, 0, threatType, sectorHeading, (int16 *)siteRange);
    g_threatToneLevel = 0;
    if (score > 0) {
        clampedRange = score;
        if (clampedRange > 99) {
            clampedRange = 99;
        }
        g_threatToneLevel = 4;
        if (score + g_threatScopeRange > 50) {
            g_threatToneLevel = 12;
        }
        if (score + g_threatScopeRange > 100) {
            g_threatToneLevel = 14;
        }
        g_scopeArcRange = score;
        g_scopeSweepTimer = g_frameRateScaling;
        g_threatLabelTarget = targetIdx;
        g_threatRadarFlag = g_threatTypes[threatType].flags & 1;
        if (g_mapTargets.targets[targetIdx].alertLevel != 0) {
            g_scopeArcStart = (sectorHeading[0] >> 8) - 0x20;
            g_scopeArcEnd = (sectorHeading[0] >> 8) + 0x20;
        }
        g_scopeArcColor = g_threatToneLevel;
        if (!(*(uint8 *)&g_mapTargets.targets[targetIdx].flags & 4)) {
            *(uint8 *)&g_mapTargets.targets[targetIdx].flags |= 4;
        }
    }
    if (score > siteRange[0]) {
        g_mapTargets.targets[targetIdx].alertLevel += (g_difficultyTier + g_difficulty) * 32 + 32;
        if (g_mapTargets.targets[targetIdx].alertLevel > 255) {
            g_mapTargets.targets[targetIdx].alertLevel = 255;
        }
        if (!(g_mapTargets.targets[targetIdx].flags & TARGETF_NEUTRAL) && mapEvents[0].ttl == 0 &&
            g_mapTargets.targets[targetIdx].alertLevel > 0x7f) {
            updateThreatAlert();
        }
        if (g_enemyThreatCount <= g_difficulty) {
            if (g_mapTargets.targets[targetIdx].alertLevel > 0xc0) {
                if (threatType != 21) {
                    if (g_nearestThreatRange > 0x500) {
                        if ((uint16) - (g_difficulty * 3 - 20) < siteRange[0]) {
                            g_enemyAlertFlag++;
                            if (g_mapTargets.targets[targetIdx].alertLevel >= 250) {
                                missileIdx = (g_difficulty != 0) ? targetIdx % g_difficulty : 0;
                                if (g_projectiles[missileIdx].ttl == 0) {
                                    if (sams[threatType].lockRange > (uint16)siteRange[0]) {
                                        threatType = threatType; /* needed to match */
                                        g_projectiles[missileIdx].mapX = g_mapTargets.targets[targetIdx].mapX + 8;
                                        missileIdx = missileIdx; /* needed to match */
                                        targetIdx = targetIdx;   /* needed to match */
                                        g_projectiles[missileIdx].mapY = g_mapTargets.targets[targetIdx].mapY;
                                        g_projectiles[missileIdx].alt = 0;
                                        g_projectiles[missileIdx].speed = 1;
                                        g_projectiles[missileIdx].heading = sectorHeading[0];
                                        g_projectiles[missileIdx].pitch = 0x4000;
                                        g_projectiles[missileIdx].ttl = (int16)((((int32)sams[threatType].lockRange << 3) * (int32)g_frameRateScaling) / (int32)(sams[threatType].maxSpeed >> 6));
                                        g_projectiles[missileIdx].specIdx = threatType;
                                        g_projectiles[missileIdx].targetRef = targetIdx;

                                        placeString(targetIdx);
                                        strcat(strBuf, " firing ");
                                        strcat(strBuf, (char *)&sams[threatType]);
                                        hudMessage(strBuf);
                                        makeSound(SOUND_ENEMY_LAUNCH, 2);
                                        scheduleEventCheck(targetIdx + VIEWOBJ_TARGET, 2);
                                        commData->restartFlag++;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        *(uint8 *)&g_mapTargets.targets[targetIdx].flags |= TARGETF_TRACKING;
    } else {
        *(uint8 *)&g_mapTargets.targets[targetIdx].flags &= ~TARGETF_TRACKING;
        g_mapTargets.targets[targetIdx].alertLevel -= 0x10;
        if (g_mapTargets.targets[targetIdx].alertLevel < 0) {
            g_mapTargets.targets[targetIdx].alertLevel = 0;
        }
    }
}

// ==== seg000:0x660e ====
int16 computeThreatRangeBearing(int16 threatX, int16 threatY, int16 threatAlt, int16 threatType, int16 *outBearing, int16 *outRange) {
    int16 threatBearing, deltaX, mapDist, deltaY;
    uint16 score;
    char unusedL[4];

    (void)unusedL;

    if (threatType == 0 || threatType == -1) {
        return 0;
    }
    deltaX = g_playerMapX - threatX;
    deltaY = g_playerMapY - threatY;
    mapDist = (uint16)rangeApprox(deltaX, deltaY) >> 6;
    threatBearing = computeBearing(deltaX, -deltaY);
    score = (score = (g_threatTypes[threatType].dangerTier + g_difficulty * 2 + 3) * g_threatTypes[threatType].lethality / 16) * (((uint16)g_playerViewAlt >> 6) + 0x40) >> 7;
    *outBearing = threatBearing;
    *outRange = mapDist;
    return score;
}

// ==== seg000:0x66be ====
void updateThreatAlert(void) {
    int16 siteIdx;
    g_threatActiveTimer = g_threatTimerInit;
    if (mapEvents[0].ttl != 0) {
        g_threatRefX = mapEvents[0].mapX;
        g_threatRefY = mapEvents[0].mapY;
    } else {
        g_threatRefX = g_playerMapX;
        g_threatRefY = g_playerMapY;
    }
    g_threatRefZ = g_playerViewAlt;
    g_threatRefHead = g_ourHead;
    g_unusedEventHist0 = 0xFF;
    for (siteIdx = 0; siteIdx < g_mapTargetScanCount; siteIdx++) {
        if (g_mapTargets.targets[siteIdx].active != 0) {
            g_mapTargets.targets[siteIdx].alertLevel = clampRange(g_mapTargets.targets[siteIdx].alertLevel, ((g_difficulty + g_difficultyTier) << 4) - 16, 0xFF);
        }
    }
}

// ==== seg000:0x6742 ====
int16 computeThreatScore(void) {
    int16 siteIdx, threatType, score;
    score = 0;
    for (siteIdx = 0; siteIdx < g_targetEntityCount; siteIdx++) {
        threatType = g_mapTargets.targets[siteIdx].active;
        if (threatType != 0) {
            score += g_threatTypes[threatType].lethality * g_threatTypes[threatType].dangerTier * (g_difficulty + 2) / 64;
        }
    }
    score /= 100;
    return score;
}

// ==== seg000:0x67b4 ====
void updateObjects(void) {
    int16 goalHeading, newPitch, relSector, viewBearing, skillTier, baseBearing, targetRange;
    char unused[4];
    int16 ledDir, noseDir, siteNum, tgtIdx, fireTime, planeIdx, flownLen, mode, wantedCmd, leastScore, tgtX, routeX, tiltDelta, trackSlot, horizStep, vel, tgtY, routeY, smokeNum, tgtZ, fuelRadius;

    (void)unused;

    if ((frameTick & 1) == 0 && g_smokeSourceIdx == -1) {
        g_particles[(frameTick >> 1) & 7].posX = 0;
    }

    bulletTracks[((frameTick >> 2) & 3) + g_bulletTrackCount].posX = 0;

    g_enemyThreatCount = g_activeThreatCount;
    g_activeThreatCount = 0;
    for (planeIdx = 0; planeIdx < g_groundUnitCount; planeIdx++) {
        if (g_simObjects[planeIdx].flags.b[0] & AIRCRAFTF_IN_USE) {
            g_threatSpec = g_simObjects[planeIdx].spec;
            if ((g_simObjects[planeIdx].flags.b[0] & AIRCRAFTF_PRESENT) && g_simObjects[planeIdx].speed != 0) {
                mode = 0;
                if (!(g_simObjects[planeIdx].flags.b[0] & AIRCRAFTF_RETURNING)) {
                    if (g_threatActiveTimer != 0 && (!((g_simObjects[planeIdx].flags.w) & (AIRCRAFTF_AWACS | AIRCRAFTF_ESCORT)) || g_threatActiveTimer > g_threatDisplayTtl)) {
                        tgtX = g_threatRefX;
                        tgtY = g_threatRefY;
                        tgtZ = g_threatRefZ;
                        mode = 1;
                        if (mapEvents[0].ttl != 0) goto padlock_target;
                        goto got_target;
                    }

                    mode = 3;
                    if ((g_simObjects[planeIdx].flags.w) & AIRCRAFTF_ESCORT) {
                        if (g_padlockAircraft != -1) {
                            tgtX = sinMul((planeIdx & 7) * 0x800 + g_simObjects[g_padlockAircraft].heading.w - 0x1800,
                                          g_simObjects[g_padlockAircraft].speed) +
                                   g_simObjects[g_padlockAircraft].posX;

                            tgtY = g_simObjects[g_padlockAircraft].posY -
                                   cosMul((planeIdx & 7) * 0x800 + g_simObjects[g_padlockAircraft].heading.w - 0x1800,
                                          g_simObjects[g_padlockAircraft].speed);

                            tgtZ = g_simObjects[g_padlockAircraft].alt + (planeIdx & 7) * 0x40;
                            goto set_target_alt;
                        }
                    }

                    if (((uint8)planeIdx * 8 + (uint8)g_missionTick) & 0xbf) goto after_retarget;
                    if (!(g_simObjects[planeIdx].flags.b[0] & AIRCRAFTF_AWACS)) {
                        leastScore = 0x7fff;
                        viewBearing = computeBearing(g_playerMapX - g_simObjects[planeIdx].posX,
                                                     g_simObjects[planeIdx].posY - g_playerMapY);
                        for (siteNum = 0; siteNum < 8; siteNum++) {
                            tgtIdx = randomRange(g_mapTargetCount) + 1;
                            if (!(g_mapTargets.targets[tgtIdx].flags & TARGETF_FRIENDLY)) {
                                baseBearing = computeBearing(g_mapTargets.targets[tgtIdx].mapX - g_simObjects[planeIdx].posX,
                                                             g_simObjects[planeIdx].posY - g_mapTargets.targets[tgtIdx].mapY);
                                if (abs(viewBearing - baseBearing) < leastScore) {
                                    leastScore = abs(viewBearing - baseBearing);
                                    g_simObjects[planeIdx].objType = tgtIdx;
                                    if (-(g_difficulty * 0x1000 - 0x4000) > leastScore) break;
                                }
                            }
                        }
                        if ((uint16)rangeApprox(g_playerMapX - g_simObjects[planeIdx].posX,
                                                g_playerMapY - g_simObjects[planeIdx].posY) >>
                                6 > 350 &&
                            planeIdx != 0) {
                            (g_simObjects[planeIdx].flags.w) &= AIRCRAFTF_PERSISTENT;
                            g_simObjects[planeIdx].timer = 0;
                        }
                    }

                after_retarget:
                    tgtIdx = g_simObjects[planeIdx].objType;
                    tgtX = g_mapTargets.targets[tgtIdx].mapX;
                    tgtY = g_mapTargets.targets[tgtIdx].mapY;
                    tgtZ = clampRange(g_playerViewAlt + 1000, 5000, 20000);
                set_target_alt:
                    tgtZ = tgtZ; /* needed to match */
                    goto got_target;
                padlock_target:
                    tgtX = mapEvents[0].mapX;
                    tgtY = mapEvents[0].mapY;
                    tgtZ = clampRange(g_playerViewAlt, 1000, 30000);
                    goto got_target;
                }

                tgtX = g_mapTargets.targets[g_simObjects[planeIdx].objType].mapX;
                if ((g_simObjects[planeIdx].flags.w) & AIRCRAFTF_APPROACH) {
                    tgtZ = g_simObjects[planeIdx].posX - tgtX;
                    tgtY = g_mapTargets.targets[g_simObjects[planeIdx].objType].mapY;
                    tgtX = tgtX - tgtZ * 2;
                    tgtZ = ((g_mapTargets.targets[g_simObjects[planeIdx].objType].flags + abs(tgtZ)) & TARGETF_CARRIER)
                               ? 140
                               : 12;
                } else {
                    tgtY = g_mapTargets.targets[g_simObjects[planeIdx].objType].mapY + g_northSouthSign * 0x500;
                    tgtZ = rangeApprox(g_simObjects[planeIdx].posX - tgtX,
                                       g_simObjects[planeIdx].posY - tgtY) +
                           2000;
                }
                mode = 2;

            got_target:
                if (mode == 3 && (g_simObjects[planeIdx].flags.b[0] & AIRCRAFTF_TRACKING)) {
                    tgtX = g_playerMapX;
                    tgtY = g_playerMapY;
                    tgtZ = g_simObjects[planeIdx].alt;
                }
                routeX = tgtX - g_simObjects[planeIdx].posX;
                routeY = tgtY - g_simObjects[planeIdx].posY;
                goalHeading = computeBearing(routeX, -routeY);
                targetRange = rangeApprox(routeX, routeY);
                newPitch = computeBearing((tgtZ - g_simObjects[planeIdx].alt) >> 5, targetRange);
                newPitch = clampRange(newPitch, -0x2000, 0x1000);
                if (mode == 1 && (uint16)targetRange < 0x600) {
                    g_activeThreatCount++;
                    if ((uint16)targetRange >= 0x400) goto after_missile_table;
                    if (frameTick & 3) goto after_missile_table;
                    if (abs(g_simObjects[planeIdx].heading.w - goalHeading) >= 0x800) goto after_missile_table;
                    if (abs(g_simObjects[planeIdx].pitch - newPitch) >= 0x800) goto after_missile_table;

                    trackSlot = ((frameTick >> 2) & 3) + g_bulletTrackCount;
                    vel = 312 / g_frameRateScaling;
                    bulletTracks[trackSlot].velZ = sinMul(-g_simObjects[planeIdx].pitch, vel) << 5;
                    vel = cosMul(g_simObjects[planeIdx].pitch, vel);
                    bulletTracks[trackSlot].velX = sinMul(g_simObjects[planeIdx].heading.w, vel);
                    bulletTracks[trackSlot].velY = -cosMul(g_simObjects[planeIdx].heading.w, vel);
                    bulletTracks[trackSlot].posX = g_simObjects[planeIdx].posX;
                    bulletTracks[trackSlot].posY = g_simObjects[planeIdx].posY;
                    bulletTracks[trackSlot].alt = g_simObjects[planeIdx].alt;

                after_missile_table:
                    skillTier = clampRange((planeIdx & 3) + g_difficulty, 0, 2);
                    if (planeIdx == 0) skillTier = 1;
                    ledDir = g_simObjects[planeIdx].heading.w;
                    if (abs(g_simObjects[planeIdx].bank.w) < 0x4000) {
                        ledDir += g_simObjects[planeIdx].bank.w >> 2;
                    }
                    relSector = (int16)(goalHeading - ledDir) >> 13 & 7;
                    ledDir = g_ourHead;
                    if (abs(g_ourRoll) < 0x4000) {
                        ledDir += (int16)g_ourRoll >> 1;
                    }
                    noseDir = (((g_simObjects[planeIdx].heading.w - ledDir) >> 13) + 4) & 7;
                    {
                        register int16 maneuver;
                        maneuver = g_maneuverTable[skillTier][relSector][noseDir];
                        wantedCmd = (maneuver & 0xf) << 12;
                        if (maneuver == 0x100) {
                            newPitch = 0x6000;
                            wantedCmd = ((frameTick >> 8) & 8) * 0x1000 - 0x4000;
                        }
                    }
                    if (g_maneuverTable[skillTier][relSector][noseDir] == 0x200) {
                        newPitch = (int16)0xa000;
                        wantedCmd = (((frameTick >> 8) & 8) - 4) * -0x1000;
                    }
                    if (newPitch == (int16)0xa000) {
                        if (-((g_simObjects[planeIdx].pitch >> 3) - 3000) > g_simObjects[planeIdx].alt) {
                            newPitch = g_simObjects[planeIdx].pitch + 0x1000;
                        }
                    }
                    if (abs(g_simObjects[planeIdx].bank.w) > 0x4000) {
                        newPitch = wantedCmd = 0;
                    }
                    goto after_accel;
                }

                wantedCmd = clampRange(goalHeading - g_simObjects[planeIdx].heading.w, -0x3000, 0x3000) << 1;
                if (mode == 1 && g_difficulty + 1 <= g_enemyThreatCount) {
                    wantedCmd = 0x3000;
                }

            after_accel:
                if (mode == 1 && (g_mapTargets.targets[g_closestThreatIndex].flags & TARGETF_FRIENDLY) && g_nearestThreatRange < 0x780) {
                    wantedCmd = 0x3000;
                }

                wantedCmd = clampRange(wantedCmd, -aircraftTypes[g_threatSpec].maneuverability * 0x1000,
                                       aircraftTypes[g_threatSpec].maneuverability * 0x1000);
                wantedCmd = clampRange(wantedCmd - g_simObjects[planeIdx].bank.w,
                                       -aircraftTypes[g_threatSpec].maneuverability * 256,
                                       aircraftTypes[g_threatSpec].maneuverability * 256);

                if ((g_simObjects[planeIdx].flags.w) & AIRCRAFTF_TAKEOFF) {
                    if (g_simObjects[planeIdx].speed < 150) {
                        g_simObjects[planeIdx].pitch = 0;
                    } else {
                        g_simObjects[planeIdx].pitch += 0x100;
                    }
                    wantedCmd = 0;
                    if (g_simObjects[planeIdx].speed < aircraftTypes[g_threatSpec].maxSpeed) {
                        g_simObjects[planeIdx].speed += 60 / g_frameRateScaling;
                    } else if (g_simObjects[planeIdx].alt > 300) {
                        g_simObjects[planeIdx].flags.b[1] &= ~(AIRCRAFTF_TAKEOFF >> 8);
                    }
                }

                if (g_simObjects[planeIdx].flags.b[0] & (AIRCRAFTF_NEAR_MISS | AIRCRAFTF_SHOT_DOWN)) {
                    wantedCmd = 0x400;
                }

                if (((uint8)planeIdx & 3) == (frameTick & 3)) {
                    testWorldPosVisible(g_simObjects[planeIdx].posX,
                                        g_simObjects[planeIdx].posY,
                                        g_simObjects[planeIdx].alt);
                    if (*(int8 *)&g_posVisibleFlag != 0) {
                        g_simObjects[planeIdx].flags.b[1] |= AIRCRAFTF_PULL_UP >> 8;
                    } else {
                        g_simObjects[planeIdx].flags.b[1] &= ~(AIRCRAFTF_PULL_UP >> 8);
                    }
                }

                if ((g_simObjects[planeIdx].flags.w) & AIRCRAFTF_PULL_UP) {
                    newPitch = 0x3000;
                }

                if (g_missionTick < 10) {
                    wantedCmd >>= 2;
                }

                {
                    register int16 u = planeIdx * (int16)sizeof(struct SimObject);
                    g_simObjects[planeIdx].bank.w += (wantedCmd * (g_difficulty + 2)) / g_frameRateScaling;
                    g_simObjects[planeIdx].heading.w += (g_simObjects[planeIdx].bank.w >> 3) / g_frameRateScaling;

                    tiltDelta = newPitch - g_simObjects[planeIdx].pitch;
                    if (!(g_simObjects[planeIdx].flags.b[0] & AIRCRAFTF_SHOT_DOWN)) goto no_smoke;
                    tiltDelta = -0x200;
                    if (frameTick & 3) goto no_smoke;
                    smokeNum = (frameTick >> 1) & 7;
                    g_particles[smokeNum].posX = *(int16 *)((char *)g_simObjects + u + 2);
                }
                {
                    register int16 t = smokeNum * (int16)sizeof(struct Particle);
                    register int16 v = planeIdx * (int16)sizeof(struct SimObject);
                    /* g_particles[smokeNum] via register offset t: idiomatic g_particles[smokeNum].posX
                       recomputes the offset and shifts register allocation (verify mismatch). */
                    *(int16 *)((char *)g_particles + t + 2) = *(int16 *)((char *)g_simObjects + v + 4);
                    *(int16 *)((char *)g_particles + t + 4) = *(int16 *)((char *)g_simObjects + v + 6);
                    *(int16 *)((char *)g_particles + t + 6) = randomRange(32) << 11;
                    g_smokeParticleSlot = smokeNum;
                }
            no_smoke:

                if (g_simObjects[planeIdx].pitch < 0 &&
                    -(sinMul(g_simObjects[planeIdx].pitch, 2000) - 200) > g_simObjects[planeIdx].alt &&
                    ((g_simObjects[planeIdx].flags.w) & (AIRCRAFTF_SHOT_DOWN | AIRCRAFTF_APPROACH)) == 0) {
                    tiltDelta = 0x400;
                }

                tiltDelta = clampRange(tiltDelta, -0x400, 0x400);
                g_simObjects[planeIdx].pitch += (tiltDelta << 2) / g_frameRateScaling;
                if (abs(g_simObjects[planeIdx].pitch) > 0x4000) {
                    g_simObjects[planeIdx].heading.b[1] += (char)0x80;
                    g_simObjects[planeIdx].bank.b[1] += (char)0x80;
                    g_simObjects[planeIdx].pitch = (int16)0x8000 - g_simObjects[planeIdx].pitch;
                }

                g_simObjects[planeIdx].flags.b[0] &= ~AIRCRAFTF_NEAR_MISS;

                flownLen = (int16)((uint32)(uint16)(-(g_simObjects[planeIdx].pitch / 2 + (int16)0x8000)) * (int32)g_simObjects[planeIdx].speed >> 14);
                flownLen -= abs(sinMul(g_simObjects[planeIdx].bank.w, flownLen)) >> 1;
                flownLen = flownLen * 4 / g_frameRateScaling;
                flownLen >>= 2;

                horizStep = cosMul(g_simObjects[planeIdx].pitch, flownLen);

                g_simObjects[planeIdx].worldX += (int32)sinMul(g_simObjects[planeIdx].heading.w, horizStep);
                g_simObjects[planeIdx].worldY -= (int32)cosMul(g_simObjects[planeIdx].heading.w, horizStep);

                g_simObjects[planeIdx].alt += sinMul(g_simObjects[planeIdx].pitch, flownLen);

                g_simObjects[planeIdx].posX = (int16)(g_simObjects[planeIdx].worldX >> 5);
                g_simObjects[planeIdx].posY = (int16)(g_simObjects[planeIdx].worldY >> 5);

                if (g_simObjects[planeIdx].alt <= 30000) goto alt_ok;
                g_simObjects[planeIdx].pitch = 0;
            alt_ok:

                if (g_simObjects[planeIdx].alt < 0) {
                    (g_simObjects[planeIdx].flags.w) &= (planeIdx != 0) ? 0x1c1 : 0;
                    g_hitMapX = g_simObjects[planeIdx].posX;
                    g_hitMapY = g_simObjects[planeIdx].posY;
                    g_hitAlt = g_simObjects[planeIdx].alt;
                    g_hitEffectTimer = -8;
                    if (planeIdx == g_airTargetLock) {
                        g_airTargetLock = -1;
                    }
                }

                if ((uint16)targetRange < 0x10 && mode == 2) {
                    if ((g_simObjects[planeIdx].flags.w) & AIRCRAFTF_APPROACH) {
                        (g_simObjects[planeIdx].flags.w) |= AIRCRAFTF_LANDED;
                    } else {
                        (g_simObjects[planeIdx].flags.w) |= AIRCRAFTF_APPROACH;
                    }
                }

                if ((g_simObjects[planeIdx].flags.w) & AIRCRAFTF_LANDED) {
                    g_simObjects[planeIdx].bank.w = g_simObjects[planeIdx].pitch = 0;
                    g_simObjects[planeIdx].heading.w = (g_northSouthSign == 1) ? 0 : (int16)0x8000;
                    g_simObjects[planeIdx].alt = (g_mapTargets.targets[g_closestThreatIndex].flags & TARGETF_CARRIER) ? 140 : 12;
                    if (g_simObjects[planeIdx].speed > 0) {
                        g_simObjects[planeIdx].speed -= 120 / g_frameRateScaling;
                    } else {
                        (g_simObjects[planeIdx].flags.w) &= AIRCRAFTF_PERSISTENT;
                        if (planeIdx == 0 && g_targetSlots[0].state >= 5) {
                            (g_simObjects[planeIdx].flags.w) = 0;
                        }
                    }
                    if (planeIdx >= g_groundUnitCount - 4 && g_simObjects[planeIdx].speed < 100) {
                        (g_simObjects[planeIdx].flags.w) &= AIRCRAFTF_PERSISTENT;
                        (g_simObjects[planeIdx].flags.w) |= AIRCRAFTF_PRESENT | AIRCRAFTF_RETURNING | AIRCRAFTF_TAKEOFF;
                    }
                }

                if (--g_simObjects[planeIdx].timer == 0) {
                    g_simObjects[planeIdx].flags.b[0] |= AIRCRAFTF_RETURNING;
                    leastScore = 0x7fff;
                    for (siteNum = 3; siteNum < g_mapTargetScanCount; siteNum++) {
                        if ((g_mapTargets.targets[siteNum].flags & (TARGETF_AIRFIELD | TARGETF_NEUTRAL)) == TARGETF_AIRFIELD) {
                            smokeNum = rangeApprox(g_simObjects[planeIdx].posX - g_mapTargets.targets[siteNum].mapX,
                                                   g_simObjects[planeIdx].posY - g_mapTargets.targets[siteNum].mapY);
                            if (smokeNum < leastScore) {
                                g_simObjects[planeIdx].objType = siteNum;
                                leastScore = smokeNum;
                            }
                        }
                    }
                }

                g_simObjects[planeIdx].terrainColor = readMapPixelColor(
                    g_simObjects[planeIdx].posX,
                    g_simObjects[planeIdx].posY);

                {
                    register char o;
                    o = g_simObjects[planeIdx].flags.b[0];
                    if ((o & AIRCRAFTF_PRESENT) &&
                        (fireTime = (((uint8)planeIdx & 8) >> 3) + (planeIdx & 7) * 2,
                         frameTick % (g_frameRateScaling << 4) == fireTime * g_frameRateScaling) &&
                        !(o & AIRCRAFTF_SHOT_DOWN)) {
                        fireAirThreat(planeIdx);
                    }
                }
            } else {
                if (((uint8)planeIdx & 7) == (((uint8)(g_missionTick >> 4)) & 7)) {
                    if (planeIdx < g_groundUnitCount - 4) {
                        if (planeIdx != 0) {
                            if (224 / (g_difficulty + 2) < g_missionTick - g_lastSpawnTick) {
                                tgtIdx = randomRange(g_mapTargetScanCount);
                                if (g_threatActiveTimer != 0 || (g_simObjects[planeIdx].flags.b[0] & AIRCRAFTF_PATROL)) {
                                    if ((g_mapTargets.targets[tgtIdx].flags & (TARGETF_AIRFIELD | TARGETF_DESTROYED | TARGETF_NEUTRAL)) == TARGETF_AIRFIELD) {
                                        if (g_simObjects[planeIdx].spec == g_mapTargets.targets[tgtIdx].alertLevel) {
                                            if (g_difficulty * 2 >= g_enemyThreatCount) {
                                                routeX = g_threatRefX - g_mapTargets.targets[tgtIdx].mapX;
                                                routeY = g_threatRefY - g_mapTargets.targets[tgtIdx].mapY;
                                                targetRange = (uint16)rangeApprox(routeX, routeY) >> 6;
                                                fuelRadius = aircraftTypes[g_threatSpec].range;
                                                if ((uint16)(fuelRadius / 2) > (uint16)targetRange) {
                                                    g_lastSpawnTick = g_missionTick;
                                                    spawnEnemyAircraft(planeIdx, tgtIdx);
                                                    scheduleEventCheck(planeIdx + VIEWOBJ_AIRCRAFT, 2);
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
