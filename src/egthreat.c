// Functions whose block scheduling only matches when compiled without /Zi.
#include "egcombat.h"
#include "egdata.h"
#include "egframe.h"
#include "egkeys.h"
#include "egmath.h"
#include "egmsg.h"
#include "egtacmap.h"
#include "egthreat.h"
#include "egtypes.h"
#include "egui.h"
#include "offsets.h"
#include "log.h"
#include "const.h"
#include "comm.h"

#include <dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Private helpers for this translation unit. */
void fireGroundThreat(int16 targetIdx);

void updateThreatSites() {
    int16 arcRadius, siteIdx;

    if ((g_scopeSweepTimer == 0 || g_prevScopeRange != g_threatScopeRange) && g_hudVisible != 0) {
        if (g_scopeSweepTimer == 0 && g_mapMode == MAPMODE_MAP) {
            restoreScopePanel();
            g_scopeArcStart = 0;
            g_scopeArcEnd = 0x100;
        }
    }

    for (siteIdx = 0; siteIdx < g_threatSiteCount; siteIdx++) {
        if (g_mapTargets[siteIdx].active != 0 &&
            !(g_mapTargets[siteIdx].flags & TARGETF_DESTROYED) &&
            ((siteIdx * (frameTick >> 10) * 7 & 7) <= 7 ||
             g_mapTargets[siteIdx].alertLevel != 0 ||
             (g_mapTargets[siteIdx].flags & TARGETF_NEUTRAL) != 0)) {
            g_mapTargets[siteIdx].threatTimer -= 1;
            if (g_mapTargets[siteIdx].threatTimer <= 0) {
                g_mapTargets[siteIdx].threatTimer =
                    (int16)(((int16)(char)g_frameRateScaling << 8) /
                                ((g_mapTargets[siteIdx].alertLevel >> 3) + 0x20) +
                            siteIdx / 2);
            }
            if (g_mapTargets[siteIdx].threatTimer == 4 && g_scopeSweepTimer < 0) {
                fireGroundThreat(siteIdx);
                g_mapTargets[siteIdx].flags |= 0x02;
            }
        } else {
            g_mapTargets[siteIdx].flags &= ~0x02;
        }
    }

    if (g_mapMode == MAPMODE_MAP && g_scopeSweepTimer > 0 && g_hudVisible != 0 && g_scopeArcRange > 1) {
        if (g_detailLevel != DETAIL_LOW) {
            captureScopePanel();
            arcRadius = (int16)((int16)((int32)clampRange(g_frameRateScaling - g_scopeSweepTimer, 1, g_frameRateScaling) * (int32)g_scopeArcRange / (int32)g_frameRateScaling) << 6);
        } else {
            arcRadius = (int16)(g_scopeArcRange << 6);
            g_scopeArcRange = 0;
        }
        if (g_threatLabelTarget >= 0) {
            drawMapRangeArc(g_mapTargets[g_threatLabelTarget].mapX,
                            g_mapTargets[g_threatLabelTarget].mapY,
                            arcRadius, g_scopeArcColor, g_threatRadarFlag,
                            g_scopeArcStart, g_scopeArcEnd);
        }
    }

    g_scopeSweepTimer--;
}

/* ---- merged from egflt.c ---- */
void fireGroundThreat(int16 targetIdx) {
    int16 bearing[11];
    uint16 range[4];
    int16 clampedRange, threatType, slot, score;

    threatType = g_mapTargets[targetIdx].active;
    score = computeThreatRangeBearing(g_mapTargets[targetIdx].mapX, g_mapTargets[targetIdx].mapY, 0, threatType, bearing, (int16 *)range);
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
        if (g_mapTargets[targetIdx].alertLevel != 0) {
            g_scopeArcStart = (bearing[0] >> 8) - 0x20;
            g_scopeArcEnd = (bearing[0] >> 8) + 0x20;
        }
        g_scopeArcColor = g_threatToneLevel;
        if (!(*(uint8 *)&g_mapTargets[targetIdx].flags & 4)) {
            *(uint8 *)&g_mapTargets[targetIdx].flags |= 4;
        }
    }
    if ((unsigned)score > range[0]) {
        g_mapTargets[targetIdx].alertLevel = (int16)(g_mapTargets[targetIdx].alertLevel + ((g_difficultyTier + g_difficulty) * 32 + 32));
        if (g_mapTargets[targetIdx].alertLevel > 255) {
            g_mapTargets[targetIdx].alertLevel = 255;
        }
        if (!(g_mapTargets[targetIdx].flags & TARGETF_NEUTRAL) && mapEvents[0].ttl == 0 &&
            g_mapTargets[targetIdx].alertLevel > 0x7f) {
            updateThreatAlert();
        }
        if (g_enemyAircraftCount <= g_difficulty) {
            if (g_mapTargets[targetIdx].alertLevel > 0xc0) {
                if (threatType != 21) {
                    if (g_friendlyBaseDistance > 0x500) {
                        if ((uint16) - (g_difficulty * 3 - 20) < range[0]) {
                            g_enemyAlertFlag++;
                            if (g_mapTargets[targetIdx].alertLevel >= 250) {
                                slot = (int16)((g_difficulty != 0) ? targetIdx % g_difficulty : 0);
                                if (g_projectiles[slot].ttl == 0) {
                                    if (sams[threatType].lockRange > (uint16)range[0]) {
                                        g_projectiles[slot].mapX = g_mapTargets[targetIdx].mapX + 8;
                                        g_projectiles[slot].mapY = g_mapTargets[targetIdx].mapY;
                                        /* Seed the fine (mapX<<5) position so the first
                                         * movement step (which derives mapX = fineX>>5)
                                         * starts at the launcher, not a stale slot value. */
                                        g_projectiles[slot].fineX = ((int32)(uint16)g_projectiles[slot].mapX << 5) & 0x1FFFFF;
                                        g_projectiles[slot].fineY = ((int32)(uint16)g_projectiles[slot].mapY << 5) & 0x1FFFFF;
                                        g_projectiles[slot].alt = 0;
                                        g_projectiles[slot].speed = 1;
                                        g_projectiles[slot].heading = bearing[0];
                                        g_projectiles[slot].pitch = 0x4000;
                                        g_projectiles[slot].ttl = (int16)((((int32)sams[threatType].lockRange << 3) * (int32)g_frameRateScaling) / (int32)(sams[threatType].maxSpeed >> 6));
                                        g_projectiles[slot].specIdx = threatType;
                                        g_projectiles[slot].targetRef = targetIdx;

                                        placeString(targetIdx);
                                        msgAdd(" firing ");
                                        msgAdd(sams[threatType].name);
                                        hudMessage(strBuf);
                                        makeSound(SOUND_ENEMY_LAUNCH, 2);
                                        scheduleEventCheck(targetIdx + VIEWOBJ_TARGET, 2);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        *(uint8 *)&g_mapTargets[targetIdx].flags |= TARGETF_TRACKING;
    } else {
        *(uint8 *)&g_mapTargets[targetIdx].flags &= ~TARGETF_TRACKING;
        g_mapTargets[targetIdx].alertLevel -= 0x10;
        if (g_mapTargets[targetIdx].alertLevel < 0) {
            g_mapTargets[targetIdx].alertLevel = 0;
        }
    }
}

int16 computeThreatRangeBearing(int16 threatX, int16 threatY, int16 threatAlt, int16 threatType, int16 *outBearing, int16 *outRange) {
    int16 bearing, range, deltaX, deltaY;
    uint16 score;

    if (threatType == 0 || threatType == -1) {
        return 0;
    }
    deltaX = g_playerMapX - threatX;
    deltaY = g_playerMapY - threatY;
    range = (uint16)rangeApprox(deltaX, deltaY) >> 6;
    bearing = computeBearing(deltaX, (int16)(-deltaY));
    score = (uint16)((g_threatTypes[threatType].dangerTier + g_difficulty * 2 + 3) * g_threatTypes[threatType].lethality / 16);
    score = (uint16)(score * (((uint16)g_playerViewAlt >> 6) + 0x40) >> 7);
    *outBearing = bearing;
    *outRange = range;
    return score;
}

void updateThreatAlert(void) {
    int16 planeIdx;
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
    for (planeIdx = 0; planeIdx < g_firstBaseIndex; planeIdx++) {
        if (g_mapTargets[planeIdx].active != 0) {
            g_mapTargets[planeIdx].alertLevel = clampRange(g_mapTargets[planeIdx].alertLevel, (int16)(((g_difficulty + g_difficultyTier) << 4) - 16), 0xFF);
        }
    }
}

int16 computeThreatScore(void) {
    int16 threatType, idx, score;

    score = 0;
    for (idx = 0; idx < g_threatSiteCount; idx++) {
        threatType = g_mapTargets[idx].active;
        if (threatType != 0) {
            score = (int16)(score + (g_threatTypes[threatType].lethality * g_threatTypes[threatType].dangerTier * (g_difficulty + 2) / 64));
        }
    }
    score /= 100;
    return score;
}

/* Patrol aircraft: head for a random target, preferably one in the player's direction. */
static void pickPatrolTarget(int16 objIdx) {
    int16 best, viewBearing, candBearing, scanIdx, tgtIdx;

    best = 0x7fff;
    viewBearing = computeBearing((int16)(g_playerMapX - g_simObjects[objIdx].posX),
                                 (int16)(g_simObjects[objIdx].posY - g_playerMapY));
    for (scanIdx = 0; scanIdx < 8; scanIdx++) {
        tgtIdx = (int16)(randomRange(g_mapTargetCount) + 1);
        if (!(g_mapTargets[tgtIdx].flags & TARGETF_FRIENDLY)) {
            candBearing = computeBearing((int16)(g_mapTargets[tgtIdx].mapX - g_simObjects[objIdx].posX),
                                         (int16)(g_simObjects[objIdx].posY - g_mapTargets[tgtIdx].mapY));
            if (abs((int16)(viewBearing - candBearing)) < best) {
                best = (int16)abs((int16)(viewBearing - candBearing));
                g_simObjects[objIdx].objType = tgtIdx;
                if (-(g_difficulty * 0x1000 - 0x4000) > best) break;
            }
        }
    }
    if ((uint16)rangeApprox(g_playerMapX - g_simObjects[objIdx].posX,
                            g_playerMapY - g_simObjects[objIdx].posY) >>
            6 > 350 &&
        objIdx != 0) {
        (g_simObjects[objIdx].flags.w) &= AIRCRAFTF_PERSISTENT;
        g_simObjects[objIdx].timer = 0;
    }
}

/* What an aircraft is flying towards. */
enum ObjectGoal {
    GOAL_ATTACK = 1, /* the last known player position, or a decoy */
    GOAL_BASE = 2,   /* its airfield */
    GOAL_PATROL = 3  /* a patrol target, or its place in an escort */
};

struct Destination {
    int16 x, y, z;
};

static enum ObjectGoal chooseDestination(int16 objIdx, struct Destination *dest) {
    int16 tgtIdx, stationAngle, offsetX;

    if (g_simObjects[objIdx].flags.b[0] & AIRCRAFTF_RETURNING) {
        tgtIdx = g_simObjects[objIdx].objType;
        dest->x = g_mapTargets[tgtIdx].mapX;
        if ((g_simObjects[objIdx].flags.w) & AIRCRAFTF_APPROACH) {
            offsetX = (int16)(g_simObjects[objIdx].posX - dest->x);
            dest->y = g_mapTargets[tgtIdx].mapY;
            dest->x = (int16)(dest->x - offsetX * 2);
            dest->z = ((g_mapTargets[tgtIdx].flags + abs(offsetX)) & TARGETF_CARRIER)
                          ? 140
                          : 12;
        } else {
            dest->y = (int16)(g_mapTargets[tgtIdx].mapY + g_takeoffNorthDir * 0x500);
            dest->z = (int16)(rangeApprox(g_simObjects[objIdx].posX - dest->x,
                                          g_simObjects[objIdx].posY - dest->y) +
                              2000);
        }
        return GOAL_BASE;
    }

    if (g_threatActiveTimer != 0 && (!((g_simObjects[objIdx].flags.w) & (AIRCRAFTF_AWACS | AIRCRAFTF_ESCORT)) || g_threatActiveTimer > g_threatDisplayTtl)) {
        if (mapEvents[0].ttl != 0) {
            dest->x = mapEvents[0].mapX;
            dest->y = mapEvents[0].mapY;
            dest->z = clampRange(g_playerViewAlt, 1000, 30000);
        } else {
            dest->x = g_threatRefX;
            dest->y = g_threatRefY;
            dest->z = g_threatRefZ;
        }
        return GOAL_ATTACK;
    }

    if (((g_simObjects[objIdx].flags.w) & AIRCRAFTF_ESCORT) && g_padlockAircraft != -1) {
        stationAngle = (int16)((objIdx & 7) * 0x800 + g_simObjects[g_padlockAircraft].heading.w - 0x1800);
        dest->x = (int16)(sinMul(stationAngle, g_simObjects[g_padlockAircraft].speed) +
                          g_simObjects[g_padlockAircraft].posX);
        dest->y = (int16)(g_simObjects[g_padlockAircraft].posY -
                          cosMul(stationAngle, g_simObjects[g_padlockAircraft].speed));
        dest->z = (int16)(g_simObjects[g_padlockAircraft].alt + (objIdx & 7) * 0x40);
    } else {
        if (!(((uint8)objIdx * 8 + (uint8)g_missionTick) & 0xbf) &&
            !(g_simObjects[objIdx].flags.b[0] & AIRCRAFTF_AWACS)) {
            pickPatrolTarget(objIdx);
        }
        tgtIdx = g_simObjects[objIdx].objType;
        dest->x = g_mapTargets[tgtIdx].mapX;
        dest->y = g_mapTargets[tgtIdx].mapY;
        dest->z = clampRange(g_playerViewAlt + 1000, 5000, 20000);
    }
    if (g_simObjects[objIdx].flags.b[0] & AIRCRAFTF_TRACKING) {
        dest->x = g_playerMapX;
        dest->y = g_playerMapY;
        dest->z = g_simObjects[objIdx].alt;
    }
    return GOAL_PATROL;
}

static void fireObjectGun(int16 objIdx) {
    int16 trackSlot, vel, hdg;

    trackSlot = ((frameTick >> 2) & 3) + g_bulletTrackCount;
    /* Fine units per step + dispersion cone, like the player's
     * gun (the original 312 coarse/s). */
    vel = (int16)((312 << 5) / g_frameRateScaling);
    bulletTracks[trackSlot].velZ = sinMul((int16)(-g_simObjects[objIdx].pitch + gunSpreadAngle()), vel);
    vel = cosMul(g_simObjects[objIdx].pitch, vel);
    hdg = g_simObjects[objIdx].heading.w + gunSpreadAngle();
    bulletTracks[trackSlot].velX = sinMul(hdg, vel);
    bulletTracks[trackSlot].velY = -cosMul(hdg, vel);
    bulletTracks[trackSlot].posX = g_simObjects[objIdx].worldX & BULLET_FINE_MASK;
    bulletTracks[trackSlot].posY = g_simObjects[objIdx].worldY & BULLET_FINE_MASK;
    bulletTracks[trackSlot].alt = g_simObjects[objIdx].alt;
}

/* Dogfight: look up the bank for the relative position and heading. A few entries
 * command a vertical manoeuvre instead; the others leave pitchCmd alone. */
static void chooseManoeuvre(int16 objIdx, int16 bearing, int16 *pitchCmd, int16 *rollCmd) {
    int16 aggrIdx, hdg, relBearing, aspect, maneuver;

    aggrIdx = clampRange((objIdx & 3) + g_difficulty, 0, 2);
    if (objIdx == 0) aggrIdx = 1;
    hdg = g_simObjects[objIdx].heading.w;
    if (abs(g_simObjects[objIdx].bank.w) < 0x4000) {
        hdg = (int16)(hdg + (g_simObjects[objIdx].bank.w >> 2));
    }
    relBearing = (int16)(bearing - hdg) >> 13 & 7;
    hdg = g_ourHead;
    if (abs((int16)g_ourRoll) < 0x4000) {
        hdg = (int16)(hdg + ((int16)g_ourRoll >> 1));
    }
    aspect = (((g_simObjects[objIdx].heading.w - hdg) >> 13) + 4) & 7;
    maneuver = g_maneuverTable[aggrIdx][relBearing][aspect];
    *rollCmd = (int16)((maneuver & 0xf) << 12);
    if (maneuver == 0x100) {
        *pitchCmd = 0x6000;
        *rollCmd = (int16)(((frameTick >> 8) & 8) * 0x1000 - 0x4000);
    }
    if (maneuver == 0x200) {
        *pitchCmd = (int16)0xa000;
        *rollCmd = (int16)((((frameTick >> 8) & 8) - 4) * -0x1000);
    }
    if (*pitchCmd == (int16)0xa000) {
        if (-((g_simObjects[objIdx].pitch >> 3) - 3000) > g_simObjects[objIdx].alt) {
            *pitchCmd = g_simObjects[objIdx].pitch + 0x1000;
        }
    }
    if (abs(g_simObjects[objIdx].bank.w) > 0x4000) {
        *pitchCmd = *rollCmd = 0;
    }
}

static void trailSmoke(int16 objIdx) {
    int16 smokeSlot;

    smokeSlot = (frameTick >> 1) & 7;
    g_particles[smokeSlot].posX = g_simObjects[objIdx].posX;
    g_particles[smokeSlot].posY = g_simObjects[objIdx].posY;
    g_particles[smokeSlot].alt = g_simObjects[objIdx].alt;
    g_particles[smokeSlot].spin = (int16)(randomRange(32) << 11);
    g_smokeParticleSlot = smokeSlot;
}

/* Turn the commands into bank, heading and pitch, within what the type can do. */
static void steerObject(int16 objIdx, int16 pitchCmd, int16 rollCmd) {
    int16 pitchDelta;

    rollCmd = clampRange(rollCmd, (int16)(-aircraftTypes[g_threatSpec].maneuverability * 0x1000),
                         aircraftTypes[g_threatSpec].maneuverability * 0x1000);
    rollCmd = clampRange(rollCmd - g_simObjects[objIdx].bank.w,
                         (int16)(-aircraftTypes[g_threatSpec].maneuverability * 256),
                         aircraftTypes[g_threatSpec].maneuverability * 256);

    if ((g_simObjects[objIdx].flags.w) & AIRCRAFTF_TAKEOFF) {
        if (g_simObjects[objIdx].speed < 150) {
            g_simObjects[objIdx].pitch = 0;
        } else {
            g_simObjects[objIdx].pitch += 0x100;
        }
        rollCmd = 0;
        if (g_simObjects[objIdx].speed < aircraftTypes[g_threatSpec].maxSpeed) {
            g_simObjects[objIdx].speed = (int16)(g_simObjects[objIdx].speed + (60 / g_frameRateScaling));
        } else if (g_simObjects[objIdx].alt > 300) {
            g_simObjects[objIdx].flags.b[1] &= ~(AIRCRAFTF_TAKEOFF >> 8);
        }
    }

    if (g_simObjects[objIdx].flags.b[0] & (AIRCRAFTF_NEAR_MISS | AIRCRAFTF_SHOT_DOWN)) {
        rollCmd = 0x400;
    }

    if (((uint8)objIdx & 3) == (frameTick & 3)) {
        testWorldPosVisible(g_simObjects[objIdx].posX,
                            g_simObjects[objIdx].posY,
                            g_simObjects[objIdx].alt);
        if (*(int8 *)&g_posVisibleFlag != 0) {
            g_simObjects[objIdx].flags.b[1] |= AIRCRAFTF_PULL_UP >> 8;
        } else {
            g_simObjects[objIdx].flags.b[1] &= ~(AIRCRAFTF_PULL_UP >> 8);
        }
    }

    if ((g_simObjects[objIdx].flags.w) & AIRCRAFTF_PULL_UP) {
        pitchCmd = 0x3000;
    }

    if (g_missionTick < 10) {
        rollCmd >>= 2;
    }

    g_simObjects[objIdx].bank.w = (int16)(g_simObjects[objIdx].bank.w + ((rollCmd * (g_difficulty + 2)) / g_frameRateScaling));
    g_simObjects[objIdx].heading.w = (int16)(g_simObjects[objIdx].heading.w + ((g_simObjects[objIdx].bank.w >> 3) / g_frameRateScaling));

    pitchDelta = pitchCmd - g_simObjects[objIdx].pitch;
    if (g_simObjects[objIdx].flags.b[0] & AIRCRAFTF_SHOT_DOWN) {
        pitchDelta = -0x200;
        if (!(frameTick & 3)) {
            trailSmoke(objIdx);
        }
    }

    if (g_simObjects[objIdx].pitch < 0 &&
        -(sinMul(g_simObjects[objIdx].pitch, 2000) - 200) > g_simObjects[objIdx].alt &&
        ((g_simObjects[objIdx].flags.w) & (AIRCRAFTF_SHOT_DOWN | AIRCRAFTF_APPROACH)) == 0) {
        pitchDelta = 0x400;
    }

    pitchDelta = clampRange(pitchDelta, -0x400, 0x400);
    g_simObjects[objIdx].pitch = (int16)(g_simObjects[objIdx].pitch + ((pitchDelta << 2) / g_frameRateScaling));
    if (abs(g_simObjects[objIdx].pitch) > 0x4000) {
        g_simObjects[objIdx].heading.b[1] += (char)0x80;
        g_simObjects[objIdx].bank.b[1] += (char)0x80;
        g_simObjects[objIdx].pitch = (int16)0x8000 - g_simObjects[objIdx].pitch;
    }

    g_simObjects[objIdx].flags.b[0] &= ~AIRCRAFTF_NEAR_MISS;
}

static void moveObject(int16 objIdx) {
    int16 moveAmt, horizMove;

    moveAmt = (int16)((uint32)(uint16)(-(g_simObjects[objIdx].pitch / 2 + (int16)0x8000)) * (int32)g_simObjects[objIdx].speed >> 14);
    moveAmt = (int16)(moveAmt - (abs(sinMul(g_simObjects[objIdx].bank.w, moveAmt)) >> 1));
    moveAmt = (int16)(moveAmt * 4 / g_frameRateScaling);
    moveAmt >>= 2;

    horizMove = cosMul(g_simObjects[objIdx].pitch, moveAmt);

    g_simObjects[objIdx].worldX += (int32)sinMul(g_simObjects[objIdx].heading.w, horizMove);
    g_simObjects[objIdx].worldY -= (int32)cosMul(g_simObjects[objIdx].heading.w, horizMove);

    g_simObjects[objIdx].alt += sinMul(g_simObjects[objIdx].pitch, moveAmt);

    g_simObjects[objIdx].posX = (int16)(g_simObjects[objIdx].worldX >> 5);
    g_simObjects[objIdx].posY = (int16)(g_simObjects[objIdx].worldY >> 5);

    if (g_simObjects[objIdx].alt > 30000) {
        g_simObjects[objIdx].pitch = 0;
    }

    if (g_simObjects[objIdx].alt < 0) {
        (g_simObjects[objIdx].flags.w) &= (objIdx != 0) ? 0x1c1 : 0;
        g_hitMapX = g_simObjects[objIdx].posX;
        g_hitMapY = g_simObjects[objIdx].posY;
        g_hitAlt = g_simObjects[objIdx].alt;
        g_hitEffectTimer = -8;
        if (objIdx == g_airTargetLock) {
            g_airTargetLock = -1;
        }
    }
}

/* Roll out on the runway, then free the slot. The landing base's own patrol
 * aircraft take off again instead. */
static void rollOutObject(int16 objIdx) {
    g_simObjects[objIdx].bank.w = g_simObjects[objIdx].pitch = 0;
    g_simObjects[objIdx].heading.w = (g_takeoffNorthDir == 1) ? 0 : (int16)0x8000;
    g_simObjects[objIdx].alt = (g_mapTargets[g_landingBaseIndex].flags & TARGETF_CARRIER) ? 140 : 12;
    if (g_simObjects[objIdx].speed > 0) {
        g_simObjects[objIdx].speed = (int16)(g_simObjects[objIdx].speed - (120 / g_frameRateScaling));
    } else {
        (g_simObjects[objIdx].flags.w) &= AIRCRAFTF_PERSISTENT;
        if (objIdx == 0 && g_targetSlots[0].state >= 5) {
            (g_simObjects[objIdx].flags.w) = 0;
        }
    }
    if (objIdx >= g_mapPlaneCount - 4 && g_simObjects[objIdx].speed < 100) {
        (g_simObjects[objIdx].flags.w) &= AIRCRAFTF_PERSISTENT;
        (g_simObjects[objIdx].flags.w) |= AIRCRAFTF_PRESENT | AIRCRAFTF_RETURNING | AIRCRAFTF_TAKEOFF;
    }
}

/* Low on fuel: head for the nearest enemy airfield. */
static void returnToBase(int16 objIdx) {
    int16 best, scanIdx, range;

    g_simObjects[objIdx].flags.b[0] |= AIRCRAFTF_RETURNING;
    best = 0x7fff;
    for (scanIdx = 3; scanIdx < g_firstBaseIndex; scanIdx++) {
        if ((g_mapTargets[scanIdx].flags & (TARGETF_AIRFIELD | TARGETF_NEUTRAL)) == TARGETF_AIRFIELD) {
            range = (int16)rangeApprox(g_simObjects[objIdx].posX - g_mapTargets[scanIdx].mapX,
                                       g_simObjects[objIdx].posY - g_mapTargets[scanIdx].mapY);
            if (range < best) {
                g_simObjects[objIdx].objType = scanIdx;
                best = range;
            }
        }
    }
}

static void updateFlyingObject(int16 objIdx) {
    struct Destination dest;
    enum ObjectGoal goal;
    int16 deltaX, deltaY, bearing, range, pitchCmd, rollCmd, fireOffset;
    uint8 flags;

    goal = chooseDestination(objIdx, &dest);
    deltaX = (int16)(dest.x - g_simObjects[objIdx].posX);
    deltaY = (int16)(dest.y - g_simObjects[objIdx].posY);
    bearing = computeBearing(deltaX, (int16)(-deltaY));
    range = (int16)rangeApprox(deltaX, deltaY);
    pitchCmd = computeBearing((int16)((dest.z - g_simObjects[objIdx].alt) >> 5), range);
    pitchCmd = clampRange(pitchCmd, -0x2000, 0x1000);
    if (goal == GOAL_ATTACK && (uint16)range < 0x600) {
        g_activeThreatCount++;
        if ((uint16)range < 0x400 && !(frameTick & 3) &&
            abs((int16)(g_simObjects[objIdx].heading.w - bearing)) < 0x800 &&
            abs(g_simObjects[objIdx].pitch - pitchCmd) < 0x800) {
            fireObjectGun(objIdx);
        }
        chooseManoeuvre(objIdx, bearing, &pitchCmd, &rollCmd);
    } else {
        rollCmd = (int16)(clampRange(bearing - g_simObjects[objIdx].heading.w, -0x3000, 0x3000) << 1);
        if (goal == GOAL_ATTACK && g_difficulty + 1 <= g_enemyAircraftCount) {
            rollCmd = 0x3000;
        }
    }
    if (goal == GOAL_ATTACK && (g_mapTargets[g_landingBaseIndex].flags & TARGETF_FRIENDLY) && g_friendlyBaseDistance < 0x780) {
        rollCmd = 0x3000;
    }

    steerObject(objIdx, pitchCmd, rollCmd);
    moveObject(objIdx);

    if ((uint16)range < 0x10 && goal == GOAL_BASE) {
        if ((g_simObjects[objIdx].flags.w) & AIRCRAFTF_APPROACH) {
            (g_simObjects[objIdx].flags.w) |= AIRCRAFTF_LANDED;
        } else {
            (g_simObjects[objIdx].flags.w) |= AIRCRAFTF_APPROACH;
        }
    }
    if ((g_simObjects[objIdx].flags.w) & AIRCRAFTF_LANDED) {
        rollOutObject(objIdx);
    }

    if (--g_simObjects[objIdx].timer == 0) {
        returnToBase(objIdx);
    }

    flags = g_simObjects[objIdx].flags.b[0];
    fireOffset = (int16)((((uint8)objIdx & 8) >> 3) + (objIdx & 7) * 2);
    if ((flags & AIRCRAFTF_PRESENT) && !(flags & AIRCRAFTF_SHOT_DOWN) &&
        frameTick % (g_frameRateScaling << 4) == fireOffset * g_frameRateScaling) {
        fireAirThreat(objIdx);
    }
}

/* Launch a grounded aircraft from an airfield within its range of the alert. */
static void scrambleObject(int16 objIdx) {
    int16 tgtIdx, deltaX, deltaY, range, acRange;

    if (((uint8)objIdx & 7) != (((uint8)(g_missionTick >> 4)) & 7)) return;
    if (objIdx >= g_mapPlaneCount - 4 || objIdx == 0) return;
    if (224 / (g_difficulty + 2) >= g_missionTick - g_lastSpawnTick) return;

    tgtIdx = (int16)randomRange(g_firstBaseIndex);
    if (g_threatActiveTimer == 0 && !(g_simObjects[objIdx].flags.b[0] & AIRCRAFTF_PATROL)) return;
    if ((g_mapTargets[tgtIdx].flags & (TARGETF_AIRFIELD | TARGETF_DESTROYED | TARGETF_NEUTRAL)) != TARGETF_AIRFIELD) return;
    if (g_simObjects[objIdx].spec != g_mapTargets[tgtIdx].alertLevel) return;
    if (g_difficulty * 2 < g_enemyAircraftCount) return;

    deltaX = (int16)(g_threatRefX - g_mapTargets[tgtIdx].mapX);
    deltaY = (int16)(g_threatRefY - g_mapTargets[tgtIdx].mapY);
    range = (uint16)rangeApprox(deltaX, deltaY) >> 6;
    acRange = aircraftTypes[g_threatSpec].range;
    if ((uint16)(acRange / 2) > (uint16)range) {
        g_lastSpawnTick = g_missionTick;
        spawnEnemyAircraft(objIdx, tgtIdx);
        scheduleEventCheck(objIdx + VIEWOBJ_AIRCRAFT, 2);
    }
}

void updateObjects(void) {
    int16 objIdx;

    if ((frameTick & 1) == 0 && g_smokeSourceIdx == -1) {
        g_particles[(frameTick >> 1) & 7].posX = 0;
    }

    bulletTracks[((frameTick >> 2) & 3) + g_bulletTrackCount].posX = 0;

    g_enemyAircraftCount = g_activeThreatCount;
    g_activeThreatCount = 0;
    for (objIdx = 0; objIdx < g_mapPlaneCount; objIdx++) {
        if (g_simObjects[objIdx].flags.b[0] & AIRCRAFTF_IN_USE) {
            g_threatSpec = g_simObjects[objIdx].spec;
            if ((g_simObjects[objIdx].flags.b[0] & AIRCRAFTF_PRESENT) && g_simObjects[objIdx].speed != 0) {
                updateFlyingObject(objIdx);
            } else {
                scrambleObject(objIdx);
            }
        }
    }
}
