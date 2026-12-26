// EGAME combat/flight gameplay behavior tests (LINK_CORE + headless).
//
// Exercises the real threat/combat/target/flight/keys logic against the linked
// core library. Scoped to functions whose behavior is observable through game
// state (threat scoring, SAM acquisition, target/mission bookkeeping, replay
// log, director scheduling, wreck physics, timing/LOD math).
#include "egdata.h"
#include "egflight.h"
#include "egkeys.h"
#include "egmath.h"
#include "inttype.h"
#include "struct.h"
#include "comm.h"
#include "headless.h"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

extern int16 computeThreatRangeBearing(int16 threatX, int16 threatY, int16 threatAlt, int16 threatType,
                                     int16 *outBearing, int16 *outRange);
extern int16 computeThreatScore(void);
extern void updateThreatAlert(void);
extern int samCanAcquireTarget(int slot, int targetX, int targetY, int targetAlt, int mode);
extern int16 markTargetReached(int16 targetIdx);
extern void appendMapEvent(int16 eventType, int16 eventArg);
extern void scheduleTimedEvent(ViewMode viewMode, int16 delay);
extern void scheduleEventCheck(int16 eventObjIdx, uint16 priority);
extern void placeString(int16 waypointIdx);
extern void finalizeMission(int outcome);
extern void buildRangeString(int16 rangeRaw);
extern void applyGravityFall(void);
extern void tickMessageTimers(void);
extern void resetSimObjectLocks(void);
extern void recalcTimeScale(void);
extern void exitSlowMotion(void);
extern void setupLodDistances(void);
extern int rangeApprox(int deltaX, int deltaY);
extern void resetMissionRuntimeState(void);

namespace {

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(1);
    }
}

// Reset only the state the focused tests read/write. (DOS zero-inited EGAME BSS
// per mission; the merged process does not, so each case starts from a clean
// slate.)
void resetGameplayState() {
    std::memset(g_mapTargets, 0, sizeof(g_mapTargets));
    std::memset(g_projectiles, 0, sizeof(struct Projectile) * 12);
    std::memset(g_targetSlots, 0, sizeof(struct TargetSlot) * 2);
    std::memset(mapEvents, 0, sizeof(struct MapEvent) * 4);
    std::memset(&g_replayLog, 0, sizeof(g_replayLog));
    strBuf[0] = '\0';
    g_playerMapX = g_playerMapY = 0;
    g_playerViewAlt = 0;
    g_ourHead = 0;
    g_frameRateScaling = 60;
    g_difficulty = 0;
    g_difficultyTier = 0;
    g_threatSiteCount = 0;
    g_firstBaseIndex = 0;
    g_playerPlaneFlags = 0;
    waypointIndex = 0;
    g_acqRange = 0;
    g_acqAimY = 0;
    g_eventLogCount = 0;
    g_directorMode = 0;
    g_directorEventDeadline = -1;
    g_viewMode = VIEW_COCKPIT;
    g_viewTargetObj = 0;
    frameTick = 0;
    g_ejectState = 0;
    g_missionEndedFlag[0] = 0;
    g_bombDamageMask = 0;
    g_gunHits = 0;
    g_finalThreatScore = 0;
    g_resupplyCount = 0;
    g_missionTick = 0;
    g_threatActiveTimer = 0;
    g_threatTimerInit = 0;
    g_threatDisplayTtl = 0;
    g_threatRefX = g_threatRefY = g_threatRefZ = g_threatRefHead = 0;
    g_wreckAlt = 0;
    g_wreckFallVel = 0;
    g_slowMotionMode = 0;
    g_frameSyncWait = 0;
    g_bulletTrackCount = 0;
    g_detailLevel = 0;
    g_lodDistBase = 0x800;
    g_lodDistScale = 0x1000;
    g_lodDistNear = 0;
    g_lodDistFar = 0;
    g_trackedEnemyIdx = 0;
}

// Per-mission globals that a new sortie must find at their initialisers.
struct MissionGlobal {
    const char *name;
    void *data;
    size_t size;
    std::vector<unsigned char> initial;
};

#define MISSION_GLOBAL(var) {#var, &var, sizeof(var), {}}
std::vector<MissionGlobal> g_missionGlobals = {
    MISSION_GLOBAL(g_projectiles),
    MISSION_GLOBAL(bulletTracks),
    MISSION_GLOBAL(mapEvents),
    MISSION_GLOBAL(g_particles),
    MISSION_GLOBAL(g_dynTileEntries),
    MISSION_GLOBAL(g_tileEntryCount),
    MISSION_GLOBAL(g_render3DTiles),
    MISSION_GLOBAL(g_smokeParticleSlot),
    MISSION_GLOBAL(g_hitEffectTimer),
    MISSION_GLOBAL(g_wreckX),
    MISSION_GLOBAL(g_wreckY),
    MISSION_GLOBAL(g_wreckAlt),
    MISSION_GLOBAL(g_wreckFallVel),
    MISSION_GLOBAL(g_lastMissileSlot),
    MISSION_GLOBAL(g_savedSamTtl),
    MISSION_GLOBAL(g_loftTargetIdx),
    MISSION_GLOBAL(g_missionTick),
    MISSION_GLOBAL(g_lastSpawnTick),
    MISSION_GLOBAL(g_activeThreatCount),
    MISSION_GLOBAL(g_enemyAircraftCount),
    MISSION_GLOBAL(g_enemyAlertFlag),
    MISSION_GLOBAL(g_threatDisplayTtl),
    MISSION_GLOBAL(g_threatToneLevel),
    MISSION_GLOBAL(g_threatLabelTarget),
    MISSION_GLOBAL(g_threatRadarFlag),
    MISSION_GLOBAL(g_scopeArcRange),
    MISSION_GLOBAL(g_scopeArcStart),
    MISSION_GLOBAL(g_scopeArcEnd),
    MISSION_GLOBAL(g_scopeArcColor),
    MISSION_GLOBAL(g_ourHead),
    MISSION_GLOBAL(g_ourPitch),
    MISSION_GLOBAL(g_ourRoll),
    MISSION_GLOBAL(g_altitude),
    MISSION_GLOBAL(g_playerViewAlt),
    MISSION_GLOBAL(g_groundAltitude),
    MISSION_GLOBAL(g_knots),
    MISSION_GLOBAL(g_savedPosVisible),
    MISSION_GLOBAL(g_gearDownArmed),
    MISSION_GLOBAL(g_gunFiredFlag),
    MISSION_GLOBAL(g_autoCrashDive),
    MISSION_GLOBAL(g_deckLandingAngle),
    MISSION_GLOBAL(g_damageTakenFlag),
    MISSION_GLOBAL(g_destroyedCueDeadline),
    MISSION_GLOBAL(g_joyCalibTimer),
    MISSION_GLOBAL(g_frameRateAccum),
    MISSION_GLOBAL(g_airTargetLock),
    MISSION_GLOBAL(g_groundTargetLock),
    MISSION_GLOBAL(g_aamLockActive),
    MISSION_GLOBAL(g_aamLockCooldown),
    MISSION_GLOBAL(g_aamSeekerX),
    MISSION_GLOBAL(g_aamSeekerY),
    MISSION_GLOBAL(g_lockedTargetKilled),
    MISSION_GLOBAL(g_targetVisibleNow),
    MISSION_GLOBAL(g_prevKillMarker),
    MISSION_GLOBAL(g_nightMode),
    MISSION_GLOBAL(g_hudVisible),
    MISSION_GLOBAL(g_lastViewKey),
    MISSION_GLOBAL(g_externalCamDist),
    MISSION_GLOBAL(g_viewTargetObj),
    MISSION_GLOBAL(g_viewSnapshotRing),
    MISSION_GLOBAL(g_activePanelMode),
    MISSION_GLOBAL(g_weaponMarkerSel),
    {"g_pageFront[8]", &g_pageFront[8], sizeof(g_pageFront[8]), {}},
};
#undef MISSION_GLOBAL

void captureMissionGlobals() {
    for (MissionGlobal &global : g_missionGlobals) {
        const unsigned char *bytes = static_cast<const unsigned char *>(global.data);
        global.initial.assign(bytes, bytes + global.size);
    }
}

void dirtyMissionGlobals() {
    for (MissionGlobal &global : g_missionGlobals)
        std::memset(global.data, 0x5a, global.size);
}

void requireMissionGlobalsInitial() {
    for (const MissionGlobal &global : g_missionGlobals) {
        const std::string message = std::string("mission reset restores ") + global.name;
        require(std::memcmp(global.data, global.initial.data(), global.size) == 0, message.c_str());
    }
}

} // namespace

int main() {
    captureMissionGlobals(); // before anything has run
    test_headless_init();

    // --- Tracking-camera fine-coordinate conversion ------------------------
    // These values are from a blackbox frame that formerly flipped vertically:
    // target Y is world-space, while g_playerWorldY is renderer-inverted. Mixing them
    // also overflowed computeBearing's int16 input and produced a near-180 pitch.
    int16 cameraHeading = 0;
    int16 cameraPitch = 0;
    computeTrackingCameraAngles(612536, 311380, 2111,
                                614019, 737929, 1513,
                                &cameraHeading, &cameraPitch);
    require(cameraHeading == computeBearing(-1483, -733),
            "tracking camera converts inverted view Y before computing heading");
    require(cameraPitch == -computeBearing(598, 1849),
            "tracking camera preserves the fine altitude/range ratio");
    require(cameraPitch > -0x4000 && cameraPitch < 0x4000,
            "tracking camera pitch does not trigger a false 180-degree flip");
    require(computeBearing32(0x20000, 0x10000) ==
                computeBearing(0x2000, 0x1000),
            "computeBearing32 equally scales vectors that exceed int16");

    // An object at the player while the tracked target is far away: the unclamped
    // scale is 0x10000. The bearing is far off the view, so nothing is drawn.
    g_playerWorldX = g_playerWorldY = 0;
    g_playerViewAlt = 0;
    g_trkRange = 0x800;
    g_trkBearing = g_trkPitch = 0;
    drawTargetView(0, 10, 0, 0, 0, 0, 0, 0, 0);
    require(g_trkScale == 0x100, "drawTargetView clamps a close object's scale to the maximum");
    require(rangeApprox32(-0x20000, -0x10000) == 0x28000,
            "rangeApprox32 preserves full-width negative deltas");
    require(rangeApprox32(-0x10000, -0x20000) == 0x28000,
            "rangeApprox32 covers either component as the major axis");
    // --- Native process mission boundary (egmain) ---------------------------
    // A crashed sortie can leave landingTimer armed because normal airborne
    // flight sets it to one. The original loaded a fresh EGAME executable for
    // the next sortie; the merged native process must reproduce those globals.
    struct GameComm *previousCommData = commData;
    struct Game *previousGameData = gameData;
    struct GameComm handoffComm = {};
    struct Game handoffGame = {};
    std::strcpy(handoffGame.pilotName, "Selected pilot");
    handoffGame.pilotIdx = 3;
    handoffGame.difficulty = 2;
    handoffGame.theater = 4;
    handoffGame.missionReady = 1;
    handoffGame.isCampaignMission = 1;
    handoffGame.rand = 12345;
    handoffComm.trainingFlag = 1;
    handoffComm.weaponType[0] = 7;
    handoffComm.weaponCount[0] = 4;
    commData = &handoffComm;
    gameData = &handoffGame;
    const struct GameComm expectedComm = handoffComm;
    const struct Game expectedGame = handoffGame;

    g_initPhase = 2;
    g_missionEndedFlag[0] = g_missionEndedFlag[1] = 1;
    g_eventLogCount = 9;
    g_ejectState = 1;
    g_ejectPending = 1;
    g_slowMotionMode = 2;
    g_playerPlaneFlags = 0x1000;
    g_autopilotEngaged = 1;
    g_autopilotAltitude = 1200;
    g_inLandingCorridor = 0;
    g_landingDoneFlag = 0;
    g_landingTimer = 1;
    g_autoLandingActive = 1;
    g_resupplyCount = 4;
    g_hudMsgTimer = 30;
    g_dirMsgTimer = 30;
    std::strcpy(tempString, "Weapons replenished");
    g_viewMode = VIEW_EXT_FOLLOW;
    g_directorMode = 2;
    g_directorEventDeadline = 3000;
    g_tacmapIndicators[7] = g_tacmapIndicators[12] =
        g_tacmapIndicators[17] = g_tacmapIndicators[22] = 10;

    dirtyMissionGlobals();
    resetMissionRuntimeState();
    requireMissionGlobalsInitial();

    require(g_initPhase == 0,
            "mission reset re-arms EGAME initialization");
    require(g_landingTimer == 0 && g_landingDoneFlag == 1 &&
                g_inLandingCorridor == 1 && g_autoLandingActive == 0,
            "mission reset disarms the previous sortie's landing sequence");
    require(g_resupplyCount == 1 && g_hudMsgTimer == 0 &&
                g_dirMsgTimer == 0 && tempString[0] == '\0',
            "mission reset clears stale resupply counters and HUD messages");
    require(g_ejectState == 0 && g_ejectPending == 0 && g_eventLogCount == 0,
            "mission reset clears previous outcome state");
    require(g_slowMotionMode == 1 && g_playerPlaneFlags == 0 &&
                g_autopilotEngaged == 0 && g_autopilotAltitude == 0,
            "mission reset clears acceleration, training, and autopilot state");
    require(g_missionEndedFlag[0] == 0 && g_missionEndedFlag[1] == 0 &&
                g_viewMode == VIEW_COCKPIT && g_directorMode == 0 &&
                g_directorEventDeadline == -1,
            "mission reset starts the next sortie in the cockpit");
    require(g_tacmapIndicators[7] == 3 && g_tacmapIndicators[12] == 3 &&
                g_tacmapIndicators[17] == 3 && g_tacmapIndicators[22] == 3,
            "mission reset restores cockpit indicator base colors");
    require(std::memcmp(&handoffComm, &expectedComm, sizeof(handoffComm)) == 0 &&
                std::memcmp(&handoffGame, &expectedGame, sizeof(handoffGame)) == 0,
            "mission reset preserves selected pilot and mission metadata");
    commData = previousCommData;
    gameData = previousGameData;

    // --- Threat range/bearing/score (egthreat) ------------------------------
    // Score is altitude-weighted; range is rangeApprox in km units (>>6);
    // bearing uses inverted map Y. Golden values pin the scoring formula.
    resetGameplayState();
    g_playerMapX = 0x2000;
    g_playerMapY = 0x3000;
    g_playerViewAlt = 0x1000;
    g_difficulty = 1;
    int16 bearing = 0;
    int16 range = 0;
    const int threatType = 4; // SA-10: lethality 320, dangerTier 7
    const int score = computeThreatRangeBearing(0x1C00, 0x3400, 123, threatType, &bearing, &range);
    require(range == (rangeApprox(0x0400, -0x0400) >> 6),
            "computeThreatRangeBearing stores rangeApprox distance in km units");
    require((uint16)bearing == (uint16)computeBearing(0x0400, 0x0400),
            "computeThreatRangeBearing stores bearing with inverted map Y");
    require(score == 240,
            "computeThreatRangeBearing preserves altitude-weighted threat score");
    require(computeThreatRangeBearing(0, 0, 0, 0, &bearing, &range) == 0,
            "computeThreatRangeBearing ignores empty threat type");
    require(computeThreatRangeBearing(0, 0, 0, -1, &bearing, &range) == 0,
            "computeThreatRangeBearing ignores sentinel threat type");

    resetGameplayState();
    g_difficulty = 2;
    g_threatSiteCount = 4;
    g_mapTargets[0].active = 2; // SA-5
    g_mapTargets[1].active = 0; // empty slot, skipped
    g_mapTargets[2].active = 4; // SA-10
    g_mapTargets[3].active = 7; // SA-13
    require(computeThreatScore() == 2,
            "computeThreatScore sums only active slots with original divisors");

    // --- updateThreatAlert reference copy + alert clamp (egthreat) -----------
    resetGameplayState();
    g_threatTimerInit = 42;
    g_playerMapX = 0x1234;
    g_playerMapY = 0x2345;
    g_playerViewAlt = 0x3456;
    g_ourHead = 0x6789;
    g_firstBaseIndex = 1;
    g_mapTargets[0].active = 1;
    g_mapTargets[0].alertLevel = 300; // above the 255 cap
    updateThreatAlert();
    require(g_threatActiveTimer == 42, "updateThreatAlert arms the active timer");
    require(g_threatRefX == 0x1234 && g_threatRefY == 0x2345,
            "updateThreatAlert takes the player position when no map event is live");
    require(g_threatRefZ == 0x3456 && g_threatRefHead == 0x6789,
            "updateThreatAlert copies player altitude and heading");
    require(g_mapTargets[0].alertLevel == 255,
            "updateThreatAlert clamps active alert levels to the max");
    mapEvents[0].ttl = 1;
    mapEvents[0].mapX = 0x1111;
    mapEvents[0].mapY = 0x2222;
    updateThreatAlert();
    require(g_threatRefX == 0x1111 && g_threatRefY == 0x2222,
            "updateThreatAlert takes the map-event position when one is live");

    // --- samCanAcquireTarget (egcombat) -------------------------------------
    resetGameplayState();
    g_projectiles[0].mapX = 1000;
    g_projectiles[0].mapY = 1000;
    g_projectiles[0].speed = 200;
    g_projectiles[0].heading = 0x4000;
    g_frameRateScaling = 40;
    require(samCanAcquireTarget(0, 1100, 1000, 0, 0) == 1,
            "samCanAcquireTarget succeeds when projectile reaches target this frame");
    require(g_acqRange == rangeApprox(100, 0),
            "samCanAcquireTarget stores acquisition range");

    resetGameplayState();
    g_projectiles[0].mapX = 1000;
    g_projectiles[0].mapY = 1000;
    g_projectiles[0].speed = 10;
    g_projectiles[0].heading = 0;
    g_projectiles[0].ttl = 1000;
    g_frameRateScaling = 20;
    require(samCanAcquireTarget(0, 1100, 3000, 0, 1) == 0,
            "samCanAcquireTarget rejects targets outside the turn cone");
    require(g_projectiles[0].ttl == (g_frameRateScaling << 4),
            "samCanAcquireTarget clamps far off-boresight SAM ttl for active slots");

    resetGameplayState();
    g_projectiles[0].mapX = 1000;
    g_projectiles[0].mapY = 1000;
    g_projectiles[0].speed = 10;
    g_projectiles[0].heading = 0;
    g_ourHead = 0x8000;
    g_frameRateScaling = 20;
    require(samCanAcquireTarget(0, 3000, 1000, 0, 0) == 0,
            "samCanAcquireTarget mode 0 requires the forward-heading cone");

    resetGameplayState();
    g_projectiles[0].mapX = 1000;
    g_projectiles[0].mapY = 1000;
    g_projectiles[0].speed = 1;
    g_projectiles[0].heading = static_cast<int16>(0x8000);
    g_ourHead = 0;
    g_frameRateScaling = 20;
    require(samCanAcquireTarget(0, 1000, 3000, 0, 0) == 1,
            "samCanAcquireTarget mode 0 preserves original int16 abs(-32768) heading seam");

    resetGameplayState();
    g_projectiles[0].mapX = 1000;
    g_projectiles[0].mapY = 1000;
    g_projectiles[0].speed = 1;
    g_projectiles[0].heading = static_cast<int16>(0x8000);
    g_ourHead = 0;
    g_frameRateScaling = 20;
    require(samCanAcquireTarget(0, 1000, -1000, 0, 1) == 1,
            "samCanAcquireTarget preserves original int16 abs(-32768) acquisition seam");

    // --- markTargetReached (egcombat) ---------------------------------------
    resetGameplayState();
    g_targetSlots[0].state = 2;
    require(markTargetReached(0) == 1, "markTargetReached accepts primary target first hit");
    require((g_playerPlaneFlags & 0x4000) != 0, "markTargetReached sets primary target flag");
    require(waypointIndex == 2, "markTargetReached advances primary waypoint");
    require(std::strcmp(strBuf, "Primary target") == 0, "markTargetReached writes primary message");
    require(markTargetReached(0) == 0, "markTargetReached rejects repeated primary hit");
    g_targetSlots[1].state = 2;
    require(markTargetReached(1) == 1, "markTargetReached accepts secondary target hit");
    require((g_playerPlaneFlags & 0x2000) != 0, "markTargetReached sets secondary target flag");
    require(waypointIndex == 3, "markTargetReached moves to exit waypoint after both hits");
    require(std::strcmp(strBuf, "Second. target") == 0, "markTargetReached writes secondary message");

    resetGameplayState();
    g_targetSlots[0].state = 4; // terminal lock state -> emits replay event
    require(markTargetReached(0) == 1 && g_eventLogCount == 1 &&
                g_replayLog.events[0].type == 0x8b,
            "markTargetReached appends the primary replay event for terminal states");
    resetGameplayState();
    g_targetSlots[1].state = 3;
    require(markTargetReached(1) == 1 && g_eventLogCount == 1 &&
                g_replayLog.events[0].type == 0x4b,
            "markTargetReached appends the secondary replay event for terminal states");

    // --- appendMapEvent replay log (egframe) --------------------------------
    resetGameplayState();
    g_missionTick = 1234;
    g_playerMapX = 0x1234;
    g_playerMapY = 0x5678;
    appendMapEvent(6, 42);
    require(g_eventLogCount == 1, "appendMapEvent increments the replay-log count");
    require(g_replayLog.events[0].coord == g_missionTick &&
                g_replayLog.events[0].screenX == (uint8)((unsigned)g_playerMapX >> 7) &&
                g_replayLog.events[0].screenY == (uint8)((unsigned)g_playerMapY >> 7) &&
                g_replayLog.events[0].type == 6 && g_replayLog.events[0].arg == 42,
            "appendMapEvent stores tick, map screen coords, type, and arg");
    require(g_replayLog.events[1].type == 0, "appendMapEvent writes a terminator event");
    g_eventLogCount = 255;
    g_replayLog.events[255].type = 77;
    appendMapEvent(1, 2);
    require(g_eventLogCount == 255 && g_replayLog.events[255].type == 77,
            "appendMapEvent ignores events once the log is full");

    // --- director event scheduling (egframe) --------------------------------
    resetGameplayState();
    g_frameRateScaling = 20;
    frameTick = 100;
    scheduleTimedEvent((ViewMode)0x77, 4);
    require(g_viewMode == VIEW_COCKPIT && g_directorEventDeadline == -1,
            "scheduleTimedEvent ignores requests when director mode is off");
    g_directorMode = 2;
    scheduleTimedEvent((ViewMode)0x77, 4);
    require(g_viewMode == (ViewMode)0x77 && g_directorEventDeadline == 180,
            "scheduleTimedEvent stores key and frame-rate-scaled deadline");
    g_directorEventDeadline = -1;
    scheduleEventCheck((ViewMode)0x55, 3);
    require(g_viewTargetObj == 0 && g_directorEventDeadline == -1,
            "scheduleEventCheck rejects priorities above director mode");
    scheduleEventCheck((ViewMode)0x55, 2);
    require(g_viewTargetObj == 0x55 && g_viewMode == (ViewMode)0x89 &&
                g_directorEventDeadline == frameTick + 4 * g_frameRateScaling,
            "scheduleEventCheck schedules a mode-2 director event");
    g_directorMode = 1;
    g_directorEventDeadline = -1;
    scheduleEventCheck(0x66, 1);
    require(g_viewTargetObj == 0x66 &&
                g_directorEventDeadline == frameTick + 3 * g_frameRateScaling,
            "scheduleEventCheck schedules a mode-1 director event with shorter delay");
    const int pendingDeadline = g_directorEventDeadline;
    scheduleEventCheck(0x77, 1);
    require(g_viewTargetObj == 0x66 && g_directorEventDeadline == pendingDeadline,
            "scheduleEventCheck ignores requests while a director event is pending");

    // --- placeString target-name compose + truncation (egframe) -------------
    resetGameplayState();
    g_targetNameTable[2] = const_cast<char *>("Long Primary Radar Site");
    g_targetNameTable[3] = const_cast<char *>("Coastal Airbase");
    g_mapTargets[1].nameIndex = 2;
    g_mapTargets[1].placeIndex = 3;
    placeString(1);
    require(std::strcmp(strBuf, "Long Primary Radar Site .") == 0,
            "placeString joins the target names and cuts long strings to 25 characters");

    // --- finalizeMission debrief handoff (egframe) --------------------------
    // Regression guard for the fixed byte-offset poke bug: worldX/worldY (which
    // enbrief.c reads for the debrief map grid) must survive, not get clobbered.
    struct GameComm comm = {};
    struct Game game = {};
    commData = &comm;
    gameData = &game;
    resetGameplayState();
    comm = {};
    g_playerMapX = 0x1234;
    g_playerMapY = 0x5678;
    g_bombDamageMask = 0x1357;
    g_gunHits = 0x2468;
    g_finalThreatScore = 77;
    g_resupplyCount = 5;
    finalizeMission(0);
    require(g_missionEndedFlag[0] == 1 && comm.bailoutSurvived == 0 && comm.landingType == 3,
            "finalizeMission records a safe-landing outcome");
    require(comm.worldX == (uint16)g_playerMapX && comm.worldY == (uint16)g_playerMapY,
            "finalizeMission preserves the player end position for the debrief grid");
    require(comm.weaponCount[0] == g_finalThreatScore && comm.weaponCount[1] == g_resupplyCount,
            "finalizeMission stores threat/resupply counters in weaponCount slots");
    require(comm.gunHits == g_gunHits, "finalizeMission stores the gun-hit count");
    require(g_eventLogCount == 1 && g_replayLog.events[0].type == 8,
            "finalizeMission appends the mission-end replay event");

    resetGameplayState();
    comm = {};
    finalizeMission(2);
    require(comm.landingType == 1 && comm.bailoutSurvived == 2,
            "finalizeMission records a crash for a nonzero non-eject result");

    resetGameplayState();
    comm = {};
    g_ejectState = 1;
    finalizeMission(0);
    require(comm.landingType == 2 && comm.bailoutSurvived == 0,
            "finalizeMission records an ejected landing type when eject is active");
    resetGameplayState();
    comm = {};
    g_ejectState = 1;
    finalizeMission(1);
    require(g_missionEndedFlag[0] == 0 && comm.landingType == 0 && g_eventLogCount == 0,
            "finalizeMission ignores nonzero outcomes after ejection started");

    // --- buildRangeString km fraction (egtarget) ----------------------------
    resetGameplayState();
    buildRangeString((12 << 6) + 40); // (40*2)/13 == 6
    require(std::strcmp(strBuf, "Range 12.6 km") == 0,
            "buildRangeString preserves the integer km fraction conversion");

    // --- applyGravityFall wreck physics (egframe) ---------------------------
    resetGameplayState();
    g_wreckAlt = 1000;
    g_wreckFallVel = 0;
    applyGravityFall();
    require(g_wreckAlt == 988 && g_wreckFallVel == -12,
            "applyGravityFall accelerates the wreck downward while above ground");
    applyGravityFall();
    applyGravityFall();
    require(g_wreckFallVel == -24,
            "applyGravityFall clamps to terminal fall velocity");
    g_wreckAlt = 0;
    const int16 fellVel = g_wreckFallVel;
    applyGravityFall();
    require(g_wreckAlt == 0 && g_wreckFallVel == fellVel,
            "applyGravityFall ignores wrecks already at ground level");

    // --- tickMessageTimers ttl countdown (egframe) --------------------------
    resetGameplayState();
    mapEvents[0].ttl = 2;
    mapEvents[0].type = 5;
    mapEvents[1].ttl = 1;
    mapEvents[1].type = 9;
    tickMessageTimers();
    require(mapEvents[0].ttl == 1 && mapEvents[0].type == 5,
            "tickMessageTimers decrements live events");
    require(mapEvents[1].ttl == 0 && mapEvents[1].type == 0,
            "tickMessageTimers clears the event type at zero ttl");

    // --- resetSimObjectLocks (egframe) --------------------------------------
    resetGameplayState();
    g_trackedEnemyIdx = 5;
    resetSimObjectLocks();
    require(g_trackedEnemyIdx == -1, "resetSimObjectLocks clears the tracked-enemy sentinel");

    // --- recalcTimeScale / exitSlowMotion timing (egkeys) -------------------
    resetGameplayState();
    g_frameRateScaling = 60;
    g_slowMotionMode = 0;
    recalcTimeScale();
    require(g_frameSyncWait == 3 && g_frameRateScaling == 15 && g_bulletTrackCount == 16,
            "recalcTimeScale clamps frame-rate scaling and derives frame-sync wait");
    require(g_threatTimerInit == 250 * 15 && g_threatDisplayTtl == 200 * 15,
            "recalcTimeScale scales the threat timers by frame-rate scaling");

    resetGameplayState();
    g_slowMotionMode = 2;
    g_frameRateScaling = 8;
    exitSlowMotion();
    require(g_slowMotionMode == 1 && g_frameRateScaling == 8,
            "exitSlowMotion leaves ACCEL mode without touching frame-rate scaling "
            "(render/sim decouple: ACCEL scales the wall-clock step rate instead)");
    exitSlowMotion();
    require(g_slowMotionMode == 1 && g_frameRateScaling == 8,
            "exitSlowMotion is a no-op when not in mode 2");

    // --- training toggle shared-state handoff (egkeys) ----------------------
    resetGameplayState();
    comm = {};
    commData = &comm;
    keyDispatch(SCAN_ALT_T);
    require((g_playerPlaneFlags & 0x1000) != 0 && comm.trainingFlag == 1,
            "ALT+T sets the player training flag and shared debrief flag");
    keyDispatch(SCAN_ALT_T);
    require((g_playerPlaneFlags & 0x1000) == 0 && comm.trainingFlag == 0,
            "ALT+T clears the player training flag and shared debrief flag");

    // --- setupLodDistances thresholds (egkeys) ------------------------------
    resetGameplayState();
    g_detailLevel = 1;
    g_lodDistBase = 0x800;
    g_lodDistScale = 0x1000;
    setupLodDistances();
    require(g_lodDistNear == 0x1800 && g_lodDistFar == 0x2000,
            "setupLodDistances derives near/far distances from the scale/base");
    require(((int16 *)(colorLut + 0x10))[0] == 0x40 && ((int16 *)(colorLut + 0x10))[5] == 0x800,
            "setupLodDistances writes the per-LOD distance table");
    require(*(int16 *)(colorLut + 0x20) == 0x1A0A,
            "setupLodDistances writes the object-cull distance");
    // Detail level >= 4 ("extended"): no distance culling, everything keeps
    // its finest model.
    g_detailLevel = 4;
    setupLodDistances();
    require(((int16 *)(colorLut + 0x10))[0] == 0x7fff && *(int16 *)(colorLut + 0x20) == 0x7fff,
            "setupLodDistances lifts all cull distances at the extended detail level");

    std::cout << "gameplay_behavior_tests passed\n";
    return 0;
}
