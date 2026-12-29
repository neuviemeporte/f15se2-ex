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

extern void fireWeapon();
extern void updateAircraftTracking(int16 objIdx);
extern void launchAircraft(int16 slot, int16 objType);
extern void updateProjectiles(void);
extern void destroyAircraft(int16 objIdx);
extern void destroyGroundTarget(int16 targetIdx);
extern void damagePlayer(void);
extern void releaseDecoy(int16 decoyType);
extern void updateSiteTracking(int16 targetIdx);
extern void updateThreatSites();
extern void updateAircraft(void);
extern void updateMission(void);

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
const int WPN_PAVEWAY = 6;
const int WPN_ROCKEYE = 7;
const int WPN_SLICK = 9;

const int FIRST_PLAYER_SLOT = 8;
const int LAST_PLAYER_SLOT = 11;

const int OBJ_IN_FLIGHT = 0x2;
const int OBJ_DESTROYED = 0x20;
const int GROUND_DESTROYED = 0x80;

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << " (hud: \"" << viewMessageText << "\")\n";
        std::exit(1);
    }
}

void resetCombatState() {
    static char emptyName[] = "";
    static char targetName[] = "Depot";
    for (int i = 0; i < 100; ++i) {
        placeNames[i] = emptyName;
    }
    placeNames[1] = targetName;

    std::memset(targetObjectTable, 0, sizeof(targetObjectTable));
    std::memset(projectiles, 0, sizeof(struct Projectile) * 12);
    std::memset(mapPlaneList, 0, sizeof(struct Aircraft) * 20);
    std::memset(targetData, 0, sizeof(struct Target) * 2);
    std::memset(decoys, 0, sizeof(struct Decoy) * 4);
    std::memset(missionTrackRecords, 0, sizeof(missionTrackRecords));
    for (int i = 0; i < 19; ++i) {
        aircraftTypes[i].killCount = 0;
    }
    eventCount = 0;
    stringBuffer[0] = viewMessageText[0] = hudMsgShown[0] = '\0';

    framesPerSecond = RATE;
    frameTick = 0;
    difficulty = 1;
    difficultyTier = 0;
    ownAircraftFlags = 0;
    waypointIndex = 0;

    jetCoarsePosX = 0x4000;
    jetCoarsePosY = 0x4000;
    scaledAltitude = 5000;
    playerJetFinePosX = (int32)0x4000 << 5;
    playerJetFinePosY = (int32)0x4000 << 5;
    ourHeading = ourPitch = ourRoll = 0;
    airspeed = 20 << 11;

    // No panels are drawn: outcomes are read from game state only.
    cockpitVisible = 0;
    leftScreenDisplayState = 1;
    rightPanelState = 0;

    inLandingCorridor = 0;
    ejected = 0;
    demoMode = 0;
    directorMode = 0;
    directorEventDeadline = -1;
    viewTargetRef = 0;
    airTargetLock = groundTargetLock = escortAircraftSlot = -1;
    curCombatMode = 0;
    trackedTargetIsKilled = 0;
    mapPlanesNumber = 0;
    mapObjTotal = 0;
    firstBaseIndex = 0;
    pursuersNear = 0;
    startYDirection = 1;
    playerDamageMask = 0;
    gunDamageTally = 0;
    playerHitReceivedFlag = 0;
    detonationAnimTimer = 0;
    tileItemsUsed = 0;

    std::memset(tracerTrailList, 0, sizeof(struct BulletTrack) * 20);
    bulletEntryCount = 8;
    missionFrameTick = 100;
    lastSpawnTick = 0;
    alertTimer = 0;
    alertStateFrames = 250 * RATE;
    escortsAlertTimerFloor = 200 * RATE;
    nearestBaseRangeFound = 0x7000;
    landingBaseIndex = 0;
    pursuerCount = 0;
    threatObjCount = 0;
    threatScopeRange = 0;
    scopeSweepTimer = -1;
    smokeSourceIdx = -1;
    std::memset(particles, 0, sizeof(struct Particle) * 8);
    shotDownPlaneHeight = 0;
    curViewNo = VIEW_COCKPIT;
}

void loadWeapon(int weaponIdx, int ammo) {
    weaponSlotIndex = 0;
    weaponSlots[0].weaponIdx = weaponIdx;
    weaponSlots[0].ammo = ammo;
}

void placeAircraft(int idx, int mapX, int mapY, int alt) {
    struct Aircraft &obj = mapPlaneList[idx];
    obj.mapX = mapX;
    obj.mapY = mapY;
    obj.worldX = (int32)mapX << 5;
    obj.worldY = (int32)mapY << 5;
    obj.alt = alt;
    obj.speed = 10;
    obj.spec = 0; // MIG-23
    obj.flags = OBJ_IN_FLIGHT;
    if (mapPlanesNumber <= idx) {
        mapPlanesNumber = idx + 1;
    }
}

void placeGroundTarget(int idx, int mapX, int mapY) {
    targetObjectTable[idx].mapX = mapX;
    targetObjectTable[idx].mapY = mapY;
    targetObjectTable[idx].threatType = 1;
    targetObjectTable[idx].objectIdx = 1;
    if (mapObjTotal <= idx) {
        mapObjTotal = idx + 1;
    }
}

void placeProjectile(int slot, int spec, int mapX, int mapY, int alt, int speed, int heading) {
    struct Projectile &p = projectiles[slot];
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
        if (projectiles[slot].ttl == 0) {
            return true;
        }
        updateProjectiles();
        ++frameTick;
    }
    return false;
}

void testLaunch() {
    // --- launch state and slot allocation -----------------------------------
    resetCombatState();
    loadWeapon(WPN_SIDEWINDER, 2);
    ourHeading = 0x1234;
    fireWeapon();
    const struct Projectile &shot = projectiles[LAST_PLAYER_SLOT];
    require(weaponSlots[0].ammo == 1, "a launch uses one round");
    require(shot.ttl == 74, "Sidewinder flight time follows lock range, speed and frame rate");
    require(shot.mapX == 0x4000 && shot.mapY == 0x4000 && shot.alt == 4980,
            "a missile starts just below the player");
    require(shot.fineX >> 5 == shot.mapX && shot.fineY >> 5 == shot.mapY,
            "the fine launch position agrees with the map position");
    require(shot.heading == 0x1234 && shot.pitch == -0x1000 && shot.speed == 20,
            "a missile inherits heading and speed and drops off the rail");
    require(shot.targetLock == -1, "an unlocked shot has no remembered target");
    require(std::strcmp(viewMessageText, "Sidewinder fired") == 0, "a launch is announced");

    fireWeapon();
    require(projectiles[LAST_PLAYER_SLOT - 1].ttl == 74 && weaponSlots[0].ammo == 0,
            "a second launch takes the next free slot");
    fireWeapon();
    require(projectiles[LAST_PLAYER_SLOT - 2].ttl == 0 && weaponSlots[0].ammo == 0,
            "an empty station does not launch");
    require(std::strcmp(hudMsgShown, "Sidewinder:0") == 0, "an empty station is reported");

    resetCombatState();
    loadWeapon(WPN_SIDEWINDER, 6);
    for (int i = 0; i < 5; ++i) fireWeapon();
    require(weaponSlots[0].ammo == 2, "no round is spent while four are in flight");

    resetCombatState();
    decoyCount[DECOY_CHAFF] = 5;
    for (int i = 0; i < 4; ++i) releaseDecoy(DECOY_CHAFF);
    require(decoyCount[DECOY_CHAFF] == 2, "no decoy is spent while three are out");

    // --- inhibits ------------------------------------------------------------
    resetCombatState();
    loadWeapon(WPN_SIDEWINDER, 2);
    ourRoll = 0x3001;
    fireWeapon();
    ourRoll = -0x3001;
    fireWeapon();
    ourRoll = 0;
    inLandingCorridor = 1;
    fireWeapon();
    inLandingCorridor = 0;
    ejected = 1;
    fireWeapon();
    ejected = 0;
    require(weaponSlots[0].ammo == 2 && projectiles[LAST_PLAYER_SLOT].ttl == 0,
            "steep bank, landing corridor and ejection inhibit launch");
    ourRoll = 0x3000;
    fireWeapon();
    require(weaponSlots[0].ammo == 1, "the bank limit itself still allows launch");

    // --- weapon-class specifics ----------------------------------------------
    resetCombatState();
    loadWeapon(WPN_MAVERICK, 1);
    groundTargetLock = 3;
    airTargetLock = 2;
    fireWeapon();
    require(projectiles[LAST_PLAYER_SLOT].targetLock == 3,
            "a Maverick remembers the locked ground target");
    require(projectiles[LAST_PLAYER_SLOT].ttl == 163,
            "class 6 weapons use the shorter flight-time scale");

    // Deliberate divergence: upstream re-acquires the nearest contact instead.
    resetCombatState();
    loadWeapon(WPN_SIDEWINDER, 1);
    groundTargetLock = 3;
    airTargetLock = 2;
    fireWeapon();
    require(projectiles[LAST_PLAYER_SLOT].targetLock == 2,
            "an air-to-air missile remembers the locked aircraft");

    resetCombatState();
    loadWeapon(WPN_ROCKEYE, 1);
    fireWeapon();
    require(projectiles[LAST_PLAYER_SLOT].ttl == 999 &&
                projectiles[LAST_PLAYER_SLOT].pitch == (int16)0xc000 &&
                projectiles[LAST_PLAYER_SLOT].speed == 1,
            "a retarded bomb drops straight down with no range limit");
}

void testAirToAir() {
    // The target is due north, so its bearing is exactly 0.
    resetCombatState();
    loadWeapon(WPN_SIDEWINDER, 1);
    placeAircraft(0, 0x4000, 0x4000 - 0x200, 5000);
    mapPlaneList[0].flags |= 0x800;
    airTargetLock = 0;
    curCombatMode = 1;
    fireWeapon();
    require(flyOut(LAST_PLAYER_SLOT), "the missile's flight ends");
    require((mapPlaneList[0].flags & OBJ_DESTROYED) != 0,
            "a Sidewinder kills a locked target due north");
    require(aircraftTypes[0].killCount == 1,
            "the kill is counted once");
    require(trackedTargetIsKilled == 1, "killing the locked target is flagged");
    require(eventCount == 1 && missionTrackRecords[0].type == 3 &&
                missionTrackRecords[0].arg == 0,
            "the kill is logged for the debrief");
    require(std::strcmp(viewMessageText, "MIG-23 hit by AIM-9") == 0, "the kill is announced");

    // Deliberate divergence: the shot stays on the aircraft locked at launch.
    resetCombatState();
    loadWeapon(WPN_SIDEWINDER, 1);
    placeAircraft(0, 0x4000 + 0x30, 0x4000 - 0x180, 5000);
    placeAircraft(1, 0x4000, 0x4000 - 0x300, 5000);
    airTargetLock = 1;
    fireWeapon();
    require(flyOut(LAST_PLAYER_SLOT), "the locked shot's flight ends");
    require((mapPlaneList[1].flags & OBJ_DESTROYED) != 0 &&
                (mapPlaneList[0].flags & OBJ_DESTROYED) == 0,
            "a locked shot ignores a nearer aircraft");

    resetCombatState();
    loadWeapon(WPN_SIDEWINDER, 1);
    placeAircraft(0, 0x4000, 0x4000 - 0x300, 5000);
    placeAircraft(1, 0x4000 + 0x30, 0x4000 - 0x180, 5000);
    fireWeapon();
    require(flyOut(LAST_PLAYER_SLOT), "the boresight shot's flight ends");
    require((mapPlaneList[1].flags & OBJ_DESTROYED) != 0 &&
                (mapPlaneList[0].flags & OBJ_DESTROYED) == 0,
            "an unlocked shot takes the nearest aircraft");

    resetCombatState();
    loadWeapon(WPN_SIDEWINDER, 1);
    placeAircraft(0, 0x4000, 0x4000 + 0x200, 5000);
    airTargetLock = 0;
    fireWeapon();
    require(flyOut(LAST_PLAYER_SLOT), "the missed shot's flight ends");
    require((mapPlaneList[0].flags & OBJ_DESTROYED) == 0 && eventCount == 0,
            "a target behind the launcher is not hit");
}

void testAirToGround() {
    resetCombatState();
    loadWeapon(WPN_MAVERICK, 1);
    placeGroundTarget(1, 0x4000, 0x4000 - 0x100);
    placeGroundTarget(2, 0x4000, 0x4000 - 0x200);
    groundTargetLock = 2;
    scaledAltitude = 1000;
    fireWeapon();
    require(flyOut(LAST_PLAYER_SLOT), "the Maverick's flight ends");
    require((targetObjectTable[2].flags & GROUND_DESTROYED) != 0 &&
                targetObjectTable[2].threatType == 0,
            "a Maverick destroys the locked ground target");
    require((targetObjectTable[1].flags & GROUND_DESTROYED) == 0,
            "a Maverick flies past an unlocked target");
    require(std::strcmp(viewMessageText, "Depot hit by AGM-65") == 0, "the hit is announced");

    // --- free-fall bomb impact ------------------------------------------------
    resetCombatState();
    placeGroundTarget(1, 0x4000 + 0x40, 0x4000);
    placeProjectile(FIRST_PLAYER_SLOT, SAM_FREEFALL, 0x4000, 0x4000, 10, 10, 0);
    projectiles[FIRST_PLAYER_SLOT].pitch = projectiles[FIRST_PLAYER_SLOT].targetRef = -0x3000;
    projectiles[FIRST_PLAYER_SLOT].weaponIdx = WPN_SLICK;
    projectiles[FIRST_PLAYER_SLOT].bombTarget = 1;
    require(flyOut(FIRST_PLAYER_SLOT), "the bomb lands");
    require((targetObjectTable[1].flags & GROUND_DESTROYED) != 0 && detonationAnimTimer == 8,
            "a bomb landing inside the blast radius destroys its target");
    require(std::strcmp(viewMessageText, "Depot destroyed by Slick") == 0,
            "the bomb's hit replaces the miss message");

    resetCombatState();
    placeGroundTarget(1, 0x4000 + 0x100, 0x4000);
    placeProjectile(FIRST_PLAYER_SLOT, SAM_FREEFALL, 0x4000, 0x4000, 10, 10, 0);
    projectiles[FIRST_PLAYER_SLOT].pitch = projectiles[FIRST_PLAYER_SLOT].targetRef = -0x3000;
    projectiles[FIRST_PLAYER_SLOT].weaponIdx = WPN_SLICK;
    projectiles[FIRST_PLAYER_SLOT].bombTarget = 1;
    require(flyOut(FIRST_PLAYER_SLOT), "the wide bomb lands");
    require((targetObjectTable[1].flags & GROUND_DESTROYED) == 0 && detonationAnimTimer == -3,
            "a bomb landing outside the blast radius only makes a short burst");

    // Every kind of bomb goes by the target that was locked when it was dropped.
    static const int bombs[] = {WPN_SLICK, WPN_ROCKEYE, WPN_PAVEWAY};
    for (int weapon : bombs) {
        resetCombatState();
        placeGroundTarget(1, 0x4000, 0x4000);
        loadWeapon(weapon, 2);
        groundTargetLock = 1;
        fireWeapon();
        groundTargetLock = -1;
        fireWeapon();
        require(projectiles[LAST_PLAYER_SLOT].bombTarget == 1 && projectiles[LAST_PLAYER_SLOT - 1].bombTarget == -1,
                "a bomb remembers its own target");
    }
}

void setupIncomingSam() {
    resetCombatState();
    placeProjectile(0, SAM_SA2, 0x4000, 0x4000 + 0x100, 5000, 31, 0);
    projectiles[0].targetRef = 1;
    targetObjectTable[1].flags = 0x10; // launching site keeps tracking
}

void testIncoming() {
    setupIncomingSam();
    require(flyOut(0), "the SAM's flight ends");
    require(std::strcmp(viewMessageText, "Hit by SA-2") == 0, "a tracking SAM hits the player");
    require(gunDamageTally == 2 && playerDamageMask != 0 && playerHitReceivedFlag == 1,
            "a hit does one more point of damage than the difficulty");
    require(eventCount == 1 && missionTrackRecords[0].type == 5 &&
                missionTrackRecords[0].arg == SAM_SA2,
            "the hit is logged with the weapon that caused it");

    setupIncomingSam();
    ownAircraftFlags = 0x1000;
    require(flyOut(0), "the training SAM's flight ends");
    require(gunDamageTally == 0 && playerDamageMask == 0 && eventCount == 0,
            "training mode takes no damage and logs no hit");

    setupIncomingSam();
    decoys[0].ttl = 100;
    decoys[0].mapX = jetCoarsePosX;
    decoys[0].mapY = jetCoarsePosY;
    require(flyOut(0), "the decoyed SAM's flight ends");
    require(gunDamageTally == 0 && eventCount == 0, "a SAM that hits the decoy does no damage");

    // --- close-range missile alert --------------------------------------------
    // Observed through the director camera, which the same branch cues. The
    // southbound case has missile heading and target bearing on opposite sides
    // of the 16-bit angle wrap.
    for (int southbound = 0; southbound < 2; ++southbound) {
        resetCombatState();
        directorMode = 2;
        placeProjectile(1, SAM_SA2, 0x4000 + 1, southbound ? 0x4000 - 50 : 0x4000 + 50,
                        5000, 20, southbound ? 0x7f00 : 0x0100);
        projectiles[1].targetRef = 1;
        updateProjectiles();
        require(directorEventDeadline != -1 && viewTargetRef == 1,
                southbound ? "a close southbound missile raises the alert"
                           : "a close northbound missile raises the alert");
    }
}

void testEnemyLaunch() {
    for (int southbound = 0; southbound < 2; ++southbound) {
        resetCombatState();
        scaledAltitude = 0x4000;
        planeSpec = 0;
        placeAircraft(0, 0x4000 + 8, southbound ? 0x4000 - 0x600 : 0x4000 + 0x600, 6000);
        mapPlaneList[0].heading = southbound ? 0x7f00 : 0x0100;
        mapPlaneList[0].weaponType = SAM_AA6;
        mapPlaneList[0].lockLevel = 0xc0;
        updateAircraftTracking(0);
        const struct Projectile &shot = projectiles[0];
        require(shot.ttl == 86 && shot.specIdx == SAM_AA6 && shot.speed == 37,
                southbound ? "a southbound fighter facing the player launches"
                           : "a northbound fighter facing the player launches");
        require(shot.mapX == mapPlaneList[0].mapX && shot.mapY == mapPlaneList[0].mapY &&
                    shot.alt == 5975 && shot.targetRef == 0,
                "an enemy missile starts at its launcher");
        require(std::strcmp(viewMessageText, "AA-6 fired by MIG-23") == 0, "the launch is announced");
    }

    resetCombatState();
    scaledAltitude = 0x4000;
    planeSpec = 0;
    placeAircraft(0, 0x4000, 0x4000 + 0x600, 6000);
    mapPlaneList[0].heading = 0x4000;
    mapPlaneList[0].weaponType = SAM_AA6;
    mapPlaneList[0].lockLevel = 0xc0;
    updateAircraftTracking(0);
    require(projectiles[0].ttl == 0, "a fighter facing away does not launch");
    require((mapPlaneList[0].flags & 8) != 0, "it still tracks the player");
}

void testDestruction() {
    // --- aircraft ---------------------------------------------------------------
    resetCombatState();
    placeAircraft(2, 0x1000, 0x2000, 3000);
    escortAircraftSlot = 2;
    destroyAircraft(2);
    destroyAircraft(2);
    require(aircraftTypes[0].killCount == 1 && eventCount == 1,
            "destroying an aircraft twice counts once");
    require(escortAircraftSlot == -1, "the padlock view releases a destroyed aircraft");
    require(shotDownPlaneX == 0x1000 && shotDownPlaneY == 0x2000 && shotDownPlaneHeight == 3000,
            "the wreck falls from where the aircraft was hit");

    // --- ground targets -----------------------------------------------------------
    resetCombatState();
    placeGroundTarget(1, 0x1000, 0x2000);
    placeGroundTarget(2, 0x1100, 0x2000);
    placeGroundTarget(3, 0x1200, 0x2000);
    targetObjectTable[1].flags = 0x1000;
    targetObjectTable[3].threatType = 0;
    targetData[0].targetIdx = 1;
    targetData[1].targetIdx = 9;
    destroyGroundTarget(1);
    destroyGroundTarget(1);
    require(eventCount == 1,
            "destroying a ground target twice counts once");
    require(missionTrackRecords[0].type == 0x81 && missionTrackRecords[0].arg == 1,
            "the primary target is marked in the log");
    require((ownAircraftFlags & 0x6000) == 0x4000 && waypointIndex == 2,
            "destroying the primary target advances the mission");
    destroyGroundTarget(2);
    require(missionTrackRecords[1].type == 1, "an ordinary target logs a plain kill");
    destroyGroundTarget(3);
    require(missionTrackRecords[2].type == 12, "an inactive target logs its own event type");

    // --- player damage ------------------------------------------------------------
    resetCombatState();
    difficulty = 3;
    damagePlayer();
    require(gunDamageTally == 4, "damage per hit scales with difficulty");
    demoMode = -1;
    damagePlayer();
    require(gunDamageTally == 4, "the player is safe while the autopilot flag is -1");
}

void testTakeoff() {
    resetCombatState();
    escortAircraftSlot = 0;
    placeGroundTarget(1, 0x1000, 0x2000);
    launchAircraft(0, 1);
    require(mapPlaneList[0].mapX == 0x1000 && mapPlaneList[0].mapY == 0x2000 + 30 &&
                mapPlaneList[0].alt == 12 && mapPlaneList[0].speed == 10,
            "an airfield takeoff starts at the runway end");
    require(mapPlaneList[0].heading == 0, "an airfield takeoff follows the runway");
    require(mapPlaneList[0].worldX == (int32)0x1000 << 5 &&
                mapPlaneList[0].worldY == (int32)(0x2000 + 30) << 5,
            "the fine position matches the map position");
    require(mapPlaneList[0].fuel == 12398, "flight time follows the type's range and speed");

    resetCombatState();
    placeGroundTarget(1, 0x1000, 0x2000);
    targetObjectTable[1].flags = 0x200; // carrier
    launchAircraft(0, 1);
    require(mapPlaneList[0].mapX == 0x1003 && mapPlaneList[0].mapY == 0x2000 - 12 &&
                mapPlaneList[0].alt == 140 && mapPlaneList[0].speed == 100,
            "a carrier takeoff starts at deck height with catapult speed");
    require((uint16)mapPlaneList[0].heading == 0xfc00, "a carrier takeoff follows the angled deck");
}

// A fighter the AI flies: idx 0 and the last four slots have special roles.
void placeFighter(int idx, int mapX, int mapY, int alt, int heading) {
    placeAircraft(idx, mapX, mapY, alt);
    mapPlaneList[idx].flags |= 1;
    mapPlaneList[idx].speed = 500;
    mapPlaneList[idx].fuel = 5000;
    mapPlaneList[idx].heading = heading;
    mapPlanesNumber = 10;
}

void alertFighters(int mapX, int mapY, int alt) {
    alertTimer = 5000;
    aimPointX = mapX;
    aimPointY = mapY;
    aimPointZ = alt;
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
        alertFighters(jetCoarsePosX, jetCoarsePosY, 5000);
        updateAircraft();
        const struct BulletTrack &round = tracerTrailList[8];
        require(round.posX != 0 && (southbound ? round.velY > 0 : round.velY < 0),
                southbound ? "a southbound fighter fires its gun at the player"
                           : "a northbound fighter fires its gun at the player");
    }

    resetCombatState();
    placeFighter(1, 0x4000, 0x4000 + 0x200, 5000, 0x1000);
    alertFighters(jetCoarsePosX, jetCoarsePosY, 5000);
    updateAircraft();
    require(tracerTrailList[8].posX == 0, "a fighter holds fire until its nose is on the player");

    resetCombatState();
    placeFighter(1, 0x4000, 0x4000 + 0x500, 5000, 0);
    alertFighters(jetCoarsePosX, jetCoarsePosY, 5000);
    updateAircraft();
    require(tracerTrailList[8].posX == 0 && pursuerCount == 1,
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
        jetCoarsePosX = 0x4000 + 0x10;
        jetCoarsePosY = 0x4000 + 0x1000;
        placeFighter(1, 0x4000, 0x4000, 6000, 0);
        placeGroundTarget(1, 0x4000 - 0x10, 0x4000 + 0x1000);
        placeGroundTarget(2, 0x4000 + 0x1000, 0x4000);
        mapObjTotal = 2;
        mapPlaneList[1].destIdx = 2;
        missionFrameTick = 0x38; // the tick on which slot 1 picks a destination
        updateAircraft();
        towardsPlayer += mapPlaneList[1].destIdx == 1;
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
        updateAircraft();
        ++frameTick;
        const int off = angleBetween(mapPlaneList[1].heading, bearing);
        if (off > widest) widest = off;
    }
    require(widest <= before + 0x200, "a fighter turns the short way through south");
    require(angleBetween(mapPlaneList[1].heading, bearing) < 0x800,
            "a fighter ends up flying towards its target");
    require(mapPlaneList[1].mapY > 0x2000 && mapPlaneList[1].mapX < 0x4000,
            "a fighter closes on its target");
    require(mapPlaneList[1].mapX == static_cast<uint16>(mapPlaneList[1].worldX >> 5),
            "the map position follows the fine position");

    // --- shot down ------------------------------------------------------------
    resetCombatState();
    placeFighter(1, 0x4000, 0x2000, 1000, 0);
    mapPlaneList[1].flags |= OBJ_DESTROYED;
    airTargetLock = 1;
    int steps = 0;
    while ((mapPlaneList[1].flags & OBJ_IN_FLIGHT) && steps < 60 * RATE) {
        updateAircraft();
        ++frameTick;
        ++steps;
    }
    require(steps < 60 * RATE && mapPlaneList[1].alt < 0, "a destroyed aircraft falls to the ground");
    require(airTargetLock == -1 && detonationAnimTimer == -8,
            "the crash releases the player's lock and shows an impact");

    // --- out of fuel ------------------------------------------------------------
    resetCombatState();
    placeFighter(1, 0x4000, 0x4000, 5000, 0);
    placeGroundTarget(3, 0x4000, 0x4000 - 0x1000);
    placeGroundTarget(4, 0x4000, 0x4000 + 0x400);
    placeGroundTarget(5, 0x4000, 0x4000 + 0x100);
    targetObjectTable[3].flags = targetObjectTable[4].flags = 1; // airfields
    firstBaseIndex = 6;
    mapPlaneList[1].fuel = 1;
    updateAircraft();
    require((mapPlaneList[1].flags & 4) != 0 && mapPlaneList[1].destIdx == 4,
            "a fighter low on fuel heads for the nearest airfield");

    // --- scramble -----------------------------------------------------------------
    resetCombatState();
    placeFighter(1, 0, 0, 0, 0);
    mapPlaneList[1].flags = 1; // on the ground
    placeGroundTarget(0, 0x3000, 0x4000);
    targetObjectTable[0].flags = 1;
    firstBaseIndex = 1;
    alertFighters(jetCoarsePosX, jetCoarsePosY, 5000);
    missionFrameTick = 0x110; // the tick on which slot 1 may launch
    updateAircraft();
    require((mapPlaneList[1].flags & OBJ_IN_FLIGHT) != 0 && mapPlaneList[1].mapX == 0x3000 &&
                lastSpawnTick == 0x110,
            "an alert scrambles a parked fighter from its airfield");
    require(std::strcmp(viewMessageText, "Depot - MIG-23 taking off") == 0, "the takeoff is announced");
}

// A returning aircraft flies to the approach point beside its base, then to the
// runway, rolls out and gives up its slot.
void testLanding() {
    resetCombatState();
    placeFighter(1, 0x4000, 0x3000, 5000, 0);
    placeGroundTarget(1, 0x4000, 0x4000);
    targetObjectTable[1].flags = TARGETF_AIRFIELD;
    mapPlaneList[1].destIdx = 1;
    mapPlaneList[1].fuel = 30000;
    mapPlaneList[1].flags |= AIRCRAFTF_RETURNING;
    int steps = 0;
    while (!(mapPlaneList[1].flags & AIRCRAFTF_APPROACH) && steps < 600 * RATE) {
        updateAircraft();
        ++frameTick;
        ++steps;
    }
    require(steps < 600 * RATE, "a returning aircraft reaches its approach point");
    require(std::abs(mapPlaneList[1].mapX - 0x4000) < 0x40 &&
                std::abs(mapPlaneList[1].mapY - 0x4500) < 0x40,
            "the approach point lies in line with the runway");
    while (!(mapPlaneList[1].flags & AIRCRAFTF_LANDED) && steps < 1200 * RATE) {
        updateAircraft();
        ++frameTick;
        ++steps;
    }
    require(steps < 1200 * RATE, "an aircraft on approach lands");
    require(std::abs(mapPlaneList[1].mapX - 0x4000) < 0x40 &&
                std::abs(mapPlaneList[1].mapY - 0x4000) < 0x40,
            "it lands on its own runway");

    // --- roll-out ---------------------------------------------------------------
    for (int carrier = 0; carrier < 2; ++carrier) {
        resetCombatState();
        placeFighter(1, 0x4000, 0x4000, 200, 0x123);
        placeGroundTarget(1, 0x4000, 0x4000);
        targetObjectTable[1].flags = carrier ? TARGETF_CARRIER : TARGETF_AIRFIELD;
        landingBaseIndex = 1;
        mapPlaneList[1].destIdx = 1;
        mapPlaneList[1].speed = 155;
        mapPlaneList[1].flags |= AIRCRAFTF_RETURNING | AIRCRAFTF_APPROACH;
        updateAircraft();
        require((mapPlaneList[1].flags & AIRCRAFTF_LANDED) != 0 && mapPlaneList[1].speed == 140,
                "a landed aircraft loses 120 units of speed a second");
        require(mapPlaneList[1].alt == (carrier ? 140 : 12),
                carrier ? "it rolls out at deck height" : "it rolls out at runway height");
        require(mapPlaneList[1].heading == 0 && mapPlaneList[1].pitch == 0 && mapPlaneList[1].bank == 0,
                "it rolls out level along the runway");
        for (int step = 0; step < 12; ++step) updateAircraft();
        require(mapPlaneList[1].flags == AIRCRAFTF_IN_USE, "a stopped aircraft gives up its slot");
    }

    // --- the landing base's own patrol ---------------------------------------------
    resetCombatState();
    placeFighter(9, 0x4000, 0x4000, 12, 0);
    placeGroundTarget(1, 0x4000, 0x4000);
    targetObjectTable[1].flags = TARGETF_AIRFIELD;
    mapPlaneList[9].destIdx = 1;
    mapPlaneList[9].speed = 110;
    mapPlaneList[9].flags |= AIRCRAFTF_RETURNING | AIRCRAFTF_APPROACH;
    updateAircraft();
    require(mapPlaneList[9].flags ==
                (AIRCRAFTF_IN_USE | AIRCRAFTF_PRESENT | AIRCRAFTF_RETURNING | AIRCRAFTF_TAKEOFF),
            "a patrol aircraft of the landing base takes off again");
    missionFrameTick = 100;
    for (int step = 0; step < 30 * RATE; ++step) {
        updateAircraft();
        ++frameTick;
    }
    require(mapPlaneList[9].alt > 300 && !(mapPlaneList[9].flags & AIRCRAFTF_TAKEOFF),
            "it climbs out until it is clear of the ground");
}

void testEscort() {
    // The lead flies north; slots 1 and 2 keep station on it from different sides.
    resetCombatState();
    placeAircraft(4, 0x4000, 0x6000, 6000);
    mapPlaneList[4].speed = 300;
    placeFighter(1, 0x4000 - 0x400, 0x6000, 5000, 0);
    placeFighter(2, 0x4000 + 0x400, 0x6000, 5000, 0);
    mapPlaneList[1].flags |= AIRCRAFTF_ESCORT;
    mapPlaneList[2].flags |= AIRCRAFTF_ESCORT;
    escortAircraftSlot = 4;
    for (int step = 0; step < 90 * RATE; ++step) {
        mapPlaneList[4].mapY = 0x6000 - step * 300 / (RATE * 16);
        updateAircraft();
        ++frameTick;
    }
    for (int slot = 1; slot <= 2; ++slot) {
        const int dx = mapPlaneList[slot].mapX - mapPlaneList[4].mapX;
        const int dy = mapPlaneList[slot].mapY - mapPlaneList[4].mapY;
        require(std::abs(dx) + std::abs(dy) < 0x400, "an escort stays with its lead");
        require(std::abs(mapPlaneList[slot].alt - (6000 + slot * 0x40)) < 1000,
                "an escort takes its place above the lead");
    }

    // A fresh alert pulls escorts off the lead; an old one does not.
    for (int fresh = 0; fresh < 2; ++fresh) {
        resetCombatState();
        placeAircraft(4, 0x4000, 0x2000, 5000);
        placeFighter(1, 0x4000, 0x4000, 5000, 0x1800);
        mapPlaneList[1].flags |= AIRCRAFTF_ESCORT;
        escortAircraftSlot = 4;
        alertFighters(0x4000, 0x6000, 5000);
        alertTimer = escortsAlertTimerFloor + (fresh ? 1 : 0);
        updateAircraft();
        require(fresh ? mapPlaneList[1].bank > 0 : mapPlaneList[1].bank < 0,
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
                difficulty = skill.difficulty;
                pursuersNear = 0;
                // Middle of the sector: the player's bearing relative to the nose.
                const int16 heading = static_cast<int16>(-(relBearing * 0x2000 + 0x1000));
                placeFighter(skill.idx, 0x4000, 0x4000 + 0x200, 10000, heading);
                ourHeading = static_cast<int16>(heading - ((aspect - 4) * 0x2000 + 0x1000));
                alertFighters(0x4000, 0x4000, 10000);
                updateAircraft();

                const int entry = maneuverTable[skill.tier][relBearing][aspect];
                const int bank = mapPlaneList[skill.idx].bank;
                const int pitch = mapPlaneList[skill.idx].pitch;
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
    std::memset(&tracerTrailList[slot], 0, sizeof(struct BulletTrack));
    tracerTrailList[slot].posX = (int32)mapX << 5;
    tracerTrailList[slot].posY = (int32)mapY << 5;
    tracerTrailList[slot].alt = alt;
}

const int ENEMY_ROUND = 8; // first enemy slot with bulletEntryCount == 8

void testGunHits() {
    // The original tested hits while drawing, so only rounds on the screen counted.
    static const ViewMode views[] = {VIEW_COCKPIT, VIEW_REAR, VIEW_EXT_SIDE};
    for (ViewMode view : views) {
        for (int behind = 0; behind < 2; ++behind) {
            const int y = behind ? 0x4000 + 0x100 : 0x4000 - 0x100;
            resetCombatState();
            curViewNo = view;
            placeAircraft(0, 0x4000, y, 5000);
            placeRound(0, 0x4000, y, 5000);
            checkBulletHits();
            require((mapPlaneList[0].flags & OBJ_DESTROYED) != 0 && aircraftTypes[0].killCount == 1,
                    "a round hits an aircraft in any view and direction");
            require(tracerTrailList[0].posX == 0, "a round that kills is spent");
            require(detonationAnimTimer == 8 && recentBlastSiteXPos == 0x4000 && recentBlastSiteYPos == y,
                    "a gun kill starts the long burst where the aircraft was hit");
            require(shotDownPlaneX == 0x4000 && shotDownPlaneY == y && shotDownPlaneHeight == 5000,
                    "a gun kill leaves a wreck where the aircraft was hit");
            require(std::strcmp(viewMessageText, "MIG-23 destroyed by gunfire") == 0, "a gun kill is announced");

            resetCombatState();
            curViewNo = view;
            placeRound(ENEMY_ROUND, 0x4000, behind ? 0x4000 + 4 : 0x4000 - 4, 5000);
            checkBulletHits();
            require(gunDamageTally == 2 && std::strcmp(viewMessageText, "Hit by gunfire") == 0,
                    "an enemy round hits the player from any direction");
        }
    }

    resetCombatState();
    placeAircraft(0, 0x4000, 0x4000 - 0x100, 5000);
    placeRound(ENEMY_ROUND, 0x4000, 0x4000 - 0x100, 5000);
    checkBulletHits();
    require(mapPlaneList[0].flags == OBJ_IN_FLIGHT, "enemy rounds pass their own aircraft");
    placeRound(0, 0x4000 + 0x40, 0x4000 - 0x100, 5000);
    checkBulletHits();
    require(mapPlaneList[0].flags == OBJ_IN_FLIGHT && detonationAnimTimer == 0, "a wide round misses");

    // --- wired into the sim step -------------------------------------------------
    // The round passes the target in the second of three steps with no frame drawn.
    resetCombatState();
    gameStartup = 2;
    mapPlanesNumber = 0;
    placeAircraft(4, 0x4000, 0x4000 - 100, 5000);
    mapPlanesNumber = 8;
    placeRound(5, 0x4000, 0x4000 - 40, 5000);
    tracerTrailList[5].velY = -40 << 5;
    frameTick = 0x101;
    for (int step = 0; step < 3; ++step) updateMission();
    require((mapPlaneList[4].flags & OBJ_DESTROYED) != 0,
            "a round hits in a step that was never drawn");
}

void testHitEffectTimer() {
    resetCombatState();
    detonationAnimTimer = -1;
    trackedTargetIsKilled = 1;
    tickHitEffect();
    require(detonationAnimTimer == 0 && trackedTargetIsKilled == 0, "the shortest burst lasts one step");

    detonationAnimTimer = 8;
    trackedTargetIsKilled = 1;
    for (int step = 0; step < 7; ++step) tickHitEffect();
    require(detonationAnimTimer == 1 && trackedTargetIsKilled == 1, "a kill burst is still going after 7 steps");
    tickHitEffect();
    require(detonationAnimTimer == 0 && trackedTargetIsKilled == 0, "a kill burst ends after 8 steps");

    // Several steps in one frame age it by as many steps.
    resetCombatState();
    gameStartup = 2;
    detonationAnimTimer = -8;
    frameTick = 0x101;
    for (int step = 0; step < 3; ++step) updateMission();
    require(detonationAnimTimer == -5, "the burst ages with every sim step");
}

void requestNextTarget(int16 &lock) {
    *(uint8 *)&lock |= 0x80;
}

void setupTargetSelect(int weaponType) {
    resetCombatState();
    curViewNo = VIEW_COCKPIT;
    eyeDirectionDelta = 0;
    nightMode = 0;
    rightPanelState = PANEL_TRACKCAM;
    curCombatMode = weaponType;
    lockHeldFlag = autoLockPauseFrames = 0;
}

void testGroundTargetSelect() {
    setupTargetSelect(WEAPONTYPE_AIR_TO_GROUND);
    targetData[0].targetIdx = targetData[1].targetIdx = 40;
    for (int idx = 0; idx < 8; ++idx) placeGroundTarget(idx, 0x4000, 0x4000 + 0x200);
    placeGroundTarget(4, 0x4000, 0x4000 - 0x300);
    placeGroundTarget(5, 0x4000, 0x4000 - 0x200);
    placeGroundTarget(6, 0x4000, 0x4000 - 0x100);
    placeGroundTarget(7, 0x4000 + 0x100, 0x4000 - 0x20);
    for (int idx = 0; idx < 8; ++idx) targetObjectTable[idx].threatType = 0;
    targetObjectTable[6].flags = TARGETF_DESTROYED;

    frameTick = 1;
    selectGroundTarget();
    require(groundTargetLock == 5, "the nearest intact target ahead is locked");
    targetObjectTable[4].mapY = 0x4000 - 0x180;
    selectGroundTarget();
    require(groundTargetLock == 5, "an automatic lock is held between renewals");
    frameTick = 0x10;
    selectGroundTarget();
    require(groundTargetLock == 4, "it moves to the nearest target every 16th step");
    targetObjectTable[4].mapY = 0x4000 - 0x300;
    selectGroundTarget();

    frameTick = 0x11;
    requestNextTarget(groundTargetLock);
    selectGroundTarget();
    require(groundTargetLock == 4 && lockHeldFlag != 0, "T designates the next target out");
    frameTick = 0x20;
    selectGroundTarget();
    require(groundTargetLock == 4, "a designated target is not replaced");
    requestNextTarget(groundTargetLock);
    selectGroundTarget();
    require(groundTargetLock == -1, "T past the last target releases the lock");

    targetObjectTable[4].threatType = 1;
    lockHeldFlag = 0;
    selectGroundTarget();
    require(groundTargetLock == 4, "an active radar site takes priority over a nearer target");
    targetData[0].targetIdx = 5;
    lockHeldFlag = 0;
    selectGroundTarget();
    require(groundTargetLock == 5, "a mission target takes priority over a radar site");

    setupTargetSelect(WEAPONTYPE_AIR_TO_AIR);
    placeGroundTarget(5, 0x4000, 0x4000 - 0x200);
    selectGroundTarget();
    require(groundTargetLock == -1, "air-to-air missiles do not select ground targets");

    // --- pause after a search that found nothing ------------------------------------
    setupTargetSelect(WEAPONTYPE_AIR_TO_GROUND);
    selectGroundTarget();
    require(groundTargetLock == -1 && autoLockPauseFrames == 4, "an empty search starts a pause");
    placeGroundTarget(5, 0x4000, 0x4000 - 0x200);
    frameTick = 1;
    computeCamera();
    for (int frame = 0; frame < 8; ++frame) updateTargetsAndDrawObjects();
    require(autoLockPauseFrames == 4, "drawing a frame does not use up the pause");
    for (int step = 0; step < 3; ++step) selectGroundTarget();
    require(groundTargetLock == -1, "the pause holds for three steps");
    selectGroundTarget();
    require(groundTargetLock == 5, "the fourth step searches again");
}

void testAirTargetSelect() {
    setupTargetSelect(WEAPONTYPE_AIR_TO_GROUND);
    placeAircraft(0, 0x4000, 0x4000 + 0x80, 5000);
    placeAircraft(1, 0x4000, 0x4000 - 0x300, 5000);
    placeAircraft(2, 0x4000, 0x4000 - 0x200, 5000);
    placeAircraft(3, 0x4000, 0x4000 - 0x100, 5000);
    mapPlaneList[3].speed = 0;
    selectAirTarget();
    require(airTargetLock == 2, "the nearest flying aircraft ahead is locked");
    mapPlaneList[1].mapY = 0x4000 - 0x180;
    selectAirTarget();
    require(airTargetLock == 1, "without a missile selected the nearest aircraft is always locked");

    curCombatMode = WEAPONTYPE_AIR_TO_AIR;
    mapPlaneList[1].mapY = 0x4000 - 0x300;
    selectAirTarget();
    require(airTargetLock == 1, "with a missile selected the lock is held");
    airTargetLock = 2;
    requestNextTarget(airTargetLock);
    selectAirTarget();
    require(airTargetLock == 1, "T moves the lock to the next aircraft out");
    requestNextTarget(airTargetLock);
    selectAirTarget();
    require(airTargetLock == -1, "T past the last aircraft releases the lock");
    selectAirTarget();
    require(airTargetLock == 2, "the next step starts again from the nearest");
    mapPlaneList[2].flags |= OBJ_DESTROYED;
    selectAirTarget();
    require(airTargetLock == 1, "the lock moves on when its target is shot down");

    curViewNo = VIEW_EXT_SIDE;
    requestNextTarget(airTargetLock);
    selectAirTarget();
    require(airTargetLock == -1, "outside views do not acquire a target");
}

// Half the width between the bars: the distance from the predicted impact to the target.
int bombSightRange(int roll) {
    setupTargetSelect(WEAPONTYPE_AIR_TO_GROUND);
    loadWeapon(WPN_SLICK, 1);
    scaledAltitude = 1000;
    altitude = 1000;
    ourRoll = roll;
    flightPathCueRow = 56;
    const int fall = computeBombFallPitch();
    const int throwRange = cosMul(fall, 1000) / (sinMul(-fall, 0x20) + 1);
    placeGroundTarget(1, 0x4000, 0x4000 - throwRange - 0x100);
    groundTargetLock = 1;
    cockpitVisible = 1;
    computeCamera();
    drawBombSight();
    return screenProjectedDist;
}

void testBombSight() {
    require(bombSightRange(0) == 0x100 >> 3, "the range bars show how far the bomb would miss");
    // Diverges from the original, which read an unset impact point here.
    require(bombSightRange(0x2800) == 0x100 >> 3, "the range bars still work when banked over 45 degrees");
    require(bombSightRange(-0x2800) == 0x100 >> 3, "the range bars work in both directions");
}

void placeSamSite(int distance) {
    resetCombatState();
    scaledAltitude = 0x4000;
    placeGroundTarget(1, 0x4000, 0x4000 + distance); // active == 1: SA-2
    threatObjCount = 2;
}

void testSamSites() {
    placeSamSite(0x800);
    for (int ping = 0; ping < 3; ++ping) {
        updateSiteTracking(1);
    }
    require(targetObjectTable[1].alertLevel == 192 && projectiles[0].ttl == 0,
            "a SAM site tracks for a while before it launches");
    require((targetObjectTable[1].flags & 0x10) != 0, "a tracking site is marked as such");
    updateSiteTracking(1);
    const struct Projectile &sam = projectiles[0];
    require(sam.ttl == 258 && sam.specIdx == SAM_SA2 && sam.targetRef == 1,
            "a fully alerted site launches its own missile type");
    require(sam.mapX == 0x4000 + 8 && sam.mapY == 0x4800 && sam.alt == 0 &&
                sam.fineX >> 5 == sam.mapX && sam.fineY >> 5 == sam.mapY,
            "the missile starts at the site");
    require(sam.heading == 0 && sam.pitch == 0x4000,
            "the missile climbs vertically, facing the player");
    require(std::strcmp(viewMessageText, "Depot firing SA-2") == 0, "the launch is announced");

    placeSamSite(0x800);
    targetObjectTable[1].alertLevel = 255;
    pursuersNear = 2;
    updateSiteTracking(1);
    require(projectiles[0].ttl == 0, "sites hold fire while enough fighters are engaged");

    placeSamSite(0x3f00);
    scaledAltitude = 0;
    targetObjectTable[1].alertLevel = 0x18;
    targetObjectTable[1].flags = 0x10;
    updateSiteTracking(1);
    require(targetObjectTable[1].alertLevel == 8 && (targetObjectTable[1].flags & 0x10) == 0,
            "a site that cannot see the player loses track and calms down");
    updateSiteTracking(1);
    require(targetObjectTable[1].alertLevel == 0, "a calm site does not go below zero alert");

    // --- radar sweep scheduling -------------------------------------------------
    placeSamSite(0x800);
    targetObjectTable[1].timer = 5;
    updateThreatSites();
    require(targetObjectTable[1].alertLevel == 64 && (targetObjectTable[1].flags & 2) != 0,
            "a site sweeps when its timer comes up");
    placeSamSite(0x800);
    updateThreatSites();
    require(targetObjectTable[1].timer == 64 && targetObjectTable[1].alertLevel == 0,
            "a calm site waits eight seconds between sweeps");
    placeSamSite(0x800);
    targetObjectTable[1].timer = 5;
    targetObjectTable[1].flags = GROUND_DESTROYED | 2;
    updateThreatSites();
    require(targetObjectTable[1].alertLevel == 0 && (targetObjectTable[1].flags & 2) == 0,
            "a destroyed site stops sweeping");
}

} // namespace

int main() {
    test_headless_init();
    gfx_videoInit();
    g_eg2dBacking = gfx_allocImage(320, 200);
    static struct GameComm comm = {};
    static struct Game game = {};
    commonInfo = &comm;
    gameVars = &game;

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
