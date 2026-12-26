#ifndef F15_SE2_EGMISSION
#define F15_SE2_EGMISSION
/* Per-mission EGAME state (defined in egdata.c), grouped by subsystem.
 *
 * The member initializers are the values a mission starts with:
 * resetMissionRuntimeState() (egmain.c) assigns a fresh struct to each group.
 * Don't put handles or loaded assets here.
 *
 * The g_* names below each struct refer to its members, so code shared with the
 * reconstruction keeps its variable names. */
#include "inttype.h"
#include "struct.h"
#include "egtypes.h"

#define DYN_TILE_ENTRY_MAX 94

/* Mission progress and pacing. */
struct MissionState {
    int16 initPhase = 0;
    uint8 missionEndedFlag[2] = {};
    int16 eventLogCount = 0;
    int16 missionTick = 0;
    uint16 frameRateAccum = 0;
    int16 slowMotionMode = 1; /* 2 = accelerated time */
};
extern struct MissionState g_mission;
inline constexpr int16 &g_initPhase = g_mission.initPhase;
inline constexpr uint8 (&g_missionEndedFlag)[2] = g_mission.missionEndedFlag;
inline constexpr int16 &g_eventLogCount = g_mission.eventLogCount;
inline constexpr int16 &g_missionTick = g_mission.missionTick;
inline constexpr uint16 &g_frameRateAccum = g_mission.frameRateAccum;
inline constexpr int16 &g_slowMotionMode = g_mission.slowMotionMode;

/* The player's aircraft. The first sim step reads speed, ground height and the
 * collision flag before it computes them. */
struct PlayerState {
    /* 16-bit word-degree angles: arithmetic must wrap at 16 bits (e.g. 0x10000 - roll,
       -head). Keep these int16 so assignments wrap on store as the DOS build did.
       ourPitch matters too: valueToAngle() returns 0xc000 (=-90deg) when vertical;
       as int that reads +49152 and breaks abs()/signed compares (eject, high-gee). */
    int16 ourHead = 0;
    int16 ourPitch = 0;
    int16 ourRoll = 0;
    /* True altitude, clamped to groundAltitude..60000. */
    unsigned int altitude = 0;
    /* altitude compressed: 1:1 up to 0x2000, half scale up to 0x4000, quarter
       scale above. */
    int16 playerViewAlt = 0;
    int16 groundAltitude = 0;
    int16 knots = 0;
    int16 playerPlaneFlags = 0;
    int16 gearDownArmed = 1;
    int16 gunFiredFlag = 0;
    int16 damageTakenFlag = 0;
    int16 autoCrashDive = 0;
    int16 ejectState = 0;
    int16 ejectPending = 0;
    int16 autopilotEngaged = 0;
    int16 autopilotAltitude = 0;
    int16 joyCalibTimer = 0;
    char savedPosVisible = 0;
};
extern struct PlayerState g_player;
inline constexpr int16 &g_ourHead = g_player.ourHead;
inline constexpr int16 &g_ourPitch = g_player.ourPitch;
inline constexpr int16 &g_ourRoll = g_player.ourRoll;
inline constexpr unsigned int &g_altitude = g_player.altitude;
inline constexpr int16 &g_playerViewAlt = g_player.playerViewAlt;
inline constexpr int16 &g_groundAltitude = g_player.groundAltitude;
inline constexpr int16 &g_knots = g_player.knots;
inline constexpr int16 &g_playerPlaneFlags = g_player.playerPlaneFlags;
inline constexpr int16 &g_gearDownArmed = g_player.gearDownArmed;
inline constexpr int16 &g_gunFiredFlag = g_player.gunFiredFlag;
inline constexpr int16 &g_damageTakenFlag = g_player.damageTakenFlag;
inline constexpr int16 &g_autoCrashDive = g_player.autoCrashDive;
inline constexpr int16 &g_ejectState = g_player.ejectState;
inline constexpr int16 &g_ejectPending = g_player.ejectPending;
inline constexpr int16 &g_autopilotEngaged = g_player.autopilotEngaged;
inline constexpr int16 &g_autopilotAltitude = g_player.autopilotAltitude;
inline constexpr int16 &g_joyCalibTimer = g_player.joyCalibTimer;
inline constexpr char &g_savedPosVisible = g_player.savedPosVisible;

/* Landing sequence and resupply. */
struct LandingState {
    int16 inLandingCorridor = 1;
    int16 landingDoneFlag = 1;
    int16 landingTimer = 0;
    int16 autoLandingActive = 0;
    int16 deckLandingAngle = 0;
    int16 resupplyCount = 1;
};
extern struct LandingState g_landing;
inline constexpr int16 &g_inLandingCorridor = g_landing.inLandingCorridor;
inline constexpr int16 &g_landingDoneFlag = g_landing.landingDoneFlag;
inline constexpr int16 &g_landingTimer = g_landing.landingTimer;
inline constexpr int16 &g_autoLandingActive = g_landing.autoLandingActive;
inline constexpr int16 &g_deckLandingAngle = g_landing.deckLandingAngle;
inline constexpr int16 &g_resupplyCount = g_landing.resupplyCount;

/* Short-lived things in the world: missiles, tracers, decoys, smoke, wreck,
 * destroyed buildings. */
struct WorldEffectState {
    /* In-flight missiles (player rounds + threat shots). */
    struct Projectile projectiles[12] = {};
    /* 3D projectile table (player rounds + threat shots), HUD-projected. */
    struct BulletTrack bulletTracks[20] = {};
    /* Tactical-map marker slots (flare/chaff/lock markers). A slot is free when
       ttl == 0; entries are aged down by tickMessageTimers. */
    struct MapEvent mapEvents[4] = {};
    /* Ring of short-lived world effect markers (smoke trails, weapon-hit sparks,
       flight markers). */
    struct Particle particles[8] = {};
    int16 smokeParticleSlot = 0;
    /* Model/shape LOD cache. eg3dmap appends entries with memcpy (tileEntryCount is
       the live count) and scans backwards for a key match. */
    struct DynTileOverride dynTileEntries[DYN_TILE_ENTRY_MAX] = {};
    int16 tileEntryCount = 0;
    int16 render3DTiles = 1;
    int hitEffectTimer = 0;
    int16 wreckX = 0;
    int16 wreckY = 0;
    int16 wreckAlt = 0;
    int16 wreckFallVel = 0;
    int16 lastMissileSlot = 0;
    int16 savedSamTtl = 0;
    int16 loftTargetIdx = 0;
    int16 destroyedCueDeadline = 0;
};
extern struct WorldEffectState g_worldEffects;
inline constexpr struct Projectile (&g_projectiles)[12] = g_worldEffects.projectiles;
inline constexpr struct BulletTrack (&bulletTracks)[20] = g_worldEffects.bulletTracks;
inline constexpr struct MapEvent (&mapEvents)[4] = g_worldEffects.mapEvents;
inline constexpr struct Particle (&g_particles)[8] = g_worldEffects.particles;
inline constexpr int16 &g_smokeParticleSlot = g_worldEffects.smokeParticleSlot;
inline constexpr struct DynTileOverride (&g_dynTileEntries)[DYN_TILE_ENTRY_MAX] = g_worldEffects.dynTileEntries;
inline constexpr int16 &g_tileEntryCount = g_worldEffects.tileEntryCount;
inline constexpr int16 &g_render3DTiles = g_worldEffects.render3DTiles;
inline constexpr int &g_hitEffectTimer = g_worldEffects.hitEffectTimer;
inline constexpr int16 &g_wreckX = g_worldEffects.wreckX;
inline constexpr int16 &g_wreckY = g_worldEffects.wreckY;
inline constexpr int16 &g_wreckAlt = g_worldEffects.wreckAlt;
inline constexpr int16 &g_wreckFallVel = g_worldEffects.wreckFallVel;
inline constexpr int16 &g_lastMissileSlot = g_worldEffects.lastMissileSlot;
inline constexpr int16 &g_savedSamTtl = g_worldEffects.savedSamTtl;
inline constexpr int16 &g_loftTargetIdx = g_worldEffects.loftTargetIdx;
inline constexpr int16 &g_destroyedCueDeadline = g_worldEffects.destroyedCueDeadline;

/* Threats and the threat scope. */
struct ThreatState {
    /* Compared against missionTick, so the two reset together. */
    int16 lastSpawnTick = 0;
    int16 activeThreatCount = 0;
    int16 enemyAircraftCount = 0;
    int16 enemyAlertFlag = 0;
    int16 threatDisplayTtl = 0;
    int16 threatToneLevel = 0;
    int16 threatLabelTarget = 0;
    int16 threatRadarFlag = 0;
    int16 scopeArcRange = 0;
    int16 scopeArcStart = 0;
    int16 scopeArcEnd = 0;
    int scopeArcColor = 0;
};
extern struct ThreatState g_threats;
inline constexpr int16 &g_lastSpawnTick = g_threats.lastSpawnTick;
inline constexpr int16 &g_activeThreatCount = g_threats.activeThreatCount;
inline constexpr int16 &g_enemyAircraftCount = g_threats.enemyAircraftCount;
inline constexpr int16 &g_enemyAlertFlag = g_threats.enemyAlertFlag;
inline constexpr int16 &g_threatDisplayTtl = g_threats.threatDisplayTtl;
inline constexpr int16 &g_threatToneLevel = g_threats.threatToneLevel;
inline constexpr int16 &g_threatLabelTarget = g_threats.threatLabelTarget;
inline constexpr int16 &g_threatRadarFlag = g_threats.threatRadarFlag;
inline constexpr int16 &g_scopeArcRange = g_threats.scopeArcRange;
inline constexpr int16 &g_scopeArcStart = g_threats.scopeArcStart;
inline constexpr int16 &g_scopeArcEnd = g_threats.scopeArcEnd;
inline constexpr int &g_scopeArcColor = g_threats.scopeArcColor;

/* Target locks and seeker. */
struct TargetingState {
    int16 airTargetLock = -1;
    int16 groundTargetLock = -1;
    int16 aamLockActive = 0;
    int16 aamLockCooldown = 0;
    int16 aamSeekerX = 0;
    int16 aamSeekerY = 0;
    int16 lockedTargetKilled = 0;
    int16 targetVisibleNow = 0;
    int16 prevKillMarker = 0;
};
extern struct TargetingState g_targeting;
inline constexpr int16 &g_airTargetLock = g_targeting.airTargetLock;
inline constexpr int16 &g_groundTargetLock = g_targeting.groundTargetLock;
inline constexpr int16 &g_aamLockActive = g_targeting.aamLockActive;
inline constexpr int16 &g_aamLockCooldown = g_targeting.aamLockCooldown;
inline constexpr int16 &g_aamSeekerX = g_targeting.aamSeekerX;
inline constexpr int16 &g_aamSeekerY = g_targeting.aamSeekerY;
inline constexpr int16 &g_lockedTargetKilled = g_targeting.lockedTargetKilled;
inline constexpr int16 &g_targetVisibleNow = g_targeting.targetVisibleNow;
inline constexpr int16 &g_prevKillMarker = g_targeting.prevKillMarker;

/* Camera and director. */
struct CameraState {
    ViewMode viewMode = VIEW_COCKPIT;
    ViewMode lastViewKey = VIEW_COCKPIT;
    int directorMode = 0;
    int16 directorEventDeadline = -1;
    int16 externalCamDist = 4;
    int16 viewTargetObj = 0;
    /* Camera/view replay snapshot ring. */
    struct ViewSnapshot viewSnapshotRing[16] = {};
};
extern struct CameraState g_camera;
inline constexpr ViewMode &g_viewMode = g_camera.viewMode;
inline constexpr ViewMode &g_lastViewKey = g_camera.lastViewKey;
inline constexpr int &g_directorMode = g_camera.directorMode;
inline constexpr int16 &g_directorEventDeadline = g_camera.directorEventDeadline;
inline constexpr int16 &g_externalCamDist = g_camera.externalCamDist;
inline constexpr int16 &g_viewTargetObj = g_camera.viewTargetObj;
inline constexpr struct ViewSnapshot (&g_viewSnapshotRing)[16] = g_camera.viewSnapshotRing;

/* Cockpit panels and messages. drawCockpit() picks the palette from nightMode, and
 * the viewport height has to match hudVisible and CameraState::lastViewKey. */
struct CockpitState {
    int16 nightMode = 0;
    int16 hudVisible = 1;
    int16 activePanelMode = 0;
    int16 weaponMarkerSel = 0;
    /* tacmap blink/dwell countdown timers. */
    int16 hudMsgTimer = 0;
    int16 dirMsgTimer = 0;
    char tempString[80] = {};
};
extern struct CockpitState g_cockpit;
inline constexpr int16 &g_nightMode = g_cockpit.nightMode;
inline constexpr int16 &g_hudVisible = g_cockpit.hudVisible;
inline constexpr int16 &g_activePanelMode = g_cockpit.activePanelMode;
inline constexpr int16 &g_weaponMarkerSel = g_cockpit.weaponMarkerSel;
inline constexpr int16 &g_hudMsgTimer = g_cockpit.hudMsgTimer;
inline constexpr int16 &g_dirMsgTimer = g_cockpit.dirMsgTimer;
inline constexpr char (&tempString)[80] = g_cockpit.tempString;

#endif
