#ifndef F15_SE2_EGMISSION
#define F15_SE2_EGMISSION
/* Per-mission EGAME state (defined in egdata.c), grouped by subsystem.
 *
 * The member initializers are the values a mission starts with:
 * resetMissionRuntimeState() (egmain.c) assigns a fresh struct to each group.
 * Don't put handles or loaded assets here.
 *
 * The names below each struct refer to its members, so code shared with the
 * reconstruction keeps its variable names. */
#include "inttype.h"
#include "struct.h"
#include "egtypes.h"

#define DYN_TILE_ENTRY_MAX 94

/* Mission progress and pacing. */
struct MissionState {
    int16 gameStartup = 0;
    uint8 missionDoneSignal[2] = {};
    int16 eventCount = 0;
    int16 missionFrameTick = 0;
    uint16 frameRateAccum = 0;
    int16 timeAccelMode = 1; /* 2 = accelerated time */
};
extern struct MissionState g_mission;
inline constexpr int16 &gameStartup = g_mission.gameStartup;
inline constexpr uint8 (&missionDoneSignal)[2] = g_mission.missionDoneSignal;
inline constexpr int16 &eventCount = g_mission.eventCount;
inline constexpr int16 &missionFrameTick = g_mission.missionFrameTick;
inline constexpr uint16 &frameRateAccum = g_mission.frameRateAccum;
inline constexpr int16 &timeAccelMode = g_mission.timeAccelMode;

/* The player's aircraft. The first sim step reads speed, ground height and the
 * collision flag before it computes them. */
struct PlayerState {
    /* 16-bit word-degree angles: arithmetic must wrap at 16 bits (e.g. 0x10000 - roll,
       -head). Keep these int16 so assignments wrap on store as the DOS build did.
       ourPitch matters too: arcsine() returns 0xc000 (=-90deg) when vertical;
       as int that reads +49152 and breaks abs()/signed compares (eject, high-gee). */
    int16 ourHeading = 0;
    int16 ourPitch = 0;
    int16 ourRoll = 0;
    /* True altitude, clamped to groundAltitude..60000. */
    unsigned int altitude = 0;
    /* altitude compressed: 1:1 up to 0x2000, half scale up to 0x4000, quarter
       scale above. */
    int16 scaledAltitude = 0;
    int16 surfaceGroundHeight = 0;
    int16 currentSpeedKnots = 0;
    int16 ownAircraftFlags = 0;
    int16 gearAutoRaiseArmed = 1;
    int16 shotFiredFlag = 0;
    int16 playerHitReceivedFlag = 0;
    int16 arrestingWireSnagged = 0;
    /* 0 until the pilot ejects, then it counts up each step */
    int16 ejected = 0;
    int16 ejectPending = 0;
    int16 demoMode = 0;
    int16 autopilotAltitude = 0;
    char viewInSolidFlag = 0;
};
extern struct PlayerState g_player;
inline constexpr int16 &ourHeading = g_player.ourHeading;
inline constexpr int16 &ourPitch = g_player.ourPitch;
inline constexpr int16 &ourRoll = g_player.ourRoll;
inline constexpr unsigned int &altitude = g_player.altitude;
inline constexpr int16 &scaledAltitude = g_player.scaledAltitude;
inline constexpr int16 &surfaceGroundHeight = g_player.surfaceGroundHeight;
inline constexpr int16 &currentSpeedKnots = g_player.currentSpeedKnots;
inline constexpr int16 &ownAircraftFlags = g_player.ownAircraftFlags;
inline constexpr int16 &gearAutoRaiseArmed = g_player.gearAutoRaiseArmed;
inline constexpr int16 &shotFiredFlag = g_player.shotFiredFlag;
inline constexpr int16 &playerHitReceivedFlag = g_player.playerHitReceivedFlag;
inline constexpr int16 &arrestingWireSnagged = g_player.arrestingWireSnagged;
inline constexpr int16 &ejected = g_player.ejected;
inline constexpr int16 &g_ejectPending = g_player.ejectPending;
inline constexpr int16 &demoMode = g_player.demoMode;
inline constexpr int16 &autopilotAltitude = g_player.autopilotAltitude;
inline constexpr char &viewInSolidFlag = g_player.viewInSolidFlag;

/* Landing sequence and resupply. */
struct LandingState {
    int16 inLandingCorridor = 1;
    int16 landingDoneFlag = 1;
    int16 landingTimer = 0;
    int16 autoLandingActive = 0;
    int16 deckCounter = 0;
    int16 resupplyCount = 1;
};
extern struct LandingState g_landing;
inline constexpr int16 &inLandingCorridor = g_landing.inLandingCorridor;
inline constexpr int16 &landingDoneFlag = g_landing.landingDoneFlag;
inline constexpr int16 &landingTimer = g_landing.landingTimer;
inline constexpr int16 &autoLandingActive = g_landing.autoLandingActive;
inline constexpr int16 &deckCounter = g_landing.deckCounter;
inline constexpr int16 &resupplyCount = g_landing.resupplyCount;

/* Short-lived things in the world: missiles, tracers, decoys, smoke, wreck,
 * destroyed buildings. */
struct WorldEffectState {
    /* Missiles in flight, see PROJECTILE_ENEMY_COUNT */
    struct Projectile projectiles[12] = {};
    /* Gun rounds in flight: bulletEntryCount of the player's, then 4 of the enemies'. */
    struct BulletTrack tracerTrailList[20] = {};
    /* Flares, chaff and decoys that are out. A slot is free when its ttl is 0. */
    struct Decoy decoys[4] = {};
    /* Ring of short-lived markers in the world: smoke trails, sparks of hits, flight markers */
    struct Particle particles[8] = {};
    int16 smokeParticleSlot = 0;
    /* Model/shape LOD cache. eg3dmap appends entries with memcpy (tileItemsUsed is
       the live count) and scans backwards for a key match. */
    struct DynTileOverride addedTileList[DYN_TILE_ENTRY_MAX] = {};
    int16 tileItemsUsed = 0;
    int16 render3DTiles = 1;
    int detonationAnimTimer = 0;
    int16 shotDownPlaneX = 0;
    int16 shotDownPlaneY = 0;
    int16 shotDownPlaneHeight = 0;
    int16 debrisClimbRate = 0;
    int16 firedMissileSlot = 0;
    int16 lastProjectileHitTimeLeft = 0;
    int16 bombTargetIdx = 0;
    int16 destroyedCueDeadline = 0;
};
extern struct WorldEffectState g_worldEffects;
inline constexpr struct Projectile (&projectiles)[12] = g_worldEffects.projectiles;
inline constexpr struct BulletTrack (&tracerTrailList)[20] = g_worldEffects.tracerTrailList;
inline constexpr struct Decoy (&decoys)[4] = g_worldEffects.decoys;
inline constexpr struct Particle (&particles)[8] = g_worldEffects.particles;
inline constexpr int16 &smokeParticleSlot = g_worldEffects.smokeParticleSlot;
inline constexpr struct DynTileOverride (&addedTileList)[DYN_TILE_ENTRY_MAX] = g_worldEffects.addedTileList;
inline constexpr int16 &tileItemsUsed = g_worldEffects.tileItemsUsed;
inline constexpr int16 &render3DTiles = g_worldEffects.render3DTiles;
inline constexpr int &detonationAnimTimer = g_worldEffects.detonationAnimTimer;
inline constexpr int16 &shotDownPlaneX = g_worldEffects.shotDownPlaneX;
inline constexpr int16 &shotDownPlaneY = g_worldEffects.shotDownPlaneY;
inline constexpr int16 &shotDownPlaneHeight = g_worldEffects.shotDownPlaneHeight;
inline constexpr int16 &debrisClimbRate = g_worldEffects.debrisClimbRate;
inline constexpr int16 &firedMissileSlot = g_worldEffects.firedMissileSlot;
inline constexpr int16 &lastProjectileHitTimeLeft = g_worldEffects.lastProjectileHitTimeLeft;
inline constexpr int16 &bombTargetIdx = g_worldEffects.bombTargetIdx;
inline constexpr int16 &destroyedCueDeadline = g_worldEffects.destroyedCueDeadline;

/* Threats and the threat scope. */
struct ThreatState {
    /* Compared against missionFrameTick, so the two reset together. */
    int16 lastSpawnTick = 0;
    int16 pursuerCount = 0;
    int16 pursuersNear = 0;
    /* Escorts and AWACS only react to an alert while alertTimer is above this */
    int16 escortsAlertTimerFloor = 0;
    int16 radarPingColor = 0;
    int16 arcLabelTarget = 0;
    int16 siteIsRadar = 0;
    int16 scopePingDist = 0;
    int16 scopeArcStartEdge = 0;
    int16 scopeArcEndsAt = 0;
    int arcLineColor = 0;
};
extern struct ThreatState g_threats;
inline constexpr int16 &lastSpawnTick = g_threats.lastSpawnTick;
inline constexpr int16 &pursuerCount = g_threats.pursuerCount;
inline constexpr int16 &pursuersNear = g_threats.pursuersNear;
inline constexpr int16 &escortsAlertTimerFloor = g_threats.escortsAlertTimerFloor;
inline constexpr int16 &radarPingColor = g_threats.radarPingColor;
inline constexpr int16 &arcLabelTarget = g_threats.arcLabelTarget;
inline constexpr int16 &siteIsRadar = g_threats.siteIsRadar;
inline constexpr int16 &scopePingDist = g_threats.scopePingDist;
inline constexpr int16 &scopeArcStartEdge = g_threats.scopeArcStartEdge;
inline constexpr int16 &scopeArcEndsAt = g_threats.scopeArcEndsAt;
inline constexpr int &arcLineColor = g_threats.arcLineColor;

/* Target locks and seeker. */
struct TargetingState {
    int16 airTargetLock = -1;
    int16 groundTargetLock = -1;
    int16 lockHeldFlag = 0;
    int16 autoLockPauseFrames = 0;
    int16 missileSeekerCirclePosX = 0;
    int16 missileSeekerCirclePosY = 0;
    int16 trackedTargetIsKilled = 0;
    int16 targetPanelShown = 0;
    int16 targetPanelWasShown = 0;
};
extern struct TargetingState g_targeting;
inline constexpr int16 &airTargetLock = g_targeting.airTargetLock;
inline constexpr int16 &groundTargetLock = g_targeting.groundTargetLock;
inline constexpr int16 &lockHeldFlag = g_targeting.lockHeldFlag;
inline constexpr int16 &autoLockPauseFrames = g_targeting.autoLockPauseFrames;
inline constexpr int16 &missileSeekerCirclePosX = g_targeting.missileSeekerCirclePosX;
inline constexpr int16 &missileSeekerCirclePosY = g_targeting.missileSeekerCirclePosY;
inline constexpr int16 &trackedTargetIsKilled = g_targeting.trackedTargetIsKilled;
inline constexpr int16 &targetPanelShown = g_targeting.targetPanelShown;
inline constexpr int16 &targetPanelWasShown = g_targeting.targetPanelWasShown;

/* Camera and director. */
struct CameraState {
    ViewMode curViewNo = VIEW_COCKPIT;
    ViewMode prevCameraViewKind = VIEW_COCKPIT;
    int directorMode = 0;
    int16 directorEventDeadline = -1;
    int16 externalCamDist = 4;
    int16 viewTargetRef = 0;
    /* Camera/view replay snapshot ring. */
    struct ViewSnapshot oldSnapshotsRing[16] = {};
};
extern struct CameraState g_camera;
inline constexpr ViewMode &curViewNo = g_camera.curViewNo;
inline constexpr ViewMode &prevCameraViewKind = g_camera.prevCameraViewKind;
inline constexpr int &directorMode = g_camera.directorMode;
inline constexpr int16 &directorEventDeadline = g_camera.directorEventDeadline;
inline constexpr int16 &externalCamDist = g_camera.externalCamDist;
inline constexpr int16 &viewTargetRef = g_camera.viewTargetRef;
inline constexpr struct ViewSnapshot (&oldSnapshotsRing)[16] = g_camera.oldSnapshotsRing;

/* Cockpit panels and messages. loadFlightAssets() picks the palette from nightMode, and
 * the viewport height has to match cockpitVisible and CameraState::prevCameraViewKind. */
struct CockpitState {
    int16 nightMode = 0;
    int16 cockpitVisible = 1;
    int16 rightPanelState = 0;
    int16 weaponMarkerSel = 0;
    /* Countdowns until the messages disappear */
    int16 topMessageTimer = 0;
    int16 bottomMessageTimer = 0;
    /* The message at the top of the view, set by showTopMessage(). hudMsgShown is the one at the bottom, set by
     * showBottomMessage() */
    char viewMessageText[80] = {};
};
extern struct CockpitState g_cockpit;
inline constexpr int16 &nightMode = g_cockpit.nightMode;
inline constexpr int16 &cockpitVisible = g_cockpit.cockpitVisible;
inline constexpr int16 &rightPanelState = g_cockpit.rightPanelState;
inline constexpr int16 &weaponMarkerSel = g_cockpit.weaponMarkerSel;
inline constexpr int16 &topMessageTimer = g_cockpit.topMessageTimer;
inline constexpr int16 &bottomMessageTimer = g_cockpit.bottomMessageTimer;
inline constexpr char (&viewMessageText)[80] = g_cockpit.viewMessageText;

#endif
