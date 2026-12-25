/* egtarget.c — target lock + HUD overlay (reads g_playerViewAlt as uint16). */
#include "eg3dmap.h"
#include "eg3dview.h"
#include "egcode.h"
#include "egcombat.h"
#ifndef BUGFIX
#define G_PLAYERVIEWALT_UNSIGNED /* this TU views g_playerViewAlt as uint16 (drawHudWorldOverlay) */
#endif
#include "egdata.h"
#include "egflight.h"
#include "egframe.h"
#include "egmath.h"
#include "egtacmap.h"
#include "egtarget.h"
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
#include <memory.h>

/* Private helpers for this translation unit. */
void drawTargetBox(int16, int16, int16, int16);
void drawMissileLock(void);
void drawTargetLabel(const char *, int16, int16);
void buildRangeString(int16 rangeRaw);

void updateTargetLock(void) {
    int16 depthShift, unusedO00, candNo, targetScore;
    char unusedJ[6];
    int16 deckAltitude, unusedO0;
    char unusedL[14], unusedO[8];
    int16 maxRange;
    char unused[6];
    int16 best;

    (void)unusedL;
    (void)unusedO;
    (void)unusedO00;
    (void)unused;
    (void)unusedJ;

    unusedO0 = 0;

    /* The target view draws the player's plane here instead of further down. */
    if (g_viewMode == VIEW_TARGET) {
        drawWorldObject(6, (int32)g_playerWorldX, 0x01000000L - g_playerWorldY,
                        g_playerViewAlt + 0x10, g_ourHead, g_ourPitch, g_ourRoll, 2);
    }

    if (g_aamLockCooldown != 0) {
        g_aamLockCooldown--;
    }

    if (!(g_groundTargetLock & 0x80)) {
        if (frameTick & 0x0f) goto skip_aam;
        if (g_aamLockActive != 0) goto skip_aam;
    }
    if (g_activePanelMode != PANEL_TRACKCAM) goto skip_aam;
    if (g_aamLockCooldown != 0) goto skip_aam;
    if (g_currentWeaponType == WEAPONTYPE_AIR_TO_AIR) goto skip_aam;
    if (g_viewMode & VIEWF_EXTERNAL) goto skip_aam;

    if (!(g_groundTargetLock & 0x80)) {
        g_groundTargetLock = best = -1;
    }

    maxRange = 100 << (6 - (uint8)g_nightMode);

    if (g_groundTargetLock != -1) {
        candNo = g_groundTargetLock - 0x80;
        targetScore = computeMapTargetRange(candNo) - 1;
        if (g_mapTargets.targets[candNo].active != 0) {
            targetScore -= 0x280;
        }
        if (candNo < 3) {
            targetScore -= 0x0a00;
        }
        if (abs((int16)(g_ourHead + g_viewHeadingOffset - g_targetBearing)) > 0x2000) {
            targetScore = -32000;
            goto after_lock;
        }
        g_aamLockActive = 1;
    after_lock:;
    } else {
        g_aamLockActive = 0;
        targetScore = -32000;
    }

    best = -1;
    for (candNo = 1; candNo < g_mapTargetCount; candNo++) {
        computeMapTargetRange(candNo);
        if (abs((int16)(g_ourHead + g_viewHeadingOffset - g_targetBearing)) < 0x1800 &&
            candNo + 0x80 != g_groundTargetLock && !(g_mapTargets.targets[candNo].flags & TARGETF_DESTROYED)) {
            if (g_mapTargets.targets[candNo].active != 0) {
                g_targetRange -= 0x280;
            }
            if (candNo == g_targetSlots[0].targetIndex || candNo == g_targetSlots[1].targetIndex) {
                g_targetRange -= 0x0a00;
            }
            if (maxRange > g_targetRange && targetScore < g_targetRange) {
                best = candNo;
                maxRange = g_targetRange;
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

skip_aam:
    /* Missile/chaff loop (8 entries, stride 8) */
    for (candNo = 0; candNo < 8; candNo++) {
        if (g_particles[candNo].posX != 0) {
            projectWorldToHud(g_particles[candNo].posX,
                              g_particles[candNo].posY,
                              g_particles[candNo].alt);
            if (g_projDepth < 0 && g_projDepth > -0x100) {
                drawWorldObject(
                    (uint8)(((uint8)g_smokeParticleSlot - (uint8)candNo) & 7) < 4 ? 3 : 17,
                    (int32)(uint16)g_particles[candNo].posX << 5,
                    (int32)(uint16)g_particles[candNo].posY << 5,
                    g_particles[candNo].alt, 0,
                    g_particles[candNo].spin, 0, 0);
            }
        }
    }

    /* Air-to-ground targeting */
    maxRange = 0x4b << (6 - (uint8)g_nightMode);

    depthShift = (g_hudVisible != 0 && (uint16)(g_nearestThreatRange + g_playerViewAlt) > 1500) ? 1 : 0;
    if (g_hudVisible != 0 && (uint16)(g_nearestThreatRange + g_playerViewAlt) > 4000) {
        depthShift = 2;
    }

    /* A2G radar lock range */
    if ((g_airTargetLock & 0x80) && g_airTargetLock != -1) {
        candNo = g_airTargetLock - 0x80;
        targetScore = computeTargetBearing(g_simObjects[candNo].posX, g_simObjects[candNo].posY, 1);
        if (abs((int16)(g_ourHead + g_viewHeadingOffset - g_targetBearing)) > 0x2000) {
            targetScore = 0;
        }
    } else {
        targetScore = 0;
    }

    best = -1;
    for (candNo = 0; candNo < g_groundUnitCount; candNo++) {
        if (!(g_simObjects[candNo].flags.b[0] & AIRCRAFTF_PRESENT))
            goto next2;

        if (computeSimObjectRange(candNo) >= 4800 && g_directorMode == 0)
            goto next2;

        if (maxRange > g_targetRange && targetScore < g_targetRange && !(g_viewMode & VIEWF_EXTERNAL) &&
            !(g_simObjects[candNo].flags.b[0] & AIRCRAFTF_SHOT_DOWN) &&
            g_simObjects[candNo].speed != 0) {
            computeTargetBearing(g_simObjects[candNo].posX, g_simObjects[candNo].posY, 1);
            if (abs((int16)(g_ourHead + g_viewHeadingOffset - g_targetBearing)) < 0x2000) {
                maxRange = g_targetRange;
                best = candNo;
            }
        }

        projectWorldToHud(g_simObjects[candNo].posX, g_simObjects[candNo].posY, g_simObjects[candNo].alt);

        if (g_projDepth >= 0)
            goto next2;

        g_projDepth >>= depthShift;

        if (g_projDepth > -0x20) {
            if (g_simObjects[candNo].alt < 999 && g_nightMode == 0) {
                deckAltitude = 0;
                if ((g_mapTargets.targets[g_closestThreatIndex].flags & TARGETF_CARRIER) &&
                    abs(g_simObjects[candNo].posX - g_mapTargets.targets[g_closestThreatIndex].mapX) < g_attackRangeX >> 5 &&
                    abs(g_simObjects[candNo].posY - g_mapTargets.targets[g_closestThreatIndex].mapY) < g_attackRangeY >> 5) {
                    deckAltitude = 0x80;
                }
                if (g_playerViewAlt != 0x80 || deckAltitude == 0x80) {
                    drawWorldObject(5, g_simObjects[candNo].worldX, g_simObjects[candNo].worldY,
                                    deckAltitude, g_simObjects[candNo].heading.w, 0, 0,
                                    -(signOf(depthShift) - 2));
                }
            }

            /* Draw the target */
            drawWorldObject(
                (&aircraftTypes[g_simObjects[candNo].spec].viewModelId)[(g_projDepth > -0x10) ? 0 : 1],
                g_simObjects[candNo].worldX, g_simObjects[candNo].worldY, g_simObjects[candNo].alt,
                g_simObjects[candNo].heading.w, g_simObjects[candNo].pitch,
                g_simObjects[candNo].bank.w, 2 - depthShift);
        } else {
            setDrawColor(0x0f);
            drawViewportLine(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
        }
    next2:;
    }

    if (best != -1) {
        g_airTargetLock = best;
        g_lockedTargetKilled = 0;
    }
    if (g_airTargetLock & 0x80) {
        g_airTargetLock = -1;
    }

    /* SAM/missile visual loop (12 entries, stride 0x18) */
    for (candNo = 0; candNo < 12; candNo++) {
        if (g_projectiles[candNo].ttl != 0) {
            projectWorldToHud(g_projectiles[candNo].mapX, g_projectiles[candNo].mapY, g_projectiles[candNo].alt);

            if (vtxScratch.vproj.x.lo == -1)
                goto next3;

            if (g_projDepth > -0x20) {
                drawWorldObject(sams[g_projectiles[candNo].specIdx].modelId,
                                (int32)g_projectiles[candNo].mapX << 5,
                                (int32)g_projectiles[candNo].mapY << 5,
                                g_projectiles[candNo].alt,
                                g_projectiles[candNo].heading, g_projectiles[candNo].pitch,
                                g_projectiles[candNo].bank + 0x2000,
                                ((g_viewMode & VIEWF_EXTERNAL) && g_viewMode != VIEW_TARGET) ? 3 : 1);
            } else {
                setDrawColor(candNo < 8 ? 0x0c : 0x0d);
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
        drawWorldObject(21, (int32)g_playerWorldX, 0x01000000L - g_playerWorldY,
                        g_groundAltitude, g_ourHead, 0, 0, 2);
    }

done:;
}

void drawHudWorldOverlay(void) {
    int16 unusedM000, missileSpec, unusedM00, throwRange;
    char unusedM0[4];
    int16 samNum, isHit, tmp, pointX, burstSpan, planeSlot, pointY, trackNo, dist, targetNo, canFit, gunSize, prevX, prevY, unusedL, unusedM, featureIdx, targetFlag, prevDist;

    (void)unusedL;
    (void)unusedM;
    (void)unusedM0;
    (void)unusedM00;
    (void)unusedM000;

    g_prevKillMarker = g_targetInHudFlag;
    g_targetInHudFlag = 0;

    for (trackNo = 0; trackNo < 12; trackNo++) {
        if (g_projectiles[trackNo].ttl != 0) {
            projectWorldToHud(g_projectiles[trackNo].mapX, g_projectiles[trackNo].mapY, g_projectiles[trackNo].alt);
            if (vtxScratch.vproj.x.lo != -1) {
                setDrawColor(trackNo < 8 ? 0x0e : 0x0a);
                drawTargetBox(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, 6, 0);
            }
        }
    }

    gunSize = 0x200 / isqrt(g_frameRateScaling * 4 + 8);

    for (trackNo = 0; trackNo < g_bulletTrackCount + 4; trackNo++) {
        if (bulletTracks[trackNo].posX != 0) {

            projectWorldToHud(bulletTracks[trackNo].posX,
                              bulletTracks[trackNo].posY,
                              bulletTracks[trackNo].alt);
            prevX = vtxScratch.vproj.x.lo;
            prevY = vtxScratch.vproj.y.lo;
            prevDist = g_projDepth;

            projectWorldToHud((bulletTracks[trackNo].velX >> 1) + bulletTracks[trackNo].posX,
                              (bulletTracks[trackNo].velY >> 1) + bulletTracks[trackNo].posY,
                              (bulletTracks[trackNo].velZ >> 1) + bulletTracks[trackNo].alt);

            if (vtxScratch.vproj.x.lo != -1) {
                if (prevX != -1) {

                    dist = ((frameTick >> 1) - trackNo) & 7;

                    setDrawColor(trackNo < g_bulletTrackCount ? 0x0d : 0x0c);
                    drawViewportLine(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, prevX, prevY);

                    isHit = 0;

                    if (trackNo < g_bulletTrackCount) {
                        for (planeSlot = 0; planeSlot < g_groundUnitCount; planeSlot++) {
                            if ((g_simObjects[planeSlot].flags.b[0] & (AIRCRAFTF_PRESENT | AIRCRAFTF_SHOT_DOWN)) == AIRCRAFTF_PRESENT) {

                                dist = (abs(bulletTracks[trackNo].alt -
                                            g_simObjects[planeSlot].alt) >>
                                        5) +
                                       abs(bulletTracks[trackNo].posX -
                                           g_simObjects[planeSlot].posX) +
                                       abs(bulletTracks[trackNo].posY -
                                           g_simObjects[planeSlot].posY);
                                dist = abs(dist);

                                if (dist < gunSize / (g_difficulty + 1)) {

                                    isHit = 1;
                                    g_simObjects[planeSlot].flags.b[0] |= AIRCRAFTF_NEAR_MISS;
                                    g_hitEffectTimer = 1;

                                    if (dist * 2 < gunSize / (g_difficulty + 1)) {
                                        destroyAircraft(planeSlot);
                                        strcat(strBuf, " destroyed by gunfire");
                                        hudMessage(strBuf);
                                        g_hitEffectTimer = 8;
                                        bulletTracks[trackNo].posX = 0;
                                    }
                                }
                            }
                        }
                    } else {
                        dist = (abs(bulletTracks[trackNo].alt - g_playerViewAlt) >> 5) + abs(bulletTracks[trackNo].posX - g_playerMapX) + abs(bulletTracks[trackNo].posY - g_playerMapY);
                        dist = abs(dist);
                        if (dist < 0x20) {
                            isHit = 1;
                            hudMessage("Hit by gunfire");
                            if (0x20 / (4 - g_difficulty) > dist) {
                                bombTarget();
                            }
                        }
                    }

                    if (isHit) {
                        g_hitMapX = bulletTracks[trackNo].posX;
                        g_hitMapY = bulletTracks[trackNo].posY;
                        g_hitAlt = bulletTracks[trackNo].alt;
                        g_hitEffectTimer = -1;
                    }

                    if (bulletTracks[trackNo].alt < 0) {
                        if (g_hitEffectTimer <= 0) {
                            g_hitMapX = bulletTracks[trackNo].posX;
                            g_hitMapY = bulletTracks[trackNo].posY;
                            g_hitAlt = bulletTracks[trackNo].alt;
                            g_hitEffectTimer = -1;
                        }
                        bulletTracks[trackNo].posX = 0;

                        featureIdx = findWaypointEntry(g_hitMapX, g_hitMapY);
                        if (featureIdx != -1 && !(g_mapTargets.targets[featureIdx].flags & TARGETF_DESTROYED)) {
                            pointX = (int16)(g_nearestTileObj->x >> 5);
                            pointY = 0x8000 - (int16)(g_nearestTileObj->y >> 5);

                            if (rangeApprox(g_hitMapX - pointX, g_hitMapY - pointY) < 24 / (g_difficulty + 2) &&
                                (g_mapTargets.targets[featureIdx].nameIndex & 0x7f) != *(uint8 *)g_landTargetId) {
                                destroyGroundTarget(featureIdx);
                                strcat(strBuf, " destroyed by gunfire");
                                hudMessage(strBuf);
                                g_hitEffectTimer = 8;
                                g_hitAlt = 0;
                            }
                        }
                    }
                }
            }
        }
    }

    if (g_hitEffectTimer != 0) {
        projectWorldToHud(g_hitMapX, g_hitMapY, g_hitAlt);
        if (vtxScratch.vproj.x.lo != -1) {
            burstSpan = abs(0x100 / g_projDepth);
            for (trackNo = 0; trackNo < 8; trackNo++) {
                setDrawColor(randomRange(4) + 0x0c);
                if (g_hitAlt > 0) {
                    drawViewportLine(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo,
                                     randomRange(burstSpan << 1) - burstSpan + vtxScratch.vproj.x.lo,
                                     randomRange(burstSpan << 1) - burstSpan + vtxScratch.vproj.y.lo);
                } else {
                    tmp = randomRange(0x6000) - 0x3000;
                    if (g_hudVisible != 0) {
                        tmp -= g_ourRoll;
                    }
                    prevDist = randomRange(burstSpan);
                    prevX = sinMul(tmp, prevDist) + vtxScratch.vproj.x.lo;
                    prevY = vtxScratch.vproj.y.lo - cosMul(tmp, prevDist);
                    drawViewportLine(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, prevX, prevY);
                }
            }
        }
        g_hitEffectTimer -= signOf(g_hitEffectTimer);
    } else {
        g_lockedTargetKilled = 0;
    }

    if (g_hudVisible == 0) return;

    if (g_unusedHudFlag != 0) {
        g_unusedHudFlag = 0;
    }

    loadColorPalette(g_nightMode != 0 ? 2 : g_nightMode);
    setDrawColor(0x0f);
    drawFullscreenLine(319, 199, 319, 199);
    g_lockToneFlag = 0;

    if (g_currentWeaponType == WEAPONTYPE_AIR_TO_GROUND) {
        if (g_viewMode == VIEW_COCKPIT) {
            if (g_groundTargetLock >= 0) {

                projectWorldToHud(g_mapTargets.targets[g_groundTargetLock].mapX, g_mapTargets.targets[g_groundTargetLock].mapY, 0);

                missileSpec = missiles[missleSpec[missileSpecIndex].weaponIdx].specIndex;

                if (missileSpec == SAM_IDX_LGBOMB && computeMapTargetRange(g_groundTargetLock) < (g_playerViewAlt >> 5) * 5 && g_projDepth < 0) {
                    g_lockToneFlag = 1;
                }

                if (vtxScratch.vproj.x.lo != -1) {

                    setDrawColor(g_nightMode != 0 ? 8 : 0);
                    targetFlag = 0;

                    canFit = missileTargetCompat(missleSpec[missileSpecIndex].weaponIdx, g_groundTargetLock) != 0 ? 4 : 0;

                    // BUGFIX: this compares the sams[] index, and 4 is the SA-10, which the player never carries.
                    // It should probably be sams[missileSpec].weaponClass != WCLASS_ANTI_RADAR, as the HARM
                    // only homes in on active targets.
                    if (canFit != 0 && (missileSpec != 4 || g_mapTargets.targets[g_groundTargetLock].active != 0)) {
                        if (missleSpec[missileSpecIndex].ammo != 0) {
                            setDrawColor(0x0f);
                            if ((rangeApprox(vtxScratch.vproj.x.lo - 160, vtxScratch.vproj.y.lo - 56) < 48 || g_lockToneFlag != 0) &&
                                -g_projDepth / 7 < sams[missileSpec].lockRange &&
                                sams[missileSpec].weaponClass != WCLASS_AIR_TO_AIR) {
                                if (sams[missileSpec].weaponClass != WCLASS_GUIDED_BOMB || g_lockToneFlag != 0) {
                                    g_lockToneFlag = 1;
                                    targetFlag = 1;
                                    if (sams[missileSpec].lockRange > (-g_projDepth >> 1 >> 1)) {
                                        setDrawColor(*(char *)&gfxModeUnset != 0 ? 0 : 0x0c);
                                    }
                                }
                            } else {
                                g_lockToneFlag = 0;
                            }
                        }
                    } else {
                        if (missileSpec != -1) {
                            setDrawColor(g_nightMode != 0 ? 8 : 0);
                        }
                        g_lockToneFlag = 0;
                    }

                    drawTargetBox(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, canFit != 0 ? canFit + 5 : 9, targetFlag);
                }
            }
        }
    }

    if (g_scopeSweepTimer > 0 && g_threatLabelTarget >= 0) {
        projectWorldToHud(g_mapTargets.targets[g_threatLabelTarget].mapX, g_mapTargets.targets[g_threatLabelTarget].mapY, 0);
        drawTargetLabel(g_targetNameTable[((int16 *)&g_mapTargets)[g_threatLabelTarget * 8]], g_scopeArcColor, g_frameRateScaling - g_scopeSweepTimer);
    }

    g_playerPlaneFlags &= ~0x200;
    g_pageFront[1] = 4;
    g_pageBack[1] = 4;

    if (g_activePanelMode == PANEL_TRACKCAM) {
        if (g_currentWeaponType == WEAPONTYPE_AIR_TO_GROUND || g_currentWeaponType == WEAPONTYPE_UNUSED) {
            if (g_groundTargetLock != -1) {

                targetNo = g_groundTargetLock & 0x7f;

                drawTargetView(getTargetSymbol(targetNo), g_mapTargets.targets[targetNo].mapX, g_mapTargets.targets[targetNo].mapY,
                               0, 0, 0, 0, 1, -1);
                drawMissileLock();
                buildRangeString(computeMapTargetRange(targetNo));
                drawStringActivePage(strBuf, 244, 170, 0x0f);

                strcpy(strBuf, g_targetNameTable[g_mapTargets.targets[targetNo].nameIndex & 0x7f]);
                drawStringActivePage(strBuf, -((int16)strlen(strBuf) * 2 - 268), 130, 0x0f);

                if ((int16)strlen(g_targetNameTable[((int16 *)&g_mapTargets)[targetNo * 8]]) != 0) {
                    strcpy(strBuf,
                           strlen(g_targetNameTable[g_mapTargets.targets[targetNo].nameIndex & 0x7f]) != 0 ? " at " : "");
                    strcat(strBuf, g_targetNameTable[((int16 *)&g_mapTargets)[targetNo * 8]]);
                    drawStringActivePage(strBuf, -((int16)strlen(strBuf) * 2 - 268), 136, 0x0f);
                }

                if (g_currentWeaponType == WEAPONTYPE_UNUSED) {
                    projectWorldToHud(g_mapTargets.targets[g_groundTargetLock].mapX, g_mapTargets.targets[g_groundTargetLock].mapY, 0);
                    setDrawColor(0x0f);
                    drawTargetBox(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, 8, 0);
                } else if (g_targetSlots[0].targetIndex == g_groundTargetLock) {
                    drawStringActivePage("Primary Target", 236, 142, 0x0f);
                } else if (g_targetSlots[1].targetIndex == g_groundTargetLock) {
                    drawStringActivePage("Secondary Target", 236, 142, 0x0f);
                } else if (!(frameTick & 1) &&
                           ((g_difficultyTier < 2 && (g_shapeTargetCategory[g_mapTargets.targets[targetNo].nameIndex & 0x7f] & 0xc0) != 0) ||
                            (g_mapTargets.targets[targetNo].flags & (TARGETF_NEUTRAL | TARGETF_FRIENDLY)) != 0 ||
                            (g_mapCellFlags[((uint16)g_mapTargets.targets[targetNo].mapX >> 11) +
                                            ((uint16)g_mapTargets.targets[targetNo].mapY >> 11) * 16] &
                             1) != 0)) {
                    drawStringActivePage("No Target", 252, 142, 0x0f);
                }

                if (abs((int16)((g_ourHead + g_viewHeadingOffset) - g_targetBearing)) > 0x2000) {
                    g_groundTargetLock = -1;
                }
            }
        }
    }

    g_axisInput1 = readAxisInput(1);

    if (g_currentWeaponType == WEAPONTYPE_AIR_TO_AIR) {
        if (g_viewMode == VIEW_COCKPIT) {
            if (!(g_airTargetLock & 0x80)) {

                projectWorldToHud(g_simObjects[g_airTargetLock].posX,
                                  g_simObjects[g_airTargetLock].posY,
                                  g_simObjects[g_airTargetLock].alt);

                if (vtxScratch.vproj.x.lo != -1) {

                    setDrawColor(g_nightMode != 0 ? 8 : 0);
                    targetFlag = 0;

                    missileSpec = missiles[missleSpec[missileSpecIndex].weaponIdx].specIndex;

                    if (missleSpec[missileSpecIndex].ammo != 0 && sams[missileSpec].weaponClass == WCLASS_AIR_TO_AIR) {
                        setDrawColor(0x0f);
                        if (rangeApprox(vtxScratch.vproj.x.lo - 160, vtxScratch.vproj.y.lo - 56) < 48) {
                            if (-g_projDepth >> 3 < sams[missileSpec].lockRange) {
                                g_lockToneFlag = 1;
                                targetFlag = 1;
                                if (-g_projDepth >> 1 >> 1 < sams[missileSpec].lockRange) {
                                    setDrawColor(*(char *)&gfxModeUnset != 0 ? 0 : 0x0c);
                                }
                            }
                        }
                    }
                    drawTargetBox(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, 9, targetFlag);
                }
            }
        }
    }

    if (g_activePanelMode == PANEL_TRACKCAM && g_currentWeaponType == WEAPONTYPE_AIR_TO_AIR && g_airTargetLock != -1) {
        targetNo = g_airTargetLock & 0x7f;

        drawTargetView(aircraftTypes[g_simObjects[targetNo].spec].viewModelId,
                       g_simObjects[targetNo].posX,
                       g_simObjects[targetNo].posY,
                       g_simObjects[targetNo].alt,
                       g_simObjects[targetNo].heading.w,
                       g_simObjects[targetNo].pitch,
                       g_simObjects[targetNo].bank.w,
                       1, 1);
        drawMissileLock();
        buildRangeString(rangeApprox(g_playerMapX - g_simObjects[targetNo].posX,
                                     g_playerMapY - g_simObjects[targetNo].posY));
        drawStringActivePage(strBuf, 244, 170, 0x0f);

        trackNo = g_simObjects[targetNo].spec;
        strcpy(strBuf, aircraftTypes[trackNo].name);
        strcat(strBuf, aircraftTypes[trackNo].altName);
        drawStringActivePage(strBuf, 248, 134, 0x0f);

        if (aircraftTypes[trackNo].modelId == -1 && !(frameTick & 1)) {
            drawStringActivePage("No Target", 252, 140, 0x0f);
        }

        if (g_detailLevel != DETAIL_LOW && (frameTick & 1)) {
            g_aamLeadDist = (int16)(((uint32)(uint16)(0x8000 - g_simObjects[targetNo].pitch) *
                                     (int32)g_simObjects[targetNo].speed) >>
                                    15);
            g_aamLeadDist -= abs(sinMul(g_simObjects[targetNo].bank.w, g_aamLeadDist)) >> 1;
        }
    }

    g_pageFront[1] = 2;
    g_pageBack[1] = 2;

    if (g_scopeSweepTimer > 0 && g_threatLabelTarget < 0) {
        trackNo = -1 - g_threatLabelTarget;
        projectWorldToHud(g_simObjects[trackNo].posX,
                          g_simObjects[trackNo].posY,
                          g_simObjects[trackNo].alt);
        drawTargetLabel(aircraftTypes[g_simObjects[trackNo].spec].name,
                        g_scopeArcColor, g_frameRateScaling - g_scopeSweepTimer);
    }

    if (g_currentWeaponType == WEAPONTYPE_AIR_TO_GROUND && g_viewMode == VIEW_COCKPIT) {
        samNum = missiles[missleSpec[missileSpecIndex].weaponIdx].specIndex;

        if (samNum == SAM_IDX_FFBOMB && abs((int16)g_ourRoll) < 0x2000) {
            tmp = computeLoftAngle();
            throwRange = cosMul(tmp, g_altitude) / (sinMul(-tmp, 0x20) + 1);
            pointX = sinMul(g_ourHead, throwRange) + g_playerMapX;
            pointY = g_playerMapY - cosMul(g_ourHead, throwRange);
            projectWorldToHud(pointX, pointY, 0);
            if (vtxScratch.vproj.x.lo == -1) {
                vtxScratch.vproj.x.lo = (sinMul(g_ourRoll, 96 - g_flightPathMarkerY) << 2) / 3 + 160;
                vtxScratch.vproj.y.lo = 96;
            } else {
                setDrawColor(0x0c);
                drawTargetBox(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, 5, 1);
            }
            setDrawColor(0x0f);
            drawHudViewLine(160, g_flightPathMarkerY, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
        }

        if ((samNum == SAM_IDX_FFBOMB || samNum == SAM_IDX_RTBOMB) && g_groundTargetLock >= 0) {
            projectWorldToHud(g_mapTargets.targets[g_groundTargetLock].mapX + sinMul(g_ourHead, 0x80),
                              g_mapTargets.targets[g_groundTargetLock].mapY - cosMul(g_ourHead, 0x80),
                              g_playerViewAlt);

            if (vtxScratch.vproj.x.lo != -1) {
                if (samNum == SAM_IDX_FFBOMB) {
                    g_projDepth = clampRange(
                        rangeApprox(pointX - g_mapTargets.targets[g_groundTargetLock].mapX,
                                    pointY - g_mapTargets.targets[g_groundTargetLock].mapY) >>
                            3,
                        0x0000, 0x0040);
                } else {
                    g_projDepth = clampRange(computeMapTargetRange(g_groundTargetLock) >> 3, 0x0000, 0x0040);
                }
                setDrawColor(0x0c);
                drawViewportLine(159 - g_projDepth, 33, 159 - g_projDepth, 30);
                drawViewportLine(g_projDepth + 160, 33, g_projDepth + 160, 30);
                drawViewportLine(159 - g_projDepth, 30, g_projDepth + 160, 30);
                setDrawColor(0x0f);
                drawHudViewLine(vtxScratch.vproj.x.lo - 4, vtxScratch.vproj.y.lo, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo - 4);
                drawHudViewLine(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo - 4, vtxScratch.vproj.x.lo + 4, vtxScratch.vproj.y.lo);
                drawHudViewLine(vtxScratch.vproj.x.lo + 4, vtxScratch.vproj.y.lo, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo + 4);
                drawHudViewLine(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo + 4, vtxScratch.vproj.x.lo - 4, vtxScratch.vproj.y.lo);
            }
        }
    }

    if (g_hitEffectTimer != 0 && g_activePanelMode == PANEL_TRACKCAM && g_lockedTargetKilled != 0 && g_targetInHudFlag != 0) {
        blitSprite(252, 140, (abs(g_hitEffectTimer) - 8) * -32, 0x3f, 32, 32, 0);
    }

    if (g_activePanelMode == PANEL_TRACKCAM && g_prevKillMarker != 0 && g_targetInHudFlag == 0) {
        fillPanelBox(3, 3);
    }
}

void drawTargetBox(int16 centerX, int16 centerY, int16 size, int16 mode) {
    int16 halfHeight, left, boxTop, boxBottom, right;
    if (g_hudVisible == 0) {
        return;
    }
    if (g_halfScaleRender != 0) {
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

// ==== seg000:0xC2F8 ====
void drawMissileLock(void) {
    int16 markX, markY;
    if (g_lockToneFlag != 0 && g_hudVisible != 0) {
        if (g_drawPage != 0) {
            drawStringActivePage("Missile Lock", 244, 150, 14);
        }
        setDrawColor(14);
        markX = 268;
        markY = 156;
        drawFullscreenLine(258, 156, 278, 156);
        drawFullscreenLine(markX, markY - 8, markX, markY + 8);
    }
}

// ==== seg000:0xc371 ====
void drawTargetLabel(const char *text, int16 color, int16 size) {
    if (vtxScratch.vproj.x.lo == -1) {
        return;
    }
    setDrawColor(color);
    if (size < vtxScratch.vproj.x.lo && 319 - size > vtxScratch.vproj.x.lo &&
        size < vtxScratch.vproj.y.lo && 88 - size > vtxScratch.vproj.y.lo) {
        drawTargetBox(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, size, 1);
    }
    if (vtxScratch.vproj.x.lo > 20 && vtxScratch.vproj.x.lo < 280 &&
        vtxScratch.vproj.y.lo > 0 && vtxScratch.vproj.y.lo < 82) {
        drawStringActivePage(text, vtxScratch.vproj.x.lo - (int16)strlen(text) * 2, vtxScratch.vproj.y.lo + 5, g_scopeArcColor);
    }
}

// ==== seg000:0xc40b ====
void buildRangeString(int16 rangeRaw) {
    int16 p, a, b, c, d;

    strcpy(strBuf, "Range ");
    strcat(strBuf, itoa(rangeRaw >> 6, g_itoaScratch, 10));
    strcat(strBuf, ".");
    strcat(strBuf, itoa((rangeRaw & 0x3f) * 2 / 13, g_itoaScratch, 10));
    strcat(strBuf, " km");
}
