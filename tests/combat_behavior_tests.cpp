// EGAME combat outcome tests (LINK_CORE + headless).
//
// Sets up a small engagement in the real game state, runs the real combat code
// and checks the outcome: who was hit, what was logged, what the HUD reports.
// Expected values come from upstream/main's egcombat.c/egthreat.c and the weapon tables,
// except where a case says it covers a deliberate port divergence.
#include "comm.h"
#include "egdata.h"
#include "egflight.h"
#include "egmath.h"
#include "egtarget.h"
#include "egthreat.h"
#include "gfx_impl.h"
#include "inttype.h"
#include "struct.h"
#include "headless.h"

#include <cstdlib>
#include <cstring>
#include <iostream>

extern void fireMissile();
extern void fireAirThreat(int16 objIdx);
extern void spawnEnemyAircraft(int16 slot, int16 objType);
extern void updateThreatTargeting(void);
extern void destroyAircraft(int16 objIdx);
extern void destroyGroundTarget(int16 targetIdx);
extern void bombTarget(void);
extern void fireGroundThreat(int16 targetIdx);
extern void updateThreatSites();
extern void updateObjects(void);
extern void updateFrame(void);

namespace {

const int RATE = 8; // sim steps per second

// sams[] indices
const int SAM_SA2 = 1;
const int SAM_AA6 = 18;
const int SAM_AIM9 = 23;
const int SAM_FREEFALL = 30;

// missiles[] indices
const int WPN_SIDEWINDER = 0;
const int WPN_MAVERICK = 5;
const int WPN_ROCKEYE = 7;
const int WPN_SLICK = 9;

const int FIRST_PLAYER_SLOT = 8;
const int LAST_PLAYER_SLOT = 11;

const int OBJ_IN_FLIGHT = 0x2;
const int OBJ_DESTROYED = 0x20;
const int GROUND_DESTROYED = 0x80;

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << " (hud: \"" << tempString << "\")\n";
        std::exit(1);
    }
}

void resetCombatState() {
    static char emptyName[] = "";
    static char targetName[] = "Depot";
    for (int i = 0; i < 100; ++i) {
        g_targetNameTable[i] = emptyName;
    }
    g_targetNameTable[1] = targetName;

    std::memset(g_mapTargets, 0, sizeof(g_mapTargets));
    std::memset(g_projectiles, 0, sizeof(struct Projectile) * 12);
    std::memset(g_simObjects, 0, sizeof(struct SimObject) * 20);
    std::memset(g_targetSlots, 0, sizeof(struct TargetSlot) * 2);
    std::memset(mapEvents, 0, sizeof(struct MapEvent) * 4);
    std::memset(&g_replayLog, 0, sizeof(g_replayLog));
    for (int i = 0; i < 19; ++i) {
        aircraftTypes[i].killCount = 0;
    }
    g_eventLogCount = 0;
    strBuf[0] = tempString[0] = string_3C04A[0] = '\0';

    g_frameRateScaling = RATE;
    frameTick = 0;
    g_difficulty = 1;
    g_difficultyTier = 0;
    g_playerPlaneFlags = 0;
    waypointIndex = 0;

    g_playerMapX = 0x4000;
    g_playerMapY = 0x4000;
    g_playerViewAlt = 5000;
    g_playerWorldX = (int32)0x4000 << 5;
    g_playerWorldY = (int32)0x4000 << 5;
    g_ourHead = g_ourPitch = g_ourRoll = 0;
    g_velocity = 20 << 11;

    // No panels are drawn: outcomes are read from game state only.
    g_hudVisible = 0;
    g_mapMode = 1;
    g_activePanelMode = 0;

    g_inLandingCorridor = 0;
    g_ejectState = 0;
    g_autopilotEngaged = 0;
    g_directorMode = 0;
    g_directorEventDeadline = -1;
    g_viewTargetObj = 0;
    g_airTargetLock = g_groundTargetLock = g_padlockAircraft = -1;
    g_currentWeaponType = 0;
    g_lockedTargetKilled = 0;
    g_loftTargetIdx = 0;
    g_mapPlaneCount = 0;
    g_mapTargetCount = 0;
    g_firstBaseIndex = 0;
    g_enemyAirRemaining = g_enemyGroundRemaining = 5;
    g_enemyAircraftCount = 0;
    g_enemyAlertFlag = 0;
    g_takeoffNorthDir = 1;
    g_bombDamageMask = 0;
    g_gunHits = 0;
    g_damageTakenFlag = 0;
    g_hitEffectTimer = 0;
    g_tileEntryCount = 0;

    std::memset(bulletTracks, 0, sizeof(struct BulletTrack) * 20);
    g_bulletTrackCount = 8;
    g_missionTick = 100;
    g_lastSpawnTick = 0;
    g_threatActiveTimer = 0;
    g_threatTimerInit = 250 * RATE;
    g_threatDisplayTtl = 200 * RATE;
    g_friendlyBaseDistance = 0x7000;
    g_landingBaseIndex = 0;
    g_activeThreatCount = 0;
    g_threatSiteCount = 0;
    g_threatScopeRange = 0;
    g_scopeSweepTimer = -1;
    g_smokeSourceIdx = -1;
    std::memset(g_particles, 0, sizeof(struct Particle) * 8);
    g_wreckAlt = 0;
    g_viewMode = VIEW_COCKPIT;
}

void loadWeapon(int weaponIdx, int ammo) {
    missileSpecIndex = 0;
    missleSpec[0].weaponIdx = weaponIdx;
    missleSpec[0].ammo = ammo;
}

void placeAircraft(int idx, int mapX, int mapY, int alt) {
    struct SimObject &obj = g_simObjects[idx];
    obj.posX = mapX;
    obj.posY = mapY;
    obj.worldX = (int32)mapX << 5;
    obj.worldY = (int32)mapY << 5;
    obj.alt = alt;
    obj.speed = 10;
    obj.spec = 0; // MIG-23
    obj.flags.w = OBJ_IN_FLIGHT;
    if (g_mapPlaneCount <= idx) {
        g_mapPlaneCount = idx + 1;
    }
}

void placeGroundTarget(int idx, int mapX, int mapY) {
    g_mapTargets[idx].mapX = mapX;
    g_mapTargets[idx].mapY = mapY;
    g_mapTargets[idx].active = 1;
    g_mapTargets[idx].nameIndex = 1;
    if (g_mapTargetCount <= idx) {
        g_mapTargetCount = idx + 1;
    }
}

void placeProjectile(int slot, int spec, int mapX, int mapY, int alt, int speed, int heading) {
    struct Projectile &p = g_projectiles[slot];
    p.mapX = mapX;
    p.mapY = mapY;
    p.fineX = (int32)mapX << 5;
    p.fineY = (int32)mapY << 5;
    p.alt = alt;
    p.speed = speed;
    p.heading = heading;
    p.specIdx = spec;
    p.targetLock = -1;
    p.ttl = 100;
}

// Step the projectiles until the slot frees up; false if it never does.
bool flyOut(int slot) {
    for (int step = 0; step < 1200; ++step) {
        if (g_projectiles[slot].ttl == 0) {
            return true;
        }
        updateThreatTargeting();
        ++frameTick;
    }
    return false;
}

void testLaunch() {
    // --- launch state and slot allocation -----------------------------------
    resetCombatState();
    loadWeapon(WPN_SIDEWINDER, 2);
    g_ourHead = 0x1234;
    fireMissile();
    const struct Projectile &shot = g_projectiles[LAST_PLAYER_SLOT];
    require(missleSpec[0].ammo == 1, "a launch uses one round");
    require(shot.ttl == 74, "Sidewinder flight time follows lock range, speed and frame rate");
    require(shot.mapX == 0x4000 && shot.mapY == 0x4000 && shot.alt == 4980,
            "a missile starts just below the player");
    require(shot.fineX >> 5 == shot.mapX && shot.fineY >> 5 == shot.mapY,
            "the fine launch position agrees with the map position");
    require(shot.heading == 0x1234 && shot.pitch == -0x1000 && shot.speed == 20,
            "a missile inherits heading and speed and drops off the rail");
    require(shot.targetLock == -1, "an unlocked shot has no remembered target");
    require(std::strcmp(tempString, "Sidewinder fired") == 0, "a launch is announced");

    fireMissile();
    require(g_projectiles[LAST_PLAYER_SLOT - 1].ttl == 74 && missleSpec[0].ammo == 0,
            "a second launch takes the next free slot");
    fireMissile();
    require(g_projectiles[LAST_PLAYER_SLOT - 2].ttl == 0 && missleSpec[0].ammo == 0,
            "an empty station does not launch");
    require(std::strcmp(string_3C04A, "Sidewinder:0") == 0, "an empty station is reported");

    // --- inhibits ------------------------------------------------------------
    resetCombatState();
    loadWeapon(WPN_SIDEWINDER, 2);
    g_ourRoll = 0x3001;
    fireMissile();
    g_ourRoll = -0x3001;
    fireMissile();
    g_ourRoll = 0;
    g_inLandingCorridor = 1;
    fireMissile();
    g_inLandingCorridor = 0;
    g_ejectState = 1;
    fireMissile();
    g_ejectState = 0;
    require(missleSpec[0].ammo == 2 && g_projectiles[LAST_PLAYER_SLOT].ttl == 0,
            "steep bank, landing corridor and ejection inhibit launch");
    g_ourRoll = 0x3000;
    fireMissile();
    require(missleSpec[0].ammo == 1, "the bank limit itself still allows launch");

    // --- weapon-class specifics ----------------------------------------------
    resetCombatState();
    loadWeapon(WPN_MAVERICK, 1);
    g_groundTargetLock = 3;
    g_airTargetLock = 2;
    fireMissile();
    require(g_projectiles[LAST_PLAYER_SLOT].targetLock == 3,
            "a Maverick remembers the locked ground target");
    require(g_projectiles[LAST_PLAYER_SLOT].ttl == 163,
            "class 6 weapons use the shorter flight-time scale");

    // Deliberate divergence: upstream re-acquires the nearest contact instead.
    resetCombatState();
    loadWeapon(WPN_SIDEWINDER, 1);
    g_groundTargetLock = 3;
    g_airTargetLock = 2;
    fireMissile();
    require(g_projectiles[LAST_PLAYER_SLOT].targetLock == 2,
            "an air-to-air missile remembers the locked aircraft");

    resetCombatState();
    loadWeapon(WPN_ROCKEYE, 1);
    fireMissile();
    require(g_projectiles[LAST_PLAYER_SLOT].ttl == 999 &&
                g_projectiles[LAST_PLAYER_SLOT].pitch == (int16)0xc000 &&
                g_projectiles[LAST_PLAYER_SLOT].speed == 1,
            "a retarded bomb drops straight down with no range limit");
}

void testAirToAir() {
    // The target is due north, so its bearing is exactly 0.
    resetCombatState();
    loadWeapon(WPN_SIDEWINDER, 1);
    placeAircraft(0, 0x4000, 0x4000 - 0x200, 5000);
    g_simObjects[0].flags.w |= 0x800; // mission-relevant enemy
    g_airTargetLock = 0;
    g_currentWeaponType = 1;
    fireMissile();
    require(flyOut(LAST_PLAYER_SLOT), "the missile's flight ends");
    require((g_simObjects[0].flags.b[0] & OBJ_DESTROYED) != 0,
            "a Sidewinder kills a locked target due north");
    require(aircraftTypes[0].killCount == 1 && g_enemyAirRemaining == 4,
            "the kill is counted once");
    require(g_lockedTargetKilled == 1, "killing the locked target is flagged");
    require(g_eventLogCount == 1 && g_replayLog.events[0].type == 3 &&
                g_replayLog.events[0].arg == 0,
            "the kill is logged for the debrief");
    require(std::strcmp(tempString, "MIG-23 hit by AIM-9") == 0, "the kill is announced");

    // Deliberate divergence: the shot stays on the aircraft locked at launch.
    resetCombatState();
    loadWeapon(WPN_SIDEWINDER, 1);
    placeAircraft(0, 0x4000 + 0x30, 0x4000 - 0x180, 5000);
    placeAircraft(1, 0x4000, 0x4000 - 0x300, 5000);
    g_airTargetLock = 1;
    fireMissile();
    require(flyOut(LAST_PLAYER_SLOT), "the locked shot's flight ends");
    require((g_simObjects[1].flags.b[0] & OBJ_DESTROYED) != 0 &&
                (g_simObjects[0].flags.b[0] & OBJ_DESTROYED) == 0,
            "a locked shot ignores a nearer aircraft");

    resetCombatState();
    loadWeapon(WPN_SIDEWINDER, 1);
    placeAircraft(0, 0x4000, 0x4000 - 0x300, 5000);
    placeAircraft(1, 0x4000 + 0x30, 0x4000 - 0x180, 5000);
    fireMissile();
    require(flyOut(LAST_PLAYER_SLOT), "the boresight shot's flight ends");
    require((g_simObjects[1].flags.b[0] & OBJ_DESTROYED) != 0 &&
                (g_simObjects[0].flags.b[0] & OBJ_DESTROYED) == 0,
            "an unlocked shot takes the nearest aircraft");

    resetCombatState();
    loadWeapon(WPN_SIDEWINDER, 1);
    placeAircraft(0, 0x4000, 0x4000 + 0x200, 5000);
    g_airTargetLock = 0;
    fireMissile();
    require(flyOut(LAST_PLAYER_SLOT), "the missed shot's flight ends");
    require((g_simObjects[0].flags.b[0] & OBJ_DESTROYED) == 0 && g_eventLogCount == 0,
            "a target behind the launcher is not hit");
}

void testAirToGround() {
    resetCombatState();
    loadWeapon(WPN_MAVERICK, 1);
    placeGroundTarget(1, 0x4000, 0x4000 - 0x100);
    placeGroundTarget(2, 0x4000, 0x4000 - 0x200);
    g_groundTargetLock = 2;
    g_playerViewAlt = 1000;
    fireMissile();
    require(flyOut(LAST_PLAYER_SLOT), "the Maverick's flight ends");
    require((g_mapTargets[2].flags & GROUND_DESTROYED) != 0 &&
                g_mapTargets[2].active == 0,
            "a Maverick destroys the locked ground target");
    require((g_mapTargets[1].flags & GROUND_DESTROYED) == 0,
            "a Maverick flies past an unlocked target");
    require(std::strcmp(tempString, "Depot hit by AGM-65") == 0, "the hit is announced");

    // --- free-fall bomb impact ------------------------------------------------
    resetCombatState();
    placeGroundTarget(1, 0x4000 + 0x40, 0x4000);
    placeProjectile(FIRST_PLAYER_SLOT, SAM_FREEFALL, 0x4000, 0x4000, 10, 10, 0);
    g_projectiles[FIRST_PLAYER_SLOT].pitch = g_projectiles[FIRST_PLAYER_SLOT].targetRef = -0x3000;
    g_projectiles[FIRST_PLAYER_SLOT].weaponIdx = WPN_SLICK;
    g_loftTargetIdx = 1;
    require(flyOut(FIRST_PLAYER_SLOT), "the bomb lands");
    require((g_mapTargets[1].flags & GROUND_DESTROYED) != 0 && g_hitEffectTimer == 8,
            "a bomb landing inside the blast radius destroys its target");
    require(std::strcmp(tempString, "Depot destroyed by Slick") == 0,
            "the bomb's hit replaces the miss message");

    resetCombatState();
    placeGroundTarget(1, 0x4000 + 0x100, 0x4000);
    placeProjectile(FIRST_PLAYER_SLOT, SAM_FREEFALL, 0x4000, 0x4000, 10, 10, 0);
    g_projectiles[FIRST_PLAYER_SLOT].pitch = g_projectiles[FIRST_PLAYER_SLOT].targetRef = -0x3000;
    g_projectiles[FIRST_PLAYER_SLOT].weaponIdx = WPN_SLICK;
    g_loftTargetIdx = 1;
    require(flyOut(FIRST_PLAYER_SLOT), "the wide bomb lands");
    require((g_mapTargets[1].flags & GROUND_DESTROYED) == 0 && g_hitEffectTimer == -3,
            "a bomb landing outside the blast radius only makes a short burst");
}

void setupIncomingSam() {
    resetCombatState();
    placeProjectile(0, SAM_SA2, 0x4000, 0x4000 + 0x100, 5000, 31, 0);
    g_projectiles[0].targetRef = 1;
    g_mapTargets[1].flags = 0x10; // launching site keeps tracking
}

void testIncoming() {
    setupIncomingSam();
    require(flyOut(0), "the SAM's flight ends");
    require(std::strcmp(tempString, "Hit by SA-2") == 0, "a tracking SAM hits the player");
    require(g_gunHits == 2 && g_bombDamageMask != 0 && g_damageTakenFlag == 1,
            "a hit does one more point of damage than the difficulty");
    require(g_eventLogCount == 1 && g_replayLog.events[0].type == 5 &&
                g_replayLog.events[0].arg == SAM_SA2,
            "the hit is logged with the weapon that caused it");

    setupIncomingSam();
    g_playerPlaneFlags = 0x1000;
    require(flyOut(0), "the training SAM's flight ends");
    require(g_gunHits == 0 && g_bombDamageMask == 0 && g_eventLogCount == 0,
            "training mode takes no damage and logs no hit");

    setupIncomingSam();
    mapEvents[0].ttl = 100;
    mapEvents[0].mapX = g_playerMapX;
    mapEvents[0].mapY = g_playerMapY;
    require(flyOut(0), "the decoyed SAM's flight ends");
    require(g_gunHits == 0 && g_eventLogCount == 0, "a SAM that hits the decoy does no damage");

    // --- close-range missile alert --------------------------------------------
    // Observed through the director camera, which the same branch cues. The
    // southbound case has missile heading and target bearing on opposite sides
    // of the 16-bit angle wrap.
    for (int southbound = 0; southbound < 2; ++southbound) {
        resetCombatState();
        g_directorMode = 2;
        placeProjectile(1, SAM_SA2, 0x4000 + 1, southbound ? 0x4000 - 50 : 0x4000 + 50,
                        5000, 20, southbound ? 0x7f00 : 0x0100);
        g_projectiles[1].targetRef = 1;
        updateThreatTargeting();
        require(g_directorEventDeadline != -1 && g_viewTargetObj == 1,
                southbound ? "a close southbound missile raises the alert"
                           : "a close northbound missile raises the alert");
    }
}

void testEnemyLaunch() {
    for (int southbound = 0; southbound < 2; ++southbound) {
        resetCombatState();
        g_playerViewAlt = 0x4000;
        g_threatSpec = 0;
        placeAircraft(0, 0x4000 + 8, southbound ? 0x4000 - 0x600 : 0x4000 + 0x600, 6000);
        g_simObjects[0].heading.w = southbound ? 0x7f00 : 0x0100;
        g_simObjects[0].weaponType = SAM_AA6;
        g_simObjects[0].damage = 0xc0;
        fireAirThreat(0);
        const struct Projectile &shot = g_projectiles[0];
        require(shot.ttl == 86 && shot.specIdx == SAM_AA6 && shot.speed == 37,
                southbound ? "a southbound fighter facing the player launches"
                           : "a northbound fighter facing the player launches");
        require(shot.mapX == g_simObjects[0].posX && shot.mapY == g_simObjects[0].posY &&
                    shot.alt == 5975 && shot.targetRef == 0,
                "an enemy missile starts at its launcher");
        require(std::strcmp(tempString, "AA-6 fired by MIG-23") == 0, "the launch is announced");
    }

    resetCombatState();
    g_playerViewAlt = 0x4000;
    g_threatSpec = 0;
    placeAircraft(0, 0x4000, 0x4000 + 0x600, 6000);
    g_simObjects[0].heading.w = 0x4000;
    g_simObjects[0].weaponType = SAM_AA6;
    g_simObjects[0].damage = 0xc0;
    fireAirThreat(0);
    require(g_projectiles[0].ttl == 0, "a fighter facing away does not launch");
    require((g_simObjects[0].flags.b[0] & 8) != 0, "it still tracks the player");
}

void testDestruction() {
    // --- aircraft ---------------------------------------------------------------
    resetCombatState();
    placeAircraft(2, 0x1000, 0x2000, 3000);
    g_padlockAircraft = 2;
    destroyAircraft(2);
    destroyAircraft(2);
    require(aircraftTypes[0].killCount == 1 && g_eventLogCount == 1,
            "destroying an aircraft twice counts once");
    require(g_enemyAirRemaining == 5, "a non-mission aircraft does not change the remaining count");
    require(g_padlockAircraft == -1, "the padlock view releases a destroyed aircraft");
    require(g_wreckX == 0x1000 && g_wreckY == 0x2000 && g_wreckAlt == 3000,
            "the wreck falls from where the aircraft was hit");

    // --- ground targets -----------------------------------------------------------
    resetCombatState();
    placeGroundTarget(1, 0x1000, 0x2000);
    placeGroundTarget(2, 0x1100, 0x2000);
    placeGroundTarget(3, 0x1200, 0x2000);
    g_mapTargets[1].flags = 0x1000; // mission-relevant enemy
    g_mapTargets[3].active = 0;
    g_targetSlots[0].targetIndex = 1;
    g_targetSlots[1].targetIndex = 9;
    destroyGroundTarget(1);
    destroyGroundTarget(1);
    require(g_enemyGroundRemaining == 4 && g_eventLogCount == 1,
            "destroying a ground target twice counts once");
    require(g_replayLog.events[0].type == 0x81 && g_replayLog.events[0].arg == 1,
            "the primary target is marked in the log");
    require((g_playerPlaneFlags & 0x6000) == 0x4000 && waypointIndex == 2,
            "destroying the primary target advances the mission");
    destroyGroundTarget(2);
    require(g_replayLog.events[1].type == 1, "an ordinary target logs a plain kill");
    destroyGroundTarget(3);
    require(g_replayLog.events[2].type == 12, "an inactive target logs its own event type");

    // --- player damage ------------------------------------------------------------
    resetCombatState();
    g_difficulty = 3;
    bombTarget();
    require(g_gunHits == 4, "damage per hit scales with difficulty");
    g_autopilotEngaged = -1;
    bombTarget();
    require(g_gunHits == 4, "the player is safe while the autopilot flag is -1");
}

void testTakeoff() {
    resetCombatState();
    g_padlockAircraft = 0;
    placeGroundTarget(1, 0x1000, 0x2000);
    spawnEnemyAircraft(0, 1);
    require(g_simObjects[0].posX == 0x1000 && g_simObjects[0].posY == 0x2000 + 30 &&
                g_simObjects[0].alt == 12 && g_simObjects[0].speed == 10,
            "an airfield takeoff starts at the runway end");
    require(g_simObjects[0].heading.w == 0, "an airfield takeoff follows the runway");
    require(g_simObjects[0].worldX == (int32)0x1000 << 5 &&
                g_simObjects[0].worldY == (int32)(0x2000 + 30) << 5,
            "the fine position matches the map position");
    require(g_simObjects[0].timer == 12398, "flight time follows the type's range and speed");

    resetCombatState();
    placeGroundTarget(1, 0x1000, 0x2000);
    g_mapTargets[1].flags = 0x200; // carrier
    spawnEnemyAircraft(0, 1);
    require(g_simObjects[0].posX == 0x1003 && g_simObjects[0].posY == 0x2000 - 12 &&
                g_simObjects[0].alt == 140 && g_simObjects[0].speed == 100,
            "a carrier takeoff starts at deck height with catapult speed");
    require((uint16)g_simObjects[0].heading.w == 0xfc00, "a carrier takeoff follows the angled deck");
}

// A fighter the AI flies: idx 0 and the last four slots have special roles.
void placeFighter(int idx, int mapX, int mapY, int alt, int heading) {
    placeAircraft(idx, mapX, mapY, alt);
    g_simObjects[idx].flags.w |= 1;
    g_simObjects[idx].speed = 500;
    g_simObjects[idx].timer = 5000;
    g_simObjects[idx].heading.w = heading;
    g_mapPlaneCount = 10;
}

void alertFighters(int mapX, int mapY, int alt) {
    g_threatActiveTimer = 5000;
    g_threatRefX = mapX;
    g_threatRefY = mapY;
    g_threatRefZ = alt;
}

int angleBetween(int a, int b) {
    return std::abs(static_cast<int16>(a - b));
}

void testFighterGuns() {
    // The southbound case has the fighter's heading and the bearing to the player
    // on opposite sides of the 16-bit angle wrap.
    for (int southbound = 0; southbound < 2; ++southbound) {
        resetCombatState();
        placeFighter(1, 0x4000 + 4, southbound ? 0x4000 - 0x200 : 0x4000 + 0x200, 5000,
                     southbound ? 0x7f00 : 0x0100);
        alertFighters(g_playerMapX, g_playerMapY, 5000);
        updateObjects();
        const struct BulletTrack &round = bulletTracks[8];
        require(round.posX != 0 && (southbound ? round.velY > 0 : round.velY < 0),
                southbound ? "a southbound fighter fires its gun at the player"
                           : "a northbound fighter fires its gun at the player");
    }

    resetCombatState();
    placeFighter(1, 0x4000, 0x4000 + 0x200, 5000, 0x1000);
    alertFighters(g_playerMapX, g_playerMapY, 5000);
    updateObjects();
    require(bulletTracks[8].posX == 0, "a fighter holds fire until its nose is on the player");

    resetCombatState();
    placeFighter(1, 0x4000, 0x4000 + 0x500, 5000, 0);
    alertFighters(g_playerMapX, g_playerMapY, 5000);
    updateObjects();
    require(bulletTracks[8].posX == 0 && g_activeThreatCount == 1,
            "a fighter closing in counts as a threat before it is in gun range");
}

void testFighterDestination() {
    // The player is almost due south. Target 1 lies the same way but just across
    // the angle wrap; target 2 is a quarter turn off. Targets are drawn at random,
    // so allow the rare run that never draws target 1.
    int towardsPlayer = 0;
    for (int seed = 0; seed < 40; ++seed) {
        resetCombatState();
        std::srand(seed);
        g_playerMapX = 0x4000 + 0x10;
        g_playerMapY = 0x4000 + 0x1000;
        placeFighter(1, 0x4000, 0x4000, 6000, 0);
        placeGroundTarget(1, 0x4000 - 0x10, 0x4000 + 0x1000);
        placeGroundTarget(2, 0x4000 + 0x1000, 0x4000);
        g_mapTargetCount = 2;
        g_simObjects[1].objType = 2;
        g_missionTick = 0x38; // the tick on which slot 1 picks a destination
        updateObjects();
        towardsPlayer += g_simObjects[1].objType == 1;
    }
    require(towardsPlayer >= 36, "a patrol picks the destination nearest the player's direction");
}

void testFighterFlight() {
    // Heading 0x7000 to a target on bearing 0x9000: the short way is through south.
    resetCombatState();
    placeFighter(1, 0x4000, 0x2000, 5000, 0x7000);
    alertFighters(0x4000 - 0x1000, 0x2000 + 0x2000, 5000);
    const int bearing = computeBearing(-0x1000, -0x2000);
    const int before = angleBetween(0x7000, bearing);
    int widest = 0;
    for (int step = 0; step < 12 * RATE; ++step) {
        updateObjects();
        ++frameTick;
        const int off = angleBetween(g_simObjects[1].heading.w, bearing);
        if (off > widest) widest = off;
    }
    require(widest <= before + 0x200, "a fighter turns the short way through south");
    require(angleBetween(g_simObjects[1].heading.w, bearing) < 0x800,
            "a fighter ends up flying towards its target");
    require(g_simObjects[1].posY > 0x2000 && g_simObjects[1].posX < 0x4000,
            "a fighter closes on its target");
    require(g_simObjects[1].posX == static_cast<uint16>(g_simObjects[1].worldX >> 5),
            "the map position follows the fine position");

    // --- shot down ------------------------------------------------------------
    resetCombatState();
    placeFighter(1, 0x4000, 0x2000, 1000, 0);
    g_simObjects[1].flags.b[0] |= OBJ_DESTROYED;
    g_airTargetLock = 1;
    int steps = 0;
    while ((g_simObjects[1].flags.b[0] & OBJ_IN_FLIGHT) && steps < 60 * RATE) {
        updateObjects();
        ++frameTick;
        ++steps;
    }
    require(steps < 60 * RATE && g_simObjects[1].alt < 0, "a destroyed aircraft falls to the ground");
    require(g_airTargetLock == -1 && g_hitEffectTimer == -8,
            "the crash releases the player's lock and shows an impact");

    // --- out of fuel ------------------------------------------------------------
    resetCombatState();
    placeFighter(1, 0x4000, 0x4000, 5000, 0);
    placeGroundTarget(3, 0x4000, 0x4000 - 0x1000);
    placeGroundTarget(4, 0x4000, 0x4000 + 0x400);
    placeGroundTarget(5, 0x4000, 0x4000 + 0x100);
    g_mapTargets[3].flags = g_mapTargets[4].flags = 1; // airfields
    g_firstBaseIndex = 6;
    g_simObjects[1].timer = 1;
    updateObjects();
    require((g_simObjects[1].flags.b[0] & 4) != 0 && g_simObjects[1].objType == 4,
            "a fighter low on fuel heads for the nearest airfield");

    // --- scramble -----------------------------------------------------------------
    resetCombatState();
    placeFighter(1, 0, 0, 0, 0);
    g_simObjects[1].flags.w = 1; // on the ground
    placeGroundTarget(0, 0x3000, 0x4000);
    g_mapTargets[0].flags = 1;
    g_firstBaseIndex = 1;
    alertFighters(g_playerMapX, g_playerMapY, 5000);
    g_missionTick = 0x110; // the tick on which slot 1 may launch
    updateObjects();
    require((g_simObjects[1].flags.b[0] & OBJ_IN_FLIGHT) != 0 && g_simObjects[1].posX == 0x3000 &&
                g_lastSpawnTick == 0x110,
            "an alert scrambles a parked fighter from its airfield");
    require(std::strcmp(tempString, "Depot - MIG-23 taking off") == 0, "the takeoff is announced");
}

// A returning aircraft flies to the approach point beside its base, then to the
// runway, rolls out and gives up its slot.
void testLanding() {
    resetCombatState();
    placeFighter(1, 0x4000, 0x3000, 5000, 0);
    placeGroundTarget(1, 0x4000, 0x4000);
    g_mapTargets[1].flags = TARGETF_AIRFIELD;
    g_simObjects[1].objType = 1;
    g_simObjects[1].timer = 30000;
    g_simObjects[1].flags.w |= AIRCRAFTF_RETURNING;
    int steps = 0;
    while (!(g_simObjects[1].flags.w & AIRCRAFTF_APPROACH) && steps < 600 * RATE) {
        updateObjects();
        ++frameTick;
        ++steps;
    }
    require(steps < 600 * RATE, "a returning aircraft reaches its approach point");
    require(std::abs(g_simObjects[1].posX - 0x4000) < 0x40 &&
                std::abs(g_simObjects[1].posY - 0x4500) < 0x40,
            "the approach point lies in line with the runway");
    while (!(g_simObjects[1].flags.w & AIRCRAFTF_LANDED) && steps < 1200 * RATE) {
        updateObjects();
        ++frameTick;
        ++steps;
    }
    require(steps < 1200 * RATE, "an aircraft on approach lands");
    require(std::abs(g_simObjects[1].posX - 0x4000) < 0x40 &&
                std::abs(g_simObjects[1].posY - 0x4000) < 0x40,
            "it lands on its own runway");

    // --- roll-out ---------------------------------------------------------------
    for (int carrier = 0; carrier < 2; ++carrier) {
        resetCombatState();
        placeFighter(1, 0x4000, 0x4000, 200, 0x123);
        placeGroundTarget(1, 0x4000, 0x4000);
        g_mapTargets[1].flags = carrier ? TARGETF_CARRIER : TARGETF_AIRFIELD;
        g_landingBaseIndex = 1;
        g_simObjects[1].objType = 1;
        g_simObjects[1].speed = 155;
        g_simObjects[1].flags.w |= AIRCRAFTF_RETURNING | AIRCRAFTF_APPROACH;
        updateObjects();
        require((g_simObjects[1].flags.w & AIRCRAFTF_LANDED) != 0 && g_simObjects[1].speed == 140,
                "a landed aircraft loses 120 units of speed a second");
        require(g_simObjects[1].alt == (carrier ? 140 : 12),
                carrier ? "it rolls out at deck height" : "it rolls out at runway height");
        require(g_simObjects[1].heading.w == 0 && g_simObjects[1].pitch == 0 && g_simObjects[1].bank.w == 0,
                "it rolls out level along the runway");
        for (int step = 0; step < 12; ++step) updateObjects();
        require(g_simObjects[1].flags.w == AIRCRAFTF_IN_USE, "a stopped aircraft gives up its slot");
    }

    // --- the landing base's own patrol ---------------------------------------------
    resetCombatState();
    placeFighter(9, 0x4000, 0x4000, 12, 0);
    placeGroundTarget(1, 0x4000, 0x4000);
    g_mapTargets[1].flags = TARGETF_AIRFIELD;
    g_simObjects[9].objType = 1;
    g_simObjects[9].speed = 110;
    g_simObjects[9].flags.w |= AIRCRAFTF_RETURNING | AIRCRAFTF_APPROACH;
    updateObjects();
    require(g_simObjects[9].flags.w ==
                (AIRCRAFTF_IN_USE | AIRCRAFTF_PRESENT | AIRCRAFTF_RETURNING | AIRCRAFTF_TAKEOFF),
            "a patrol aircraft of the landing base takes off again");
    g_missionTick = 100;
    for (int step = 0; step < 30 * RATE; ++step) {
        updateObjects();
        ++frameTick;
    }
    require(g_simObjects[9].alt > 300 && !(g_simObjects[9].flags.w & AIRCRAFTF_TAKEOFF),
            "it climbs out until it is clear of the ground");
}

void testEscort() {
    // The lead flies north; slots 1 and 2 keep station on it from different sides.
    resetCombatState();
    placeAircraft(4, 0x4000, 0x6000, 6000);
    g_simObjects[4].speed = 300;
    placeFighter(1, 0x4000 - 0x400, 0x6000, 5000, 0);
    placeFighter(2, 0x4000 + 0x400, 0x6000, 5000, 0);
    g_simObjects[1].flags.w |= AIRCRAFTF_ESCORT;
    g_simObjects[2].flags.w |= AIRCRAFTF_ESCORT;
    g_padlockAircraft = 4;
    for (int step = 0; step < 90 * RATE; ++step) {
        g_simObjects[4].posY = 0x6000 - step * 300 / (RATE * 16);
        updateObjects();
        ++frameTick;
    }
    for (int slot = 1; slot <= 2; ++slot) {
        const int dx = g_simObjects[slot].posX - g_simObjects[4].posX;
        const int dy = g_simObjects[slot].posY - g_simObjects[4].posY;
        require(std::abs(dx) + std::abs(dy) < 0x400, "an escort stays with its lead");
        require(std::abs(g_simObjects[slot].alt - (6000 + slot * 0x40)) < 1000,
                "an escort takes its place above the lead");
    }

    // A fresh alert pulls escorts off the lead; an old one does not.
    for (int fresh = 0; fresh < 2; ++fresh) {
        resetCombatState();
        placeAircraft(4, 0x4000, 0x2000, 5000);
        placeFighter(1, 0x4000, 0x4000, 5000, 0x1800);
        g_simObjects[1].flags.w |= AIRCRAFTF_ESCORT;
        g_padlockAircraft = 4;
        alertFighters(0x4000, 0x6000, 5000);
        g_threatActiveTimer = g_threatDisplayTtl + (fresh ? 1 : 0);
        updateObjects();
        require(fresh ? g_simObjects[1].bank.w > 0 : g_simObjects[1].bank.w < 0,
                fresh ? "an escort turns to a fresh alert" : "an escort stays with the lead on an old alert");
    }
}

// Every entry of the table, by relative bearing and by the difference in heading.
void testManoeuvreTable() {
    static const struct {
        int idx, difficulty, tier;
    } skills[] = {{4, 0, 0}, {0, 2, 1}, {1, 1, 2}};
    for (const auto &skill : skills) {
        for (int relBearing = 0; relBearing < 8; ++relBearing) {
            for (int aspect = 0; aspect < 8; ++aspect) {
                resetCombatState();
                g_difficulty = skill.difficulty;
                g_enemyAircraftCount = 0;
                // Middle of the sector: the player's bearing relative to the nose.
                const int16 heading = static_cast<int16>(-(relBearing * 0x2000 + 0x1000));
                placeFighter(skill.idx, 0x4000, 0x4000 + 0x200, 10000, heading);
                g_ourHead = static_cast<int16>(heading - ((aspect - 4) * 0x2000 + 0x1000));
                alertFighters(0x4000, 0x4000, 10000);
                updateObjects();

                const int entry = g_maneuverTable[skill.tier][relBearing][aspect];
                const int bank = g_simObjects[skill.idx].bank.w;
                const int pitch = g_simObjects[skill.idx].pitch;
                // clampRange() wraps commands of -0x4000 and below to the maximum, so the
                // side of entry -4 and the direction of 0x200 (a dive) are not checked.
                if (entry == 0x100) {
                    require(pitch > 0 && bank != 0, "entry 0x100 pulls up into a turn");
                } else if (entry == 0x200) {
                    require(pitch != 0 && bank != 0, "entry 0x200 leaves the horizontal");
                } else if (entry == -4) {
                    require(bank != 0 && pitch == 0, "entry -4 commands a full bank");
                } else {
                    require((bank > 0) == (entry > 0) && (bank < 0) == (entry < 0),
                            "a table entry banks to its own side");
                    require(pitch == 0, "a banking entry leaves the pitch on the player");
                }
            }
        }
    }
}

void placeRound(int slot, int mapX, int mapY, int alt) {
    std::memset(&bulletTracks[slot], 0, sizeof(struct BulletTrack));
    bulletTracks[slot].posX = (int32)mapX << 5;
    bulletTracks[slot].posY = (int32)mapY << 5;
    bulletTracks[slot].alt = alt;
}

const int ENEMY_ROUND = 8; // first enemy slot with g_bulletTrackCount == 8

void testGunHits() {
    // The original tested hits while drawing, so only rounds on the screen counted.
    static const ViewMode views[] = {VIEW_COCKPIT, VIEW_REAR, VIEW_EXT_SIDE};
    for (ViewMode view : views) {
        for (int behind = 0; behind < 2; ++behind) {
            const int y = behind ? 0x4000 + 0x100 : 0x4000 - 0x100;
            resetCombatState();
            g_viewMode = view;
            placeAircraft(0, 0x4000, y, 5000);
            placeRound(0, 0x4000, y, 5000);
            checkBulletHits();
            require((g_simObjects[0].flags.b[0] & OBJ_DESTROYED) != 0 && aircraftTypes[0].killCount == 1,
                    "a round hits an aircraft in any view and direction");
            require(bulletTracks[0].posX == 0, "a round that kills is spent");
            require(g_wreckX == 0x4000 && g_wreckY == y && g_wreckAlt == 5000,
                    "a gun kill leaves a wreck where the aircraft was hit");
            require(std::strcmp(tempString, "MIG-23 destroyed by gunfire") == 0, "a gun kill is announced");

            resetCombatState();
            g_viewMode = view;
            placeRound(ENEMY_ROUND, 0x4000, behind ? 0x4000 + 4 : 0x4000 - 4, 5000);
            checkBulletHits();
            require(g_gunHits == 2 && std::strcmp(tempString, "Hit by gunfire") == 0,
                    "an enemy round hits the player from any direction");
        }
    }

    resetCombatState();
    placeAircraft(0, 0x4000, 0x4000 - 0x100, 5000);
    placeRound(ENEMY_ROUND, 0x4000, 0x4000 - 0x100, 5000);
    checkBulletHits();
    require(g_simObjects[0].flags.w == OBJ_IN_FLIGHT, "enemy rounds pass their own aircraft");
    placeRound(0, 0x4000 + 0x40, 0x4000 - 0x100, 5000);
    checkBulletHits();
    require(g_simObjects[0].flags.w == OBJ_IN_FLIGHT && g_hitEffectTimer == 0, "a wide round misses");

    // --- wired into the sim step -------------------------------------------------
    // The round passes the target in the second of three steps with no frame drawn.
    resetCombatState();
    g_initPhase = 2;
    g_mapPlaneCount = 0;
    placeAircraft(4, 0x4000, 0x4000 - 100, 5000);
    g_mapPlaneCount = 8;
    placeRound(5, 0x4000, 0x4000 - 40, 5000);
    bulletTracks[5].velY = -40 << 5;
    frameTick = 0x101;
    for (int step = 0; step < 3; ++step) updateFrame();
    require((g_simObjects[4].flags.b[0] & OBJ_DESTROYED) != 0,
            "a round hits in a step that was never drawn");
}

void testHitEffectTimer() {
    resetCombatState();
    g_hitEffectTimer = -1;
    g_lockedTargetKilled = 1;
    tickHitEffect();
    require(g_hitEffectTimer == 0 && g_lockedTargetKilled == 0, "the shortest burst lasts one step");

    g_hitEffectTimer = 8;
    g_lockedTargetKilled = 1;
    for (int step = 0; step < 7; ++step) tickHitEffect();
    require(g_hitEffectTimer == 1 && g_lockedTargetKilled == 1, "a kill burst is still going after 7 steps");
    tickHitEffect();
    require(g_hitEffectTimer == 0 && g_lockedTargetKilled == 0, "a kill burst ends after 8 steps");

    // Several steps in one frame age it by as many steps.
    resetCombatState();
    g_initPhase = 2;
    g_hitEffectTimer = -8;
    frameTick = 0x101;
    for (int step = 0; step < 3; ++step) updateFrame();
    require(g_hitEffectTimer == -5, "the burst ages with every sim step");
}

void requestNextTarget(int16 &lock) {
    *(uint8 *)&lock |= 0x80;
}

void setupTargetSelect(int weaponType) {
    resetCombatState();
    g_viewMode = VIEW_COCKPIT;
    g_viewHeadingOffset = 0;
    g_nightMode = 0;
    g_activePanelMode = PANEL_TRACKCAM;
    g_currentWeaponType = weaponType;
    g_aamLockActive = g_aamLockCooldown = 0;
}

void testGroundTargetSelect() {
    setupTargetSelect(WEAPONTYPE_AIR_TO_GROUND);
    g_targetSlots[0].targetIndex = g_targetSlots[1].targetIndex = 40;
    for (int idx = 0; idx < 8; ++idx) placeGroundTarget(idx, 0x4000, 0x4000 + 0x200);
    placeGroundTarget(4, 0x4000, 0x4000 - 0x300);
    placeGroundTarget(5, 0x4000, 0x4000 - 0x200);
    placeGroundTarget(6, 0x4000, 0x4000 - 0x100);
    placeGroundTarget(7, 0x4000 + 0x100, 0x4000 - 0x20);
    for (int idx = 0; idx < 8; ++idx) g_mapTargets[idx].active = 0;
    g_mapTargets[6].flags = TARGETF_DESTROYED;

    frameTick = 1;
    selectGroundTarget();
    require(g_groundTargetLock == 5, "the nearest intact target ahead is locked");
    g_mapTargets[4].mapY = 0x4000 - 0x180;
    selectGroundTarget();
    require(g_groundTargetLock == 5, "an automatic lock is held between renewals");
    frameTick = 0x10;
    selectGroundTarget();
    require(g_groundTargetLock == 4, "it moves to the nearest target every 16th step");
    g_mapTargets[4].mapY = 0x4000 - 0x300;
    selectGroundTarget();

    frameTick = 0x11;
    requestNextTarget(g_groundTargetLock);
    selectGroundTarget();
    require(g_groundTargetLock == 4 && g_aamLockActive != 0, "T designates the next target out");
    frameTick = 0x20;
    selectGroundTarget();
    require(g_groundTargetLock == 4, "a designated target is not replaced");
    requestNextTarget(g_groundTargetLock);
    selectGroundTarget();
    require(g_groundTargetLock == -1, "T past the last target releases the lock");

    g_mapTargets[4].active = 1;
    g_aamLockActive = 0;
    selectGroundTarget();
    require(g_groundTargetLock == 4, "an active radar site takes priority over a nearer target");
    g_targetSlots[0].targetIndex = 5;
    g_aamLockActive = 0;
    selectGroundTarget();
    require(g_groundTargetLock == 5, "a mission target takes priority over a radar site");

    setupTargetSelect(WEAPONTYPE_AIR_TO_AIR);
    placeGroundTarget(5, 0x4000, 0x4000 - 0x200);
    selectGroundTarget();
    require(g_groundTargetLock == -1, "air-to-air missiles do not select ground targets");

    // --- pause after a search that found nothing ------------------------------------
    setupTargetSelect(WEAPONTYPE_AIR_TO_GROUND);
    selectGroundTarget();
    require(g_groundTargetLock == -1 && g_aamLockCooldown == 4, "an empty search starts a pause");
    placeGroundTarget(5, 0x4000, 0x4000 - 0x200);
    frameTick = 1;
    computeCamera();
    for (int frame = 0; frame < 8; ++frame) updateTargetLock();
    require(g_aamLockCooldown == 4, "drawing a frame does not use up the pause");
    for (int step = 0; step < 3; ++step) selectGroundTarget();
    require(g_groundTargetLock == -1, "the pause holds for three steps");
    selectGroundTarget();
    require(g_groundTargetLock == 5, "the fourth step searches again");
}

void testAirTargetSelect() {
    setupTargetSelect(WEAPONTYPE_AIR_TO_GROUND);
    placeAircraft(0, 0x4000, 0x4000 + 0x80, 5000);
    placeAircraft(1, 0x4000, 0x4000 - 0x300, 5000);
    placeAircraft(2, 0x4000, 0x4000 - 0x200, 5000);
    placeAircraft(3, 0x4000, 0x4000 - 0x100, 5000);
    g_simObjects[3].speed = 0;
    selectAirTarget();
    require(g_airTargetLock == 2, "the nearest flying aircraft ahead is locked");
    g_simObjects[1].posY = 0x4000 - 0x180;
    selectAirTarget();
    require(g_airTargetLock == 1, "without a missile selected the nearest aircraft is always locked");

    g_currentWeaponType = WEAPONTYPE_AIR_TO_AIR;
    g_simObjects[1].posY = 0x4000 - 0x300;
    selectAirTarget();
    require(g_airTargetLock == 1, "with a missile selected the lock is held");
    g_airTargetLock = 2;
    requestNextTarget(g_airTargetLock);
    selectAirTarget();
    require(g_airTargetLock == 1, "T moves the lock to the next aircraft out");
    requestNextTarget(g_airTargetLock);
    selectAirTarget();
    require(g_airTargetLock == -1, "T past the last aircraft releases the lock");
    selectAirTarget();
    require(g_airTargetLock == 2, "the next step starts again from the nearest");
    g_simObjects[2].flags.b[0] |= OBJ_DESTROYED;
    selectAirTarget();
    require(g_airTargetLock == 1, "the lock moves on when its target is shot down");

    g_viewMode = VIEW_EXT_SIDE;
    requestNextTarget(g_airTargetLock);
    selectAirTarget();
    require(g_airTargetLock == -1, "outside views do not acquire a target");
}

// Half the width between the bars: the distance from the predicted impact to the target.
int bombSightRange(int roll) {
    setupTargetSelect(WEAPONTYPE_AIR_TO_GROUND);
    loadWeapon(WPN_SLICK, 1);
    g_playerViewAlt = 1000;
    g_altitude = 1000;
    g_ourRoll = roll;
    g_flightPathMarkerY = 56;
    const int fall = computeLoftAngle();
    const int throwRange = cosMul(fall, 1000) / (sinMul(-fall, 0x20) + 1);
    placeGroundTarget(1, 0x4000, 0x4000 - throwRange - 0x100);
    g_groundTargetLock = 1;
    g_hudVisible = 1;
    computeCamera();
    drawBombSight();
    return g_projDepth;
}

void testBombSight() {
    require(bombSightRange(0) == 0x100 >> 3, "the range bars show how far the bomb would miss");
    // Diverges from the original, which read an unset impact point here.
    require(bombSightRange(0x2800) == 0x100 >> 3, "the range bars still work when banked over 45 degrees");
    require(bombSightRange(-0x2800) == 0x100 >> 3, "the range bars work in both directions");
}

void placeSamSite(int distance) {
    resetCombatState();
    g_playerViewAlt = 0x4000;
    placeGroundTarget(1, 0x4000, 0x4000 + distance); // active == 1: SA-2
    g_threatSiteCount = 2;
}

void testSamSites() {
    placeSamSite(0x800);
    for (int ping = 0; ping < 3; ++ping) {
        fireGroundThreat(1);
    }
    require(g_mapTargets[1].alertLevel == 192 && g_projectiles[0].ttl == 0,
            "a SAM site tracks for a while before it launches");
    require((g_mapTargets[1].flags & 0x10) != 0, "a tracking site is marked as such");
    fireGroundThreat(1);
    const struct Projectile &sam = g_projectiles[0];
    require(sam.ttl == 258 && sam.specIdx == SAM_SA2 && sam.targetRef == 1,
            "a fully alerted site launches its own missile type");
    require(sam.mapX == 0x4000 + 8 && sam.mapY == 0x4800 && sam.alt == 0 &&
                sam.fineX >> 5 == sam.mapX && sam.fineY >> 5 == sam.mapY,
            "the missile starts at the site");
    require(sam.heading == 0 && sam.pitch == 0x4000,
            "the missile climbs vertically, facing the player");
    require(std::strcmp(tempString, "Depot firing SA-2") == 0, "the launch is announced");

    placeSamSite(0x800);
    g_mapTargets[1].alertLevel = 255;
    g_enemyAircraftCount = 2;
    fireGroundThreat(1);
    require(g_projectiles[0].ttl == 0, "sites hold fire while enough fighters are engaged");

    placeSamSite(0x3f00);
    g_playerViewAlt = 0;
    g_mapTargets[1].alertLevel = 0x18;
    g_mapTargets[1].flags = 0x10;
    fireGroundThreat(1);
    require(g_mapTargets[1].alertLevel == 8 && (g_mapTargets[1].flags & 0x10) == 0,
            "a site that cannot see the player loses track and calms down");
    fireGroundThreat(1);
    require(g_mapTargets[1].alertLevel == 0, "a calm site does not go below zero alert");

    // --- radar sweep scheduling -------------------------------------------------
    placeSamSite(0x800);
    g_mapTargets[1].threatTimer = 5;
    updateThreatSites();
    require(g_mapTargets[1].alertLevel == 64 && (g_mapTargets[1].flags & 2) != 0,
            "a site sweeps when its timer comes up");
    placeSamSite(0x800);
    updateThreatSites();
    require(g_mapTargets[1].threatTimer == 64 && g_mapTargets[1].alertLevel == 0,
            "a calm site waits eight seconds between sweeps");
    placeSamSite(0x800);
    g_mapTargets[1].threatTimer = 5;
    g_mapTargets[1].flags = GROUND_DESTROYED | 2;
    updateThreatSites();
    require(g_mapTargets[1].alertLevel == 0 && (g_mapTargets[1].flags & 2) == 0,
            "a destroyed site stops sweeping");
}

} // namespace

int main() {
    test_headless_init();
    gfx_videoInit();
    g_eg2dBacking = gfx_allocImage(320, 200);
    static struct GameComm comm = {};
    static struct Game game = {};
    commData = &comm;
    gameData = &game;

    testLaunch();
    testAirToAir();
    testAirToGround();
    testIncoming();
    testEnemyLaunch();
    testDestruction();
    testTakeoff();
    testFighterGuns();
    testFighterDestination();
    testFighterFlight();
    testLanding();
    testEscort();
    testManoeuvreTable();
    testSamSites();
    testGunHits();
    testHitEffectTimer();
    testGroundTargetSelect();
    testAirTargetSelect();
    testBombSight();

    std::cout << "combat_behavior_tests passed\n";
    return 0;
}
