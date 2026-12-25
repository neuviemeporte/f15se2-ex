// seg000 debug code (/Zi) - split from egmain.c
#include "eg3dmap.h"
#include "eg3dview.h"
#include "egcode.h"
#include "egcombat.h"
#include "egdata.h"
#include "egflight.h"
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

// ==== seg000:0x0720 ====
void updateFrame(void) {
    int16 unusedM;
    uint16 val;
    int16 i;
    uint16 screenY;
    int16 unitNo, tmp;

    (void)unusedM;
#ifdef DEBUG
    {
        static int16 sig_was_ok = 1;
        int16 s4 = *(int16 FAR *)((char FAR *)commData - 4);
        if (sig_was_ok && (uint16)s4 != 0xca01) {
            sig_was_ok = 0;
            LogError(("SIG CORRUPTED at frame %d: commData-4(MCB)=%04x", frameTick, s4));
        }
    }
#endif

    g_playerMapX = (int16)((g_playerWorldX + 0x10L) >> 5);
    g_playerMapY = -((int16)((g_playerWorldY + 0x10L) >> 5) - 0x8000);

    if (g_initPhase == 1) {
        g_playerPlaneFlags = 0;
        if (gameData->difficulty == DIFFICULTY_DEMO) {
            gameData->difficulty = DIFFICULTY_VETERAN;
            g_autopilotEngaged = 1;
            g_playerPlaneFlags |= PLAYERF_TRAINING;
            *(char FAR *)&commData->trainingFlag |= 1;
        }
        i = (uint8)commData->sndOvlName[0];
        if (i == 0x69 || i == 0x49) {
            g_axisInputAccum[2] = 1;
        }
        findWaypointFeatures();
        g_threatActiveTimer = 0;
        g_scopeSweepTimer = 1;
        g_airTargetLock = g_groundTargetLock = -1;
        g_fireCooldown = g_bombDamageMask = missileSpecIndex = g_autopilotAltitude = waypointIndex = g_unusedWaypointTail = 0;
        g_closestThreatIndex = g_unusedEventHist0 = g_unusedEventHist1 = g_unusedEventHist2 = (int8)(g_halfScaleRender = 0);
        g_threatRefX = g_threatRefY = g_threatRefZ = 0;
        g_prevThreatIndex = g_smokeSourceIdx = -1;
        g_fuelRemaining = 10000;
        g_gunHits = 0;
        waypointIndex = 1;
        g_currentWeaponType = WEAPONTYPE_AIR_TO_AIR;
        drawWeaponSelectMarker(0);
        g_frameTimingAccum = 12;
        g_frameRateScaling = 4;
        recalcTimeScale();
        g_mapZoomLevel = 1;
        g_radarScopeRange = 1;
        tmp = g_northSouthSign = (gameData->theater == THEATER_DESERT_STORM) ? 1 : (gameData->theater & 1) ? 1
                                                                                                           : -1;

        if (((g_mapTargets.targets[g_targetSlots[0].viewIndex].flags) & TARGETF_CARRIER) != 0) {
            g_playerWorldX -= (int32)(tmp * 0x80);
            *(char *)&g_playerPlaneFlags |= PLAYERF_BRAKES;
        } else {
            g_playerWorldY -= (int32)(1800 * g_northSouthSign);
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
        if (g_difficulty == DIFFICULTY_ROOKIE || g_autopilotEngaged != 0) {
            g_northSouthSign = ((uint16)(g_playerMapY - waypoints[1].mapY) < 0x8000u) ? 1 : -1;
            g_altitude = 2000;
            g_velocity = 8100;
            g_setThrust = 100;
            UpdateThrottleState();
            *(char *)&g_playerPlaneFlags |= PLAYERF_GEAR_UP;
            *(char *)&g_playerPlaneFlags &= ~PLAYERF_BRAKES;
            if (gameData->totalScore == 0 && gameData->theater != THEATER_DESERT_STORM) {
                for (i = 0; i < g_groundUnitCount - 4; i++) {
                    if ((i & 1) == 0) {
                        g_simObjects[i].flags.b[0] |= AIRCRAFTF_PRESENT;
                        g_simObjects[i].alt = 2200;
                        g_simObjects[i].speed = 300;
                        g_simObjects[i].posX = i * 12 + g_playerMapX - 36;
                        g_simObjects[i].posY = g_playerMapY - (i * 0x20 + 150) * g_northSouthSign;
                        g_simObjects[i].worldX = (int32)g_simObjects[i].posX * 32;
                        g_simObjects[i].worldY = (int32)g_simObjects[i].posY * 32;
                        g_simObjects[i].heading.w = g_ourHead + 0x8000;
                    }
                }
            }
        }
        if (gameData->theater != THEATER_DESERT_STORM) {
            g_simObjects[1].flags.b[0] |= AIRCRAFTF_PRESENT;
            g_simObjects[1].alt = 2100;
            g_simObjects[1].speed = 700;
            g_wingmanX = g_playerMapX;
            g_wingmanY = 80 * g_northSouthSign + g_playerMapY;
            g_simObjects[1].worldX = (int32)g_wingmanX * 32;
            g_simObjects[1].worldY = (int32)g_wingmanY * 32;
            g_simObjects[1].heading.w = g_ourHead;
        }
        g_northSouthSign = tmp;
        initWeaponLoadout();
        g_initPhase = 2;
        gfx_flipPage();
        g_finalThreatScore = computeThreatScore();
    }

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

    *MAKEFAR(char, SEG_LOWMEM, OFF_BDA_KEYFLAGS) &= 0xf;
    updateThreatSites();
    updateObjects();
    updateThreatTargeting();
    tickMessageTimers();
    updateBulletsAndFire();
    updateTracerParticles();
    applyGravityFall();

    if (objectToScreen(g_playerMapX, g_playerMapY, (int16 *)&val, (int16 *)&screenY) != 0) {
        g_drawPage = -(gfx_getDisplayPage() - 1);
        gfx_copyRect(2, val - 3, screenY - 3, g_drawPage, val - 3, screenY - 3, 6, 6);
        blitSprite(val - 1, screenY - 1, ((g_ourHead + 0x1000) >> 0xd & 7) * 4 + 164, 4, 4, 4, 0);
        g_drawPage = 1 - g_drawPage;
        if (((int16)val < 32 || (int16)val > 88 || (int16)screenY < 118 || (int16)screenY > 162) && g_mapZoomLevel > 2) {
            g_mapZoomLevel--;
            redrawTacMap(g_playerMapX, g_playerMapY);
        }
    } else {
        redrawTacMap(g_playerMapX, g_playerMapY);
    }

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

    if ((frameTick & 7) != 0) goto skip_target_section;

    g_prevThreatIndex = g_closestThreatIndex;
    g_nearestThreatRange = 0x7fff;
    for (i = 0; i < g_mapTargetCount; i++) {
        if ((g_mapTargets.targets[i].flags & (TARGETF_AIRFIELD | TARGETF_CARRIER)) != 0 &&
            (g_mapTargets.targets[i].flags & (TARGETF_NEUTRAL | TARGETF_FRIENDLY)) != 0 &&
            (g_mapTargets.targets[i].flags & TARGETF_AIRSTRIP) == 0) {
            tmp = rangeApprox(g_playerMapX - g_mapTargets.targets[i].mapX, g_playerMapY - g_mapTargets.targets[i].mapY);
            if (tmp < g_nearestThreatRange) {
                g_nearestThreatRange = tmp;
                g_closestThreatIndex = i;
            }
        }
    }
    if (g_prevThreatIndex != g_closestThreatIndex) {
        g_targetSlots[1].viewIndex = g_closestThreatIndex;
        waypoints[3].mapX = g_mapTargets.targets[g_closestThreatIndex].mapX;
        waypoints[3].mapY = g_mapTargets.targets[g_closestThreatIndex].mapY;
    }

    /* Magic signature check, only done when the plane is moving? */
    if ((char)frameTick == 0 && frameTick != 0) {
        if (*((int32 HUGE *)commData - 1) != COMM_MCB_VALUE_MAGIC) {
            finalizeMission(1);
            exitCode = 0;
        }
    }

    if (g_prevThreatIndex != g_closestThreatIndex && (g_mapTargets.targets[g_closestThreatIndex].flags & TARGETF_AIRSTRIP) == 0) {
        for (i = 1; i <= 2; i++) {
            g_simObjects[g_groundUnitCount - i].flags.b[0] &= ~AIRCRAFTF_PRESENT;
            g_simObjects[g_groundUnitCount - i].spec = g_mapTargets.targets[g_closestThreatIndex].flags & TARGETF_FRIENDLY ? 13 : 0;
            if (g_mapTargets.targets[g_closestThreatIndex].flags & TARGETF_NEUTRAL) {
                g_simObjects[g_groundUnitCount - i].spec = 18;
            }
            g_simObjects[g_groundUnitCount - i].objType = g_closestThreatIndex;
        }
        for (i = 3; i <= 4; i++) {
            unitNo = g_groundUnitCount - i;
            g_simObjects[unitNo].flags.b[0] |= AIRCRAFTF_PRESENT;
            g_simObjects[unitNo].posX = g_mapTargets.targets[g_closestThreatIndex].mapX;
            g_simObjects[unitNo].posY = g_mapTargets.targets[g_closestThreatIndex].mapY;
            if ((g_mapTargets.targets[g_closestThreatIndex].flags & TARGETF_CARRIER) != 0) {
                g_simObjects[unitNo].posX += g_northSouthSign * 5;
                g_simObjects[unitNo].posY += (i & 1) * g_northSouthSign * 0x10;
                g_simObjects[unitNo].alt = 132;
            } else {
                g_simObjects[unitNo].posX += 10;
                g_simObjects[unitNo].posY += ((i + g_closestThreatIndex) & 3) * 0x10;
                g_simObjects[unitNo].alt = 4;
            }
            g_simObjects[unitNo].worldX = (int32)g_simObjects[unitNo].posX << 5;
            g_simObjects[unitNo].worldY = (int32)g_simObjects[unitNo].posY << 5;
            g_simObjects[unitNo].heading.w = -randomRange(0x4000);
            g_simObjects[unitNo].spec = g_mapTargets.targets[g_closestThreatIndex].flags & TARGETF_FRIENDLY ? 8 : 11;
            if (g_mapTargets.targets[g_closestThreatIndex].flags & TARGETF_NEUTRAL) {
                g_simObjects[unitNo].spec = 9;
            }
        }
    }

    if ((frameTick & 0x7f) == 0) {
        if ((g_mapTargets.targets[g_closestThreatIndex].flags & TARGETF_AIRSTRIP) == 0) {
            unitNo = frameTick & 0x80 ? g_groundUnitCount - 1 : g_groundUnitCount - 2;
            if ((g_simObjects[unitNo].flags.b[0] & AIRCRAFTF_PRESENT) == 0) {
                spawnEnemyAircraft(unitNo, g_closestThreatIndex);
                g_simObjects[unitNo].flags.w = AIRCRAFTF_IN_USE | AIRCRAFTF_PRESENT | AIRCRAFTF_RETURNING | AIRCRAFTF_APPROACH;
                g_simObjects[unitNo].alt = 1000;
                g_simObjects[unitNo].speed = 250;
                g_simObjects[unitNo].worldY += g_northSouthSign * 0x3000;
            }
        }
        g_unusedEventHist2 = g_unusedEventHist1;
        g_unusedEventHist1 = g_unusedEventHist0;
        g_unusedEventHist0 = 0;
    }

skip_target_section:
    if (g_nearestThreatRange < 0x200 || g_groundAltitude == g_playerViewAlt) {
        g_groundAltitude = 0;
        g_attackRangeX = 0xa0;
        g_attackRangeY = 0x800;
        if (g_mapTargets.targets[g_closestThreatIndex].flags & TARGETF_AIRSTRIP) {
            g_attackRangeY = 0x400;
        }
        if (g_mapTargets.targets[g_closestThreatIndex].flags & TARGETF_CARRIER) {
            g_groundAltitude = 0x80;
            g_attackRangeX = 0x100;
            g_attackRangeY = 0x3c0;
            if (g_playerViewAlt == 0x80 && g_knots > 0x50) {
                if ((uint16)(g_playerMapY - g_mapTargets.targets[g_closestThreatIndex].mapY) * g_northSouthSign >= 0x10 && (uint16)(g_playerMapY - g_mapTargets.targets[g_closestThreatIndex].mapY) * g_northSouthSign <= 0x14) {
                    if (abs((int16)(g_ourHead - ((1 - g_northSouthSign) << 0xe))) < 0x2000) {
                        g_autoCrashDive = 1;
                        makeSound(SOUND_DECOY, 2);
                    }
                }
            }
        }
        if (gameData->flightRealism == 1) {
            g_attackRangeX += 0x100;
            g_attackRangeY += 0x200;
        }
        if (abs(g_playerMapX - g_mapTargets.targets[g_closestThreatIndex].mapX) > (g_attackRangeX >> 5) ||
            (abs(g_playerMapY - g_mapTargets.targets[g_closestThreatIndex].mapY) > (g_attackRangeY >> 5))) {
            g_groundAltitude = 0;
            g_inLandingCorridor = 0;
        } else {
            g_inLandingCorridor = 1;
            if ((g_knots <= 1) && ((frameTick & 7) == 0) && g_mapTargets.targets[g_closestThreatIndex].flags & (TARGETF_NEUTRAL | TARGETF_FRIENDLY) && g_landingTimer != 0 && !(g_mapTargets.targets[g_closestThreatIndex].flags & TARGETF_AIRSTRIP)) {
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
                        appendMapEvent(10, g_closestThreatIndex);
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
        }
    end_landing_check:
        if ((g_landingDoneFlag == 0) && (g_difficulty == DIFFICULTY_ROOKIE) && g_playerPlaneFlags & (PLAYERF_SECONDARY_DONE | PLAYERF_PRIMARY_DONE)) {
            if (abs(g_playerMapX - g_mapTargets.targets[g_closestThreatIndex].mapX) < 0x10 && abs(g_playerMapY - g_mapTargets.targets[g_closestThreatIndex].mapY) < 0x10) {
                g_setThrust = g_velocity = g_altitude = 0;
                g_playerWorldX = (int32)g_mapTargets.targets[g_closestThreatIndex].mapX << 5;
                g_playerWorldY = (int32)(0x8000 - g_mapTargets.targets[g_closestThreatIndex].mapY) << 5;
            } else {
                hudMessage("Automatic Landing Engaged");
                g_autoLandingActive = 1;
                i = g_frameRateScaling * 2;
                if (i > 14) {
                    i = 14;
                }
                g_velocity = 5400;
                g_altitude -= (g_altitude - g_groundAltitude) / i;
                if (g_altitude < g_groundAltitude + 5) {
                    g_altitude = g_groundAltitude + 5;
                }
                g_playerWorldX -= (g_playerWorldX - ((int32)g_mapTargets.targets[g_closestThreatIndex].mapX << 5)) / (int32)i;
                g_playerWorldY -= (g_playerWorldY - ((int32)(0x8000 - g_mapTargets.targets[g_closestThreatIndex].mapY) << 5)) / (int32)i;
            }
        }
    } else {
        g_landingDoneFlag = 0;
        g_inLandingCorridor = 0;
    }

skip_autopilot:
    if (g_inLandingCorridor == 0) {
        if (g_playerViewAlt == 0) {
            if ((gameData->flightRealism != 0 || g_gunHits > 4 || g_fuelRemaining == 0) &&
                g_ejectState == 0 && g_knots > 50) {
                LogInfo(("DEATH: altitude-zero crash, tick=%d var547=%d 3AA5A=%d", frameTick, g_playerViewAlt, g_knots));
                makeSound(SOUND_BIG_EXPLOSION, 2);
                setDrawColor(0);
                fillRectBoth(0, 0, 319, 199);
                waitFrameSync(120);
                finalizeMission(1);
            }
        } else {
            g_landingTimer = 1;
        }
    }

    if (g_savedPosVisible != 0 && (g_viewMode & VIEWF_EXTERNAL) == 0) {
        LogInfo(("DEATH-path collision: g_savedPosVisible=%d flightRealism=%d var548=%d tick=%d", g_savedPosVisible, gameData->flightRealism, g_altitude, frameTick));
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

    g_targetLeadAngle = (g_mapTargets.targets[g_closestThreatIndex].flags & TARGETF_CARRIER && g_nearestThreatRange < 0x500) ? (((g_northSouthSign << 8) / g_frameRateScaling) + g_targetLeadAngle) & 0xfff : 0;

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
        g_jiffiesPerFrame = g_frameTimingAccum / g_frameRateScaling;
        g_frameTimingAccum -= (g_frameSyncWait * 2 - 1) * g_frameRateScaling * 2;
        if (g_frameTimingAccum < 4) {
            g_frameTimingAccum = 4;
        }
        val = clampRange(((g_frameRateScaling * 0x3c0) / (g_frameTimingAccum * g_timeAccelMode)), 1, 0xff);
        g_frameRateAccum = g_frameTimingAccum = 0;
        if (abs(g_frameRateScaling * 4 - val) > 3) {
            g_frameRateScaling = (int16)(val + 2) >> 2;
            recalcTimeScale();
        }
        g_enemyAlertFlag = 0;
        for (i = 3; i < g_targetEntityCount; i++) {
            if (g_mapTargets.targets[i].alertLevel > 0xc0 &&
                (g_mapTargets.targets[i].flags & TARGETF_DESTROYED) == 0) {
                g_enemyAlertFlag++;
                break;
            }
        }
        for (i = 0; i < g_groundUnitCount; i++) {
            if (g_simObjects[i].damage > 0xc0 &&
                (g_simObjects[i].flags.b[0] & AIRCRAFTF_PRESENT) != 0) {
                g_enemyAlertFlag++;
                break;
            }
        }
    }
    dispatchKeyScancode();
}

// ==== seg000:0x14e8 ====
void dispatchKeyScancode(void) {
    int16 unused0, unused1, unused2, unused3, unused4, unused5, unused6, unused7;
#ifdef DEBUG
    if (keyScancode != 0)
        LogInfo(("KEY scancode=%04x  dot joyAxes[0/1]=%d/%d  ISR raw axes=%d/%d",
                 (uint16)keyScancode, (int16)joyAxes[0], (int16)joyAxes[1], (int16)g_joyRawX, (int16)g_joyRawY));
#endif
    keyDispatch(keyScancode);
}

// ==== seg000:0x14fc ====
void countermeasures(int16 eventType) {
    const char *name;
    int16 decoyIdx, i;
    decoyIdx = -1;
    if ((g_decoyCount[eventType])-- <= 0) {
        g_decoyCount[eventType] = 0;
        hudMessage("Stores exhausted");
    } else {
        for (i = 1; i < 4; i++) {
            if (mapEvents[i].ttl == 0)
                decoyIdx = i;
        }
        if (decoyIdx != -1) {
            mapEvents[decoyIdx].mapX = g_playerMapX;
            mapEvents[decoyIdx].mapY = g_playerMapY;
            mapEvents[decoyIdx].type = eventType;
            mapEvents[decoyIdx].ttl =
                -(g_difficulty * 3 - 15) * g_frameRateScaling;
            switch (eventType) {
            case DECOY_FLARE:
                name = "Flare";
                break;
            case DECOY_CHAFF:
                name = "Chaff";
                break;
            }
            strcpy(strBuf, name);
            strcat(strBuf, " released");
            hudMessage(strBuf);
            strcpy(strBuf, name);
            strcat(strBuf, ":");
            strcat(strBuf, itoa(g_decoyCount[eventType], g_itoaScratch, 10));
            setTimedMessage(strBuf);
        }
        makeSound(SOUND_DECOY, 2);
    }
}

// ==== seg000:0x1636 ====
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
    int16 k, triggerPressed;
    register int16 off;
    int16 bulletIdx, shotVelocity, unused;

    (void)unused;

    for (k = 0; k < g_bulletTrackCount + 4; k++) {
        off = k * 12;
        if (*((int16 *)((char *)&bulletTracks[0].posX + off)) != 0) {
            *((int16 *)((char *)&bulletTracks[0].posX + off)) += *((int16 *)((char *)&bulletTracks[0].velX + off));
            *((int16 *)((char *)&bulletTracks[0].posY + off)) += *((int16 *)((char *)&bulletTracks[0].velY + off));
            *((int16 *)((char *)&bulletTracks[0].alt + off)) += *((int16 *)((char *)&bulletTracks[0].velZ + off));
        }
    }
    if (!(frameTick & 1)) {
        return;
    }
    bulletIdx = (frameTick >> 1) % g_bulletTrackCount;
    triggerPressed = readAxisInput(0);
    if (!triggerPressed) goto no_fire;
    if (g_gunAmmo <= 0) goto no_fire;
    if (g_ejectState != 0) goto no_fire;
    g_gunAmmo = clampRange(g_gunAmmo - 40 / g_frameRateScaling, 0, 1000);
    makeSound(SOUND_GUN, 2);
    shotVelocity = 186 / g_frameRateScaling;
    *((int16 *)((char *)&bulletTracks[0].velZ + bulletIdx * 12)) = sinMul(g_ourPitch, shotVelocity) << 5;
    shotVelocity = cosMul(g_ourPitch, shotVelocity);
    *((int16 *)((char *)&bulletTracks[0].velX + bulletIdx * 12)) = sinMul(g_ourHead, shotVelocity);
    *((int16 *)((char *)&bulletTracks[0].velY + bulletIdx * 12)) = -cosMul(g_ourHead, shotVelocity);
    off = bulletIdx * 12;
    *((int16 *)((char *)&bulletTracks[0].posX + off)) = *((int16 *)((char *)&bulletTracks[0].velX + off)) + g_playerMapX;
    *((int16 *)((char *)&bulletTracks[0].posY + off)) = *((int16 *)((char *)&bulletTracks[0].velY + off)) + g_playerMapY;
    *((int16 *)((char *)&bulletTracks[0].alt + off)) = *((int16 *)((char *)&bulletTracks[0].velZ + off)) + g_playerViewAlt - 2;
    g_gunFiredFlag = 1;
    goto done_fire;
no_fire:
    *((int16 *)((char *)&bulletTracks[0].posX + bulletIdx * 12)) = 0;
    g_gunFiredFlag = 0;
done_fire:
    if (triggerPressed) {
        strcpy(strBuf, "GUN:");
        strcat(strBuf, itoa(g_gunAmmo, g_itoaScratch, 10));
        setTimedMessage(strBuf);
    }
}

// ==== seg000:0x1841 ====
void updateTracerParticles() {
    int16 particleIdx, i;
    if (g_smokeSourceIdx != -1) {
        for (i = 0; i < 8; i++) {
            g_particles[i].alt += 10;
            g_particles[i].posY += g_particles[i].alt >> 9;
            *(((char *)&g_particles[i].spin) + 1) += 6;
        }
        if (!((char)frameTick & 0x0f)) {
            particleIdx = (frameTick >> 4) & 7;
            g_particles[particleIdx].posX = g_mapTargets.targets[g_smokeSourceIdx].mapX;
            g_particles[particleIdx].posY = g_mapTargets.targets[g_smokeSourceIdx].mapY;
            g_particles[particleIdx].alt = 0x80;
            g_particles[particleIdx].spin = randomRange(0x100) << 8;
            g_smokeParticleSlot = particleIdx;
        }
    }
}

// ==== seg000:0x18d5 ====
void applyGravityFall() {
    if (g_wreckAlt > 0) {
        if (g_wreckFallVel > -16) {
            g_wreckFallVel -= 12;
        }
        g_wreckAlt += g_wreckFallVel;
    }
}

// ==== seg000:0x18f6 ====
void initFrameRandom(void) {
    char unusedB[6];
    int16 seedSum;

    (void)unusedB;

    seedRng();
    clearStatusPanel();
    frameTick = randomRange(0x1000) & 0x7ff8;
    seedSum = g_targetSlots[0].seedNoise + g_targetSlots[1].seedNoise;
    g_nightMode = (gameData->theater == THEATER_DESERT_STORM ? 5 : 9) < randomRange(0x10);
    if (g_nightMode && g_dacSupported) {
        setupDac();
    }
    g_unusedFrameVal = (seedSum & 0xF) << 8;
    g_missionTick = 0;
}

// ==== seg000:0x1971 ====
void resetSimObjectLocks() {
    int16 i;
    for (i = 0; i < g_groundUnitCount; i++) {
        g_simObjects[i].terrainColor = -1;
    }
    g_trackedEnemyIdx = -1;
}

// ==== seg000:0x19a3 ====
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

// ==== seg000:0x1a18 ====
void drawWeaponAmmo() {
    int16 x, i;

    if (g_hudVisible == 0) {
        return;
    }
    for (i = 0; i < 3; i++) {
        setDrawColor(0);
        x = g_tacmapIndicators[i];
        fillRectBoth(x - 1, 190, x + 2, 194);
        drawNumber(missleSpec[i].ammo, x, 190, 0x0c);
    }
}

// ==== seg000:0x1a88 ====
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

// ==== seg000:0x1b37 ====
void finalizeMission(int16 outcome) {
    LogInfo(("DEATH/END finalizeMission: outcome=%d, g_ejectState=%d, tick=%d", outcome, g_ejectState, frameTick));
    if (g_ejectState != 0 && outcome != 0) {
        return;
    }
    g_missionEndedFlag[0] = 1;
    commData->continueFlag = outcome;
    if (outcome == 0 && g_ejectState == 0) {
        commData->setupDone = 3;
    }
    commData->worldX = g_playerMapX;
    commData->worldY = g_playerMapY;
    commData->bombDamage = g_bombDamageMask;
    commData->gunHits = g_gunHits;
    commData->weaponCount[0] = g_finalThreatScore;
    commData->weaponCount[1] = g_resupplyCount;
    appendMapEvent(8, 0);
}

// ==== seg000:0x1bc3 ====
void scheduleEventCheck(int16 eventObjIdx, uint16 priority) {
    if (priority > (uint16)g_directorMode) return;
    if (g_directorEventDeadline != -1) return;
    g_viewTargetObj = eventObjIdx;
    scheduleTimedEvent(VIEW_MISSILE, g_directorMode == 1 ? 3 : 4);
}

// ==== seg000:0x1bfd scheduleTimedEvent ====
void scheduleTimedEvent(ViewMode viewMode, int16 delay) {
    if (g_directorMode == 0) {
        return;
    }
    g_viewMode = viewMode;
    g_directorEventDeadline = delay * g_frameRateScaling + frameTick;
}

// ==== seg000:0x1c21 ====
void generateRandomRadioMessage(void) {
    int16 idx;

    if (g_directorEventDeadline != -1) {
        return;
    }
    g_autopilotAltitude = 500;
    g_directorMode = 2;
    switch (randomRange(3)) {
    case 0:
        idx = randomRange(g_mapTargetCount - 3) + 3;
        g_viewTargetObj = idx + VIEWOBJ_TARGET;
        g_viewMode = VIEW_MISSILE;
        placeString(idx);
        hudMessage(strBuf);
        break;
    case 1:
        do {
            idx = randomRange(g_groundUnitCount);
        } while (g_simObjects[idx].speed == 0);
        g_viewTargetObj = idx + VIEWOBJ_AIRCRAFT;
        g_viewMode = VIEW_MISSILE;
        strcpy(strBuf, aircraftTypes[g_simObjects[idx].spec].name);
        strcat(strBuf, " on patrol");
        hudMessage(strBuf);
        break;
    case 2:
        g_viewMode = VIEW_EXT_FOLLOW;
        hudMessage("F15 Strike Eagle");
        break;
    }
}

// ==== seg000:0x1d10 ====
void appendMapEvent(int16 eventType, int16 eventArg) {
    if (g_eventLogCount >= 255) {
        return;
    }
    g_replayLog.events[g_eventLogCount].coord = g_missionTick;
    g_replayLog.events[g_eventLogCount].screenX = (uint16)g_playerMapX >> 7;
    g_replayLog.events[g_eventLogCount].screenY = (uint16)g_playerMapY >> 7;
    g_replayLog.events[g_eventLogCount].type = eventType;
    g_replayLog.events[g_eventLogCount].arg = eventArg;
    g_eventLogCount++;
    g_replayLog.events[g_eventLogCount].type = 0;
}

// ==== seg000:0x1d6e placeString ====
void placeString(int16 waypointIdx) {
    strcpy(strBuf, g_targetNameTable[(g_mapTargets.targets[waypointIdx].nameIndex) & 0x7f]);
    if (strlen(g_targetNameTable[((int16 *)&g_mapTargets)[waypointIdx * 8]])) {
        if (strlen(g_targetNameTable[(g_mapTargets.targets[waypointIdx].nameIndex) & 0x7f])) {
            strcat(strBuf, " at ");
        }
        strcat(strBuf, g_targetNameTable[((int16 *)&g_mapTargets)[waypointIdx * 8]]);
    }
    if ((int16)strlen(strBuf) > 25) {
        g_strTruncDot = '.';
        g_strTruncTerm[0] = 0;
    }
}

// ==== seg000:0x1e0e ====
void initMissionStrings() {
    int16 nameIdx, i;
    setCommWorldbufPtr();
    flagFarToNear = 1;
    moveStuff();
    g_targetNameTable[0] = g_stringPool;
    nameIdx = 1;
    for (i = 0; i < 750; ++i) {
        if (g_stringPool[i] == 0 && nameIdx < 100) {
            g_targetNameTable[nameIdx++] = &g_stringPool[i + 1];
        }
    }
    if (gameData->difficulty != DIFFICULTY_ROOKIE) { // 1e6c
        g_playerWorldX = ((int32)(g_mapTargets.targets[g_targetSlots[0].viewIndex].mapX) << 5) + 2;
        g_playerWorldY = (0x8000 - (int32)(g_mapTargets.targets[g_targetSlots[0].viewIndex].mapY)) << 5;
    } else {
        g_playerWorldX = ((int32)waypoints[0].mapX << 5) + 2;
        g_playerWorldY = (0x8000 - (int32)waypoints[0].mapY) << 5;
    }
    g_playerMapX = (g_playerWorldX + 0x10) >> 5;
    g_playerMapY = 0x8000 - ((g_playerWorldY + 0x10) >> 5);
}

// ==== seg000:0x1f3e ====
void findWaypointFeatures() {
    int16 nameIdx, slot;

    nameIdx = size3d3;
    for (slot = 0; slot < 2; slot++) {
        if (g_targetSlots[slot].flags >> 8 != 0) {
            g_nearestTileObj = findNearestTileObject(
                (uint32)(uint16)g_mapTargets.targets[g_targetSlots[slot].targetIndex].mapX << 5,
                (0x8000L - (uint32)(uint16)g_mapTargets.targets[g_targetSlots[slot].targetIndex].mapY) << 5);
            if (g_nearestTileObj != 0) {
                g_shapeTargetCategory[nameIdx] = g_shapeTargetCategory[g_nearestTileObj->id];
                strcpy(g_targetNameTable[nameIdx], g_targetNameTable[g_nearestTileObj->id]);
                g_targetNameTable[nameIdx + 1] = g_targetNameTable[nameIdx] + strlen(g_targetNameTable[nameIdx]) + 1;
                addTileEntry(g_nearestTileObj, shapeDataOffset(nameIdx + 0x100), nameIdx + 0x100);
            }
            g_mapTargets.targets[g_targetSlots[slot].targetIndex].nameIndex = nameIdx + 0x100;
            nameIdx++;
        }
    }
    g_render3DTiles = 0;
}

// ==== seg000:0x2049 ====
void moveDataFar() {
    int16 unused1, unused2;
    setCommWorldbufPtr();
    flagFarToNear = 0;
    moveStuff();
    moveNearFar(g_replayLog.events, sizeof(g_replayLog.events));
}

// ==== seg000:0x206d ====
void moveStuff() {
    moveNearFar(g_landTargetId, 1);
    moveNearFar(g_waterTargetId, 1);
    moveNearFar(&g_mapTargetCount, 2);
    moveNearFar(&g_targetEntityCount, 2);
    moveNearFar(&g_mapTargetScanCount, 2);
    moveNearFar(&g_mapTargets, g_mapTargetCount * (int16)sizeof(struct MapTarget));
    moveNearFar(&g_groundUnitCount, 2);
    moveNearFar(g_simObjects, g_groundUnitCount * (int16)sizeof(struct SimObject));
    moveNearFar(g_shapeTargetCategory, sizeof(g_shapeTargetCategory));
    moveNearFar(g_tileKillTally, sizeof(g_tileKillTally));
    moveNearFar(g_stringPool, sizeof(g_stringPool));
    moveNearFar(g_mapCellFlags, sizeof(g_mapCellFlags));
    moveNearFar(&g_unusedSavedWord, 2);
    moveNearFar(&g_padlockAircraft, 2);
    moveNearFar(waypoints, sizeof(waypoints));
    moveNearFar(g_targetSlots, sizeof(g_targetSlots));
}

// ==== seg000:0x215c ====
void moveNearFar(void *nearPtr, int16 count) {
    void FAR *farPtr = nearPtr;
    if (flagFarToNear != 0) {
        movedata(FP_SEG(farPointer), FP_OFF(farPointer), FP_SEG(farPtr), FP_OFF(farPtr), count);
    } else {
        movedata(FP_SEG(farPtr), FP_OFF(farPtr), FP_SEG(farPointer), FP_OFF(farPointer), count);
    }
    farPointer += count;
}

// ==== seg000:0x21a9 ====
int16 setCommWorldbufPtr() {
    farPointer = (uint8 FAR *)&commData->worldBuf;
    return 0;
}
