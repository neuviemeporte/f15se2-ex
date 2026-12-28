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

extern int16 computeDetectionRange(int16 threatX, int16 threatY, int16 threatAlt, int16 threatType,
                                     int16 *outBearing, int16 *outRange);
extern int16 computeThreatScore(void);
extern void raiseAlert(void);
extern int projectileCanTrack(int slot, int targetX, int targetY, int targetAlt, int mode);
extern int16 markObjectiveDone(int16 targetIdx);
extern void logMissionEvent(int16 eventType, int16 eventArg);
extern void setDirectorView(ViewMode viewMode, int16 delay);
extern void directorViewObject(int16 viewObj, uint16 priority);
extern void buildTargetLabel(int16 waypointIdx);
extern void finalizeMission(int outcome);
extern void buildRangeString(int16 rangeRaw);
extern void updateWreckFall(void);
extern void tickDecoyTimers(void);
extern void recalcTimeScale(void);
extern void exitTimeAccel(void);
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
    std::memset(targetObjectTable, 0, sizeof(targetObjectTable));
    std::memset(projectiles, 0, sizeof(struct Projectile) * 12);
    std::memset(targetData, 0, sizeof(struct Target) * 2);
    std::memset(decoys, 0, sizeof(struct Decoy) * 4);
    std::memset(missionTrackRecords, 0, sizeof(missionTrackRecords));
    stringBuffer[0] = '\0';
    jetCoarsePosX = jetCoarsePosY = 0;
    scaledAltitude = 0;
    ourHeading = 0;
    framesPerSecond = 60;
    difficulty = 0;
    difficultyTier = 0;
    threatObjCount = 0;
    firstBaseIndex = 0;
    ownAircraftFlags = 0;
    waypointIndex = 0;
    acqRange = 0;
    seekerTargetBearing = 0;
    eventCount = 0;
    directorMode = 0;
    directorEventDeadline = -1;
    curViewNo = VIEW_COCKPIT;
    viewTargetRef = 0;
    frameTick = 0;
    ejected = 0;
    missionDoneSignal[0] = 0;
    playerDamageMask = 0;
    gunDamageTally = 0;
    enemyThreatRating = 0;
    resupplyCount = 0;
    missionFrameTick = 0;
    alertTimer = 0;
    alertStateFrames = 0;
    escortsAlertTimerFloor = 0;
    aimPointX = aimPointY = aimPointZ = 0;
    shotDownPlaneHeight = 0;
    debrisClimbRate = 0;
    timeAccelMode = 0;
    bulletEntryCount = 0;
    graphicsDetails = 0;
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
    MISSION_GLOBAL(projectiles),
    MISSION_GLOBAL(tracerTrailList),
    MISSION_GLOBAL(decoys),
    MISSION_GLOBAL(particles),
    MISSION_GLOBAL(addedTileList),
    MISSION_GLOBAL(tileItemsUsed),
    MISSION_GLOBAL(render3DTiles),
    MISSION_GLOBAL(smokeParticleSlot),
    MISSION_GLOBAL(detonationAnimTimer),
    MISSION_GLOBAL(shotDownPlaneX),
    MISSION_GLOBAL(shotDownPlaneY),
    MISSION_GLOBAL(shotDownPlaneHeight),
    MISSION_GLOBAL(debrisClimbRate),
    MISSION_GLOBAL(firedMissileSlot),
    MISSION_GLOBAL(lastProjectileHitTimeLeft),
    MISSION_GLOBAL(bombTargetIdx),
    MISSION_GLOBAL(missionFrameTick),
    MISSION_GLOBAL(lastSpawnTick),
    MISSION_GLOBAL(pursuerCount),
    MISSION_GLOBAL(pursuersNear),
    MISSION_GLOBAL(escortsAlertTimerFloor),
    MISSION_GLOBAL(radarPingColor),
    MISSION_GLOBAL(arcLabelTarget),
    MISSION_GLOBAL(siteIsRadar),
    MISSION_GLOBAL(scopePingDist),
    MISSION_GLOBAL(scopeArcStartEdge),
    MISSION_GLOBAL(scopeArcEndsAt),
    MISSION_GLOBAL(arcLineColor),
    MISSION_GLOBAL(ourHeading),
    MISSION_GLOBAL(ourPitch),
    MISSION_GLOBAL(ourRoll),
    MISSION_GLOBAL(altitude),
    MISSION_GLOBAL(scaledAltitude),
    MISSION_GLOBAL(surfaceGroundHeight),
    MISSION_GLOBAL(currentSpeedKnots),
    MISSION_GLOBAL(viewInSolidFlag),
    MISSION_GLOBAL(gearAutoRaiseArmed),
    MISSION_GLOBAL(shotFiredFlag),
    MISSION_GLOBAL(arrestingWireSnagged),
    MISSION_GLOBAL(deckCounter),
    MISSION_GLOBAL(playerHitReceivedFlag),
    MISSION_GLOBAL(destroyedCueDeadline),
    MISSION_GLOBAL(frameRateAccum),
    MISSION_GLOBAL(airTargetLock),
    MISSION_GLOBAL(groundTargetLock),
    MISSION_GLOBAL(lockHeldFlag),
    MISSION_GLOBAL(autoLockPauseFrames),
    MISSION_GLOBAL(missileSeekerCirclePosX),
    MISSION_GLOBAL(missileSeekerCirclePosY),
    MISSION_GLOBAL(trackedTargetIsKilled),
    MISSION_GLOBAL(targetPanelShown),
    MISSION_GLOBAL(targetPanelWasShown),
    MISSION_GLOBAL(nightMode),
    MISSION_GLOBAL(cockpitVisible),
    MISSION_GLOBAL(prevCameraViewKind),
    MISSION_GLOBAL(externalCamDist),
    MISSION_GLOBAL(viewTargetRef),
    MISSION_GLOBAL(oldSnapshotsRing),
    MISSION_GLOBAL(rightPanelState),
    MISSION_GLOBAL(weaponMarkerSel),
    {"g_pageFront->clipBottom", &pageFront->clipBottom, sizeof(pageFront->clipBottom), {}},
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
    // target Y is world-space, while playerJetFinePosY is renderer-inverted. Mixing them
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
    playerJetFinePosX = playerJetFinePosY = 0;
    scaledAltitude = 0;
    trkRange = 0x800;
    trackBearing = trackCamPitch = 0;
    drawTargetView(0, 10, 0, 0, 0, 0, 0, 0, 0);
    require(trackZoom == 0x100, "drawTargetView clamps a close object's scale to the maximum");
    require(rangeApprox32(-0x20000, -0x10000) == 0x28000,
            "rangeApprox32 preserves full-width negative deltas");
    require(rangeApprox32(-0x10000, -0x20000) == 0x28000,
            "rangeApprox32 covers either component as the major axis");
    // --- Native process mission boundary (egmain) ---------------------------
    // A crashed sortie can leave landingTimer armed because normal airborne
    // flight sets it to one. The original loaded a fresh EGAME executable for
    // the next sortie; the merged native process must reproduce those globals.
    struct GameComm *previousCommData = commonInfo;
    struct Game *previousGameData = gameVars;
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
    commonInfo = &handoffComm;
    gameVars = &handoffGame;
    const struct GameComm expectedComm = handoffComm;
    const struct Game expectedGame = handoffGame;

    gameStartup = 2;
    missionDoneSignal[0] = missionDoneSignal[1] = 1;
    eventCount = 9;
    ejected = 1;
    g_ejectPending = 1;
    timeAccelMode = 2;
    ownAircraftFlags = 0x1000;
    demoMode = 1;
    autopilotAltitude = 1200;
    inLandingCorridor = 0;
    landingDoneFlag = 0;
    landingTimer = 1;
    autoLandingActive = 1;
    resupplyCount = 4;
    topMessageTimer = 30;
    bottomMessageTimer = 30;
    std::strcpy(viewMessageText, "Weapons replenished");
    curViewNo = VIEW_EXT_FOLLOW;
    directorMode = 2;
    directorEventDeadline = 3000;
    panelIndicators[LAMP_RADAR_MISSILE].color = panelIndicators[LAMP_HEAT_MISSILE].color =
        panelIndicators[LAMP_BRAKES].color = panelIndicators[LAMP_GEAR].color = 10;

    dirtyMissionGlobals();
    resetMissionRuntimeState();
    requireMissionGlobalsInitial();

    require(gameStartup == 0,
            "mission reset re-arms EGAME initialization");
    require(landingTimer == 0 && landingDoneFlag == 1 &&
                inLandingCorridor == 1 && autoLandingActive == 0,
            "mission reset disarms the previous sortie's landing sequence");
    require(resupplyCount == 1 && topMessageTimer == 0 &&
                bottomMessageTimer == 0 && viewMessageText[0] == '\0',
            "mission reset clears stale resupply counters and HUD messages");
    require(ejected == 0 && g_ejectPending == 0 && eventCount == 0,
            "mission reset clears previous outcome state");
    require(timeAccelMode == 1 && ownAircraftFlags == 0 &&
                demoMode == 0 && autopilotAltitude == 0,
            "mission reset clears acceleration, training, and autopilot state");
    require(missionDoneSignal[0] == 0 && missionDoneSignal[1] == 0 &&
                curViewNo == VIEW_COCKPIT && directorMode == 0 &&
                directorEventDeadline == -1,
            "mission reset starts the next sortie in the cockpit");
    require(panelIndicators[LAMP_RADAR_MISSILE].color == 3 && panelIndicators[LAMP_HEAT_MISSILE].color == 3 &&
                panelIndicators[LAMP_BRAKES].color == 3 && panelIndicators[LAMP_GEAR].color == 3,
            "mission reset restores cockpit indicator base colors");
    require(std::memcmp(&handoffComm, &expectedComm, sizeof(handoffComm)) == 0 &&
                std::memcmp(&handoffGame, &expectedGame, sizeof(handoffGame)) == 0,
            "mission reset preserves selected pilot and mission metadata");
    commonInfo = previousCommData;
    gameVars = previousGameData;

    // --- Threat range/bearing/score (egthreat) ------------------------------
    // Score is altitude-weighted; range is rangeApprox in km units (>>6);
    // bearing uses inverted map Y. Golden values pin the scoring formula.
    resetGameplayState();
    jetCoarsePosX = 0x2000;
    jetCoarsePosY = 0x3000;
    scaledAltitude = 0x1000;
    difficulty = 1;
    int16 bearing = 0;
    int16 range = 0;
    const int threatType = 4; // SA-10: lethality 320, dangerTier 7
    const int score = computeDetectionRange(0x1C00, 0x3400, 123, threatType, &bearing, &range);
    require(range == (rangeApprox(0x0400, -0x0400) >> 6),
            "computeDetectionRange stores rangeApprox distance in km units");
    require((uint16)bearing == (uint16)computeBearing(0x0400, 0x0400),
            "computeDetectionRange stores bearing with inverted map Y");
    require(score == 240,
            "computeDetectionRange preserves altitude-weighted threat score");
    require(computeDetectionRange(0, 0, 0, 0, &bearing, &range) == 0,
            "computeDetectionRange ignores empty threat type");
    require(computeDetectionRange(0, 0, 0, -1, &bearing, &range) == 0,
            "computeDetectionRange ignores sentinel threat type");

    resetGameplayState();
    difficulty = 2;
    threatObjCount = 4;
    targetObjectTable[0].threatType = 2; // SA-5
    targetObjectTable[1].threatType = 0; // empty slot, skipped
    targetObjectTable[2].threatType = 4; // SA-10
    targetObjectTable[3].threatType = 7; // SA-13
    require(computeThreatScore() == 2,
            "computeThreatScore sums only active slots with original divisors");

    // --- raiseAlert reference copy + alert clamp (egthreat) -----------
    resetGameplayState();
    alertStateFrames = 42;
    jetCoarsePosX = 0x1234;
    jetCoarsePosY = 0x2345;
    scaledAltitude = 0x3456;
    firstBaseIndex = 1;
    targetObjectTable[0].threatType = 1;
    targetObjectTable[0].alertLevel = 300; // above the 255 cap
    raiseAlert();
    require(alertTimer == 42, "raiseAlert arms the active timer");
    require(aimPointX == 0x1234 && aimPointY == 0x2345,
            "raiseAlert takes the player position when no decoy is live");
    require(aimPointZ == 0x3456,
            "raiseAlert copies player altitude");
    require(targetObjectTable[0].alertLevel == 255,
            "raiseAlert clamps active alert levels to the max");
    decoys[0].ttl = 1;
    decoys[0].mapX = 0x1111;
    decoys[0].mapY = 0x2222;
    raiseAlert();
    require(aimPointX == 0x1111 && aimPointY == 0x2222,
            "raiseAlert takes the decoy position when one is live");

    // --- projectileCanTrack (egcombat) -------------------------------------
    resetGameplayState();
    projectiles[0].mapX = 1000;
    projectiles[0].mapY = 1000;
    projectiles[0].speed = 200;
    projectiles[0].heading = 0x4000;
    framesPerSecond = 40;
    require(projectileCanTrack(0, 1100, 1000, 0, 0) == 1,
            "projectileCanTrack succeeds when projectile reaches target this frame");
    require(acqRange == rangeApprox(100, 0),
            "projectileCanTrack stores acquisition range");

    resetGameplayState();
    projectiles[0].mapX = 1000;
    projectiles[0].mapY = 1000;
    projectiles[0].speed = 10;
    projectiles[0].heading = 0;
    projectiles[0].ttl = 1000;
    framesPerSecond = 20;
    require(projectileCanTrack(0, 1100, 3000, 0, 1) == 0,
            "projectileCanTrack rejects targets outside the turn cone");
    require(projectiles[0].ttl == (framesPerSecond << 4),
            "projectileCanTrack clamps far off-boresight SAM ttl for active slots");

    resetGameplayState();
    projectiles[0].mapX = 1000;
    projectiles[0].mapY = 1000;
    projectiles[0].speed = 10;
    projectiles[0].heading = 0;
    ourHeading = 0x8000;
    framesPerSecond = 20;
    require(projectileCanTrack(0, 3000, 1000, 0, 0) == 0,
            "projectileCanTrack mode 0 requires the forward-heading cone");

    resetGameplayState();
    projectiles[0].mapX = 1000;
    projectiles[0].mapY = 1000;
    projectiles[0].speed = 1;
    projectiles[0].heading = static_cast<int16>(0x8000);
    ourHeading = 0;
    framesPerSecond = 20;
    require(projectileCanTrack(0, 1000, 3000, 0, 0) == 1,
            "projectileCanTrack mode 0 preserves original int16 abs(-32768) heading seam");

    resetGameplayState();
    projectiles[0].mapX = 1000;
    projectiles[0].mapY = 1000;
    projectiles[0].speed = 1;
    projectiles[0].heading = static_cast<int16>(0x8000);
    ourHeading = 0;
    framesPerSecond = 20;
    require(projectileCanTrack(0, 1000, -1000, 0, 1) == 1,
            "projectileCanTrack preserves original int16 abs(-32768) acquisition seam");

    // --- markObjectiveDone (egcombat) ---------------------------------------
    resetGameplayState();
    targetData[0].missionType = 2;
    require(markObjectiveDone(0) == 1, "markObjectiveDone accepts primary target first hit");
    require((ownAircraftFlags & 0x4000) != 0, "markObjectiveDone sets primary target flag");
    require(waypointIndex == 2, "markObjectiveDone advances primary waypoint");
    require(std::strcmp(stringBuffer, "Primary target") == 0, "markObjectiveDone writes primary message");
    require(markObjectiveDone(0) == 0, "markObjectiveDone rejects repeated primary hit");
    targetData[1].missionType = 2;
    require(markObjectiveDone(1) == 1, "markObjectiveDone accepts secondary target hit");
    require((ownAircraftFlags & 0x2000) != 0, "markObjectiveDone sets secondary target flag");
    require(waypointIndex == 3, "markObjectiveDone moves to exit waypoint after both hits");
    require(std::strcmp(stringBuffer, "Second. target") == 0, "markObjectiveDone writes secondary message");

    resetGameplayState();
    targetData[0].missionType = 4; // terminal lock state -> emits replay event
    require(markObjectiveDone(0) == 1 && eventCount == 1 &&
                missionTrackRecords[0].type == 0x8b,
            "markObjectiveDone appends the primary replay event for terminal states");
    resetGameplayState();
    targetData[1].missionType = 3;
    require(markObjectiveDone(1) == 1 && eventCount == 1 &&
                missionTrackRecords[0].type == 0x4b,
            "markObjectiveDone appends the secondary replay event for terminal states");

    // --- logMissionEvent replay log (egframe) --------------------------------
    resetGameplayState();
    missionFrameTick = 1234;
    jetCoarsePosX = 0x1234;
    jetCoarsePosY = 0x5678;
    logMissionEvent(6, 42);
    require(eventCount == 1, "logMissionEvent increments the replay-log count");
    require(missionTrackRecords[0].tick == missionFrameTick &&
                missionTrackRecords[0].mapCellX == (uint8)((unsigned)jetCoarsePosX >> 7) &&
                missionTrackRecords[0].mapCellY == (uint8)((unsigned)jetCoarsePosY >> 7) &&
                missionTrackRecords[0].type == 6 && missionTrackRecords[0].arg == 42,
            "logMissionEvent stores tick, map screen coords, type, and arg");
    require(missionTrackRecords[1].type == 0, "logMissionEvent writes a terminator event");
    eventCount = 255;
    missionTrackRecords[255].type = 77;
    logMissionEvent(1, 2);
    require(eventCount == 255 && missionTrackRecords[255].type == 77,
            "logMissionEvent ignores events once the log is full");

    // --- director view selection (egframe) -----------------------------------
    resetGameplayState();
    framesPerSecond = 20;
    frameTick = 100;
    setDirectorView((ViewMode)0x77, 4);
    require(curViewNo == VIEW_COCKPIT && directorEventDeadline == -1,
            "setDirectorView ignores requests when director mode is off");
    directorMode = 2;
    setDirectorView((ViewMode)0x77, 4);
    require(curViewNo == (ViewMode)0x77 && directorEventDeadline == 180,
            "setDirectorView stores the view mode and frame-rate-scaled deadline");
    directorEventDeadline = -1;
    directorViewObject((ViewMode)0x55, 3);
    require(viewTargetRef == 0 && directorEventDeadline == -1,
            "directorViewObject rejects priorities above director mode");
    directorViewObject((ViewMode)0x55, 2);
    require(viewTargetRef == 0x55 && curViewNo == (ViewMode)0x89 &&
                directorEventDeadline == frameTick + 4 * framesPerSecond,
            "directorViewObject shows the object in director mode 2");
    directorMode = 1;
    directorEventDeadline = -1;
    directorViewObject(0x66, 1);
    require(viewTargetRef == 0x66 &&
                directorEventDeadline == frameTick + 3 * framesPerSecond,
            "directorViewObject shows the object for a shorter time in director mode 1");
    const int pendingDeadline = directorEventDeadline;
    directorViewObject(0x77, 1);
    require(viewTargetRef == 0x66 && directorEventDeadline == pendingDeadline,
            "directorViewObject ignores requests while a director view is showing");

    // --- buildTargetLabel target-name compose + truncation (egframe) -------------
    resetGameplayState();
    placeNames[2] = const_cast<char *>("Long Primary Radar Site");
    placeNames[3] = const_cast<char *>("Coastal Airbase");
    targetObjectTable[1].objectIdx = 2;
    targetObjectTable[1].placeIdx = 3;
    buildTargetLabel(1);
    require(std::strcmp(stringBuffer, "Long Primary Radar Site .") == 0,
            "egBuildTargetLabel joins the target names and cuts long strings to 25 characters");

    // --- finalizeMission debrief handoff (egframe) --------------------------
    // Regression guard for the fixed byte-offset poke bug: worldX/worldY (which
    // endbrui.c reads for the debrief map grid) must survive, not get clobbered.
    struct GameComm comm = {};
    struct Game game = {};
    commonInfo = &comm;
    gameVars = &game;
    resetGameplayState();
    comm = {};
    jetCoarsePosX = 0x1234;
    jetCoarsePosY = 0x5678;
    playerDamageMask = 0x1357;
    gunDamageTally = 0x2468;
    enemyThreatRating = 77;
    resupplyCount = 5;
    finalizeMission(0);
    require(missionDoneSignal[0] == 1 && comm.missionOutcome == 0 && comm.landingType == 3,
            "finalizeMission records a safe-landing outcome");
    require(comm.mapX == (uint16)jetCoarsePosX && comm.mapY == (uint16)jetCoarsePosY,
            "finalizeMission preserves the player end position for the debrief grid");
    require(comm.weaponCount[0] == enemyThreatRating && comm.weaponCount[1] == resupplyCount,
            "finalizeMission stores threat/resupply counters in weaponCount slots");
    require(comm.gunHits == gunDamageTally, "finalizeMission stores the gun-hit count");
    require(eventCount == 1 && missionTrackRecords[0].type == 8,
            "finalizeMission appends the mission-end replay event");

    resetGameplayState();
    comm = {};
    finalizeMission(2);
    require(comm.landingType == 1 && comm.missionOutcome == 2,
            "finalizeMission records a crash for a nonzero non-eject result");

    resetGameplayState();
    comm = {};
    ejected = 1;
    finalizeMission(0);
    require(comm.landingType == 2 && comm.missionOutcome == 0,
            "finalizeMission records an ejected landing type when eject is active");
    resetGameplayState();
    comm = {};
    ejected = 1;
    finalizeMission(1);
    require(missionDoneSignal[0] == 0 && comm.landingType == 0 && eventCount == 0,
            "finalizeMission ignores nonzero outcomes after ejection started");

    // --- buildRangeString km fraction (egtarget) ----------------------------
    resetGameplayState();
    buildRangeString((12 << 6) + 40); // (40*2)/13 == 6
    require(std::strcmp(stringBuffer, "Range 12.6 km") == 0,
            "buildRangeString preserves the integer km fraction conversion");

    // --- updateWreckFall wreck physics (egframe) ---------------------------
    resetGameplayState();
    shotDownPlaneHeight = 1000;
    debrisClimbRate = 0;
    updateWreckFall();
    require(shotDownPlaneHeight == 988 && debrisClimbRate == -12,
            "updateWreckFall accelerates the wreck downward while above ground");
    updateWreckFall();
    updateWreckFall();
    require(debrisClimbRate == -24,
            "updateWreckFall clamps to terminal fall velocity");
    shotDownPlaneHeight = 0;
    const int16 fellVel = debrisClimbRate;
    updateWreckFall();
    require(shotDownPlaneHeight == 0 && debrisClimbRate == fellVel,
            "updateWreckFall ignores wrecks already at ground level");

    // --- tickDecoyTimers ttl countdown (egframe) ----------------------------
    resetGameplayState();
    decoys[0].ttl = 2;
    decoys[0].type = 5;
    decoys[1].ttl = 1;
    decoys[1].type = 9;
    tickDecoyTimers();
    require(decoys[0].ttl == 1 && decoys[0].type == 5,
            "tickDecoyTimers decrements live decoys");
    require(decoys[1].ttl == 0 && decoys[1].type == 0,
            "tickDecoyTimers clears the decoy type at zero ttl");

    // --- recalcTimeScale / exitTimeAccel timing (egkeys) -------------------
    resetGameplayState();
    framesPerSecond = 60;
    timeAccelMode = 0;
    recalcTimeScale();
    require(framesPerSecond == 15 && bulletEntryCount == 16,
            "recalcTimeScale clamps frame-rate scaling");
    require(alertStateFrames == 250 * 15 && escortsAlertTimerFloor == 200 * 15,
            "recalcTimeScale scales the threat timers by frame-rate scaling");

    resetGameplayState();
    timeAccelMode = 2;
    framesPerSecond = 8;
    exitTimeAccel();
    require(timeAccelMode == 1 && framesPerSecond == 8,
            "exitTimeAccel leaves ACCEL mode without touching frame-rate scaling "
            "(render/sim decouple: ACCEL scales the wall-clock step rate instead)");
    exitTimeAccel();
    require(timeAccelMode == 1 && framesPerSecond == 8,
            "exitTimeAccel is a no-op when not in mode 2");

    // --- training toggle shared-state handoff (egkeys) ----------------------
    resetGameplayState();
    comm = {};
    commonInfo = &comm;
    handleControls(SCAN_ALT_T);
    require((ownAircraftFlags & 0x1000) != 0 && comm.trainingFlag == 1,
            "ALT+T sets the player training flag and shared debrief flag");
    handleControls(SCAN_ALT_T);
    require((ownAircraftFlags & 0x1000) == 0 && comm.trainingFlag == 1,
            "ALT+T clears the player training flag but the mission stays unscored");

    // --- setupLodDistances thresholds (egkeys) ------------------------------
    resetGameplayState();
    graphicsDetails = 1;
    setupLodDistances();
    require(lodDistances[6] == 0xC00 && lodDistances[7] == 0x1000,
            "setupLodDistances derives the last two distances from the ones before");
    require(lodDistances[0] == 0x40 && lodDistances[5] == 0x800,
            "setupLodDistances writes the per-LOD distance table");
    require(cullDistances[0] == 0x1A0A,
            "setupLodDistances writes the object-cull distance");
    // Detail level >= 4 ("extended"): no distance culling, everything keeps
    // its finest model.
    graphicsDetails = 4;
    setupLodDistances();
    require(lodDistances[0] == 0x7fff && lodDistances[7] == 0x7fff && cullDistances[0] == 0x7fff,
            "setupLodDistances lifts all cull distances at the extended detail level");

    std::cout << "gameplay_behavior_tests passed\n";
    return 0;
}
