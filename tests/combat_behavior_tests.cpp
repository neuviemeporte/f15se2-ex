// EGAME combat outcome tests (LINK_CORE + headless).
//
// Sets up a small engagement in the real game state, runs the real combat code
// and checks the outcome: who was hit, what was logged, what the HUD reports.
// Expected values come from upstream/main's egcombat.c/egthreat.c and the weapon tables,
// except where a case says it covers a deliberate port divergence.
#include "egdata.h"
#include "egmath.h"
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
extern void destroyGroundTarget(int16 planeIdx);
extern void bombTarget(void);
extern void fireGroundThreat(int16 planeIdx);
extern void updateThreatSites();
extern void updateObjects(void);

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

    std::memset(&g_planeTable, 0, sizeof(g_planeTable));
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
    g_missionStatus = 1;
    g_difficultyTier = 0;
    g_playerPlaneFlags = 0;
    waypointIndex = 0;

    g_viewX_ = 0x4000;
    g_viewY_ = 0x4000;
    g_viewZ = 5000;
    g_ViewX = (int32)0x4000 << 5;
    g_ViewY = (int32)0x4000 << 5;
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
    g_groundUnitCount = 0;
    g_planeCount = 0;
    g_planeScanCount = 0;
    g_enemyAirRemaining = g_enemyGroundRemaining = 5;
    g_enemyThreatCount = 0;
    g_enemyAlertFlag = 0;
    g_northSouthSign = 1;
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
    g_nearestThreatRange = 0x7000;
    g_closestThreatIndex = 0;
    g_activeThreatCount = 0;
    g_targetEntityCount = 0;
    g_threatScopeRange = 0;
    g_scopeSweepTimer = -1;
    g_smokeSourceIdx = -1;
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
    if (g_groundUnitCount <= idx) {
        g_groundUnitCount = idx + 1;
    }
}

void placeGroundTarget(int idx, int mapX, int mapY) {
    g_planeTable.planes[idx].mapX = mapX;
    g_planeTable.planes[idx].mapY = mapY;
    g_planeTable.planes[idx].active = 1;
    g_planeTable.planes[idx].nameIndex = 1;
    if (g_planeCount <= idx) {
        g_planeCount = idx + 1;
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
    p.worldX = heading;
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
    require(shot.worldX == 0x1234 && shot.worldY == -0x1000 && shot.speed == 20,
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
                g_projectiles[LAST_PLAYER_SLOT].worldY == (int16)0xc000 &&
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
    g_viewZ = 1000;
    fireMissile();
    require(flyOut(LAST_PLAYER_SLOT), "the Maverick's flight ends");
    require((g_planeTable.planes[2].flags & GROUND_DESTROYED) != 0 &&
                g_planeTable.planes[2].active == 0,
            "a Maverick destroys the locked ground target");
    require((g_planeTable.planes[1].flags & GROUND_DESTROYED) == 0,
            "a Maverick flies past an unlocked target");
    require(std::strcmp(tempString, "Depot hit by AGM-65") == 0, "the hit is announced");

    // --- free-fall bomb impact ------------------------------------------------
    resetCombatState();
    placeGroundTarget(1, 0x4000 + 0x40, 0x4000);
    placeProjectile(FIRST_PLAYER_SLOT, SAM_FREEFALL, 0x4000, 0x4000, 10, 10, 0);
    g_projectiles[FIRST_PLAYER_SLOT].worldY = g_projectiles[FIRST_PLAYER_SLOT].targetRef = -0x3000;
    g_projectiles[FIRST_PLAYER_SLOT].weaponIdx = WPN_SLICK;
    g_loftTargetIdx = 1;
    require(flyOut(FIRST_PLAYER_SLOT), "the bomb lands");
    require((g_planeTable.planes[1].flags & GROUND_DESTROYED) != 0 && g_hitEffectTimer == 8,
            "a bomb landing inside the blast radius destroys its target");
    require(std::strcmp(tempString, "Depot destroyed by Slick") == 0,
            "the bomb's hit replaces the miss message");

    resetCombatState();
    placeGroundTarget(1, 0x4000 + 0x100, 0x4000);
    placeProjectile(FIRST_PLAYER_SLOT, SAM_FREEFALL, 0x4000, 0x4000, 10, 10, 0);
    g_projectiles[FIRST_PLAYER_SLOT].worldY = g_projectiles[FIRST_PLAYER_SLOT].targetRef = -0x3000;
    g_projectiles[FIRST_PLAYER_SLOT].weaponIdx = WPN_SLICK;
    g_loftTargetIdx = 1;
    require(flyOut(FIRST_PLAYER_SLOT), "the wide bomb lands");
    require((g_planeTable.planes[1].flags & GROUND_DESTROYED) == 0 && g_hitEffectTimer == -3,
            "a bomb landing outside the blast radius only makes a short burst");
}

void setupIncomingSam() {
    resetCombatState();
    placeProjectile(0, SAM_SA2, 0x4000, 0x4000 + 0x100, 5000, 31, 0);
    g_projectiles[0].targetRef = 1;
    g_planeTable.planes[1].flags = 0x10; // launching site keeps tracking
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
    mapEvents[0].mapX = g_viewX_;
    mapEvents[0].mapY = g_viewY_;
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
        g_viewZ = 0x4000;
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
    g_viewZ = 0x4000;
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
    g_planeTable.planes[1].flags = 0x1000; // mission-relevant enemy
    g_planeTable.planes[3].active = 0;
    g_targetSlots[0].planeIndex = 1;
    g_targetSlots[1].planeIndex = 9;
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
    g_missionStatus = 3;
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
    g_planeTable.planes[1].flags = 0x200; // carrier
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
    g_groundUnitCount = 10;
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
        alertFighters(g_viewX_, g_viewY_, 5000);
        updateObjects();
        const struct BulletTrack &round = bulletTracks[8];
        require(round.posX != 0 && (southbound ? round.velY > 0 : round.velY < 0),
                southbound ? "a southbound fighter fires its gun at the player"
                           : "a northbound fighter fires its gun at the player");
    }

    resetCombatState();
    placeFighter(1, 0x4000, 0x4000 + 0x200, 5000, 0x1000);
    alertFighters(g_viewX_, g_viewY_, 5000);
    updateObjects();
    require(bulletTracks[8].posX == 0, "a fighter holds fire until its nose is on the player");

    resetCombatState();
    placeFighter(1, 0x4000, 0x4000 + 0x500, 5000, 0);
    alertFighters(g_viewX_, g_viewY_, 5000);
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
        g_viewX_ = 0x4000 + 0x10;
        g_viewY_ = 0x4000 + 0x1000;
        placeFighter(1, 0x4000, 0x4000, 6000, 0);
        placeGroundTarget(1, 0x4000 - 0x10, 0x4000 + 0x1000);
        placeGroundTarget(2, 0x4000 + 0x1000, 0x4000);
        g_planeCount = 2;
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
    g_planeTable.planes[3].flags = g_planeTable.planes[4].flags = 1; // airfields
    g_planeScanCount = 6;
    g_simObjects[1].timer = 1;
    updateObjects();
    require((g_simObjects[1].flags.b[0] & 4) != 0 && g_simObjects[1].objType == 4,
            "a fighter low on fuel heads for the nearest airfield");

    // --- scramble -----------------------------------------------------------------
    resetCombatState();
    placeFighter(1, 0, 0, 0, 0);
    g_simObjects[1].flags.w = 1; // on the ground
    placeGroundTarget(0, 0x3000, 0x4000);
    g_planeTable.planes[0].flags = 1;
    g_planeScanCount = 1;
    alertFighters(g_viewX_, g_viewY_, 5000);
    g_missionTick = 0x110; // the tick on which slot 1 may launch
    updateObjects();
    require((g_simObjects[1].flags.b[0] & OBJ_IN_FLIGHT) != 0 && g_simObjects[1].posX == 0x3000 &&
                g_lastSpawnTick == 0x110,
            "an alert scrambles a parked fighter from its airfield");
    require(std::strcmp(tempString, "Depot - MIG-23 taking off") == 0, "the takeoff is announced");
}

void placeSamSite(int distance) {
    resetCombatState();
    g_viewZ = 0x4000;
    placeGroundTarget(1, 0x4000, 0x4000 + distance); // active == 1: SA-2
    g_targetEntityCount = 2;
}

void testSamSites() {
    placeSamSite(0x800);
    for (int ping = 0; ping < 3; ++ping) {
        fireGroundThreat(1);
    }
    require(g_planeTable.planes[1].alertLevel == 192 && g_projectiles[0].ttl == 0,
            "a SAM site tracks for a while before it launches");
    require((g_planeTable.planes[1].flags & 0x10) != 0, "a tracking site is marked as such");
    fireGroundThreat(1);
    const struct Projectile &sam = g_projectiles[0];
    require(sam.ttl == 258 && sam.specIdx == SAM_SA2 && sam.targetRef == 1,
            "a fully alerted site launches its own missile type");
    require(sam.mapX == 0x4000 + 8 && sam.mapY == 0x4800 && sam.alt == 0 &&
                sam.fineX >> 5 == sam.mapX && sam.fineY >> 5 == sam.mapY,
            "the missile starts at the site");
    require(sam.worldX == 0 && sam.worldY == 0x4000,
            "the missile climbs vertically, facing the player");
    require(std::strcmp(tempString, "Depot firing SA-2") == 0, "the launch is announced");

    placeSamSite(0x800);
    g_planeTable.planes[1].alertLevel = 255;
    g_enemyThreatCount = 2;
    fireGroundThreat(1);
    require(g_projectiles[0].ttl == 0, "sites hold fire while enough fighters are engaged");

    placeSamSite(0x3f00);
    g_viewZ = 0;
    g_planeTable.planes[1].alertLevel = 0x18;
    g_planeTable.planes[1].flags = 0x10;
    fireGroundThreat(1);
    require(g_planeTable.planes[1].alertLevel == 8 && (g_planeTable.planes[1].flags & 0x10) == 0,
            "a site that cannot see the player loses track and calms down");
    fireGroundThreat(1);
    require(g_planeTable.planes[1].alertLevel == 0, "a calm site does not go below zero alert");

    // --- radar sweep scheduling -------------------------------------------------
    placeSamSite(0x800);
    g_planeTable.planes[1].threatTimer = 5;
    updateThreatSites();
    require(g_planeTable.planes[1].alertLevel == 64 && (g_planeTable.planes[1].flags & 2) != 0,
            "a site sweeps when its timer comes up");
    placeSamSite(0x800);
    updateThreatSites();
    require(g_planeTable.planes[1].threatTimer == 64 && g_planeTable.planes[1].alertLevel == 0,
            "a calm site waits eight seconds between sweeps");
    placeSamSite(0x800);
    g_planeTable.planes[1].threatTimer = 5;
    g_planeTable.planes[1].flags = GROUND_DESTROYED | 2;
    updateThreatSites();
    require(g_planeTable.planes[1].alertLevel == 0 && (g_planeTable.planes[1].flags & 2) == 0,
            "a destroyed site stops sweeping");
}

} // namespace

int main() {
    test_headless_init();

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
    testSamSites();

    std::cout << "combat_behavior_tests passed\n";
    return 0;
}
