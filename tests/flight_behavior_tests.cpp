// EGAME flight model tests (LINK_CORE + headless).
//
// Each scenario flies the real stepFlightModel() for a few seconds and compares the
// aircraft state with reference values recorded from the model. A deliberate handling
// change is expected to move them: check the flight by hand, then record the new
// values (a failing scenario prints them in the format used below).
// Gear-down speeds above 200 knots and realism > 0 add random turbulence, so the
// scenarios stay clear of both.
#include "comm.h"
#include "const.h"
#include "egcode.h"
#include "egdata.h"
#include "egflight.h"
#include "egmath.h"
#include "egtypes.h"
#include "headless.h"
#include "inttype.h"
#include "struct.h"

#include <cstdlib>
#include <cstring>
#include <iostream>

extern void stepFlightModel(void);
extern void rebuildOrientation();

namespace {

const int RATE = 15; // sim steps per second, as in flight
const int KNOT = 27; // g_velocity units

struct GameComm comm;
struct Game game;
int failures = 0;

struct FlightState {
    int alt, knots, head, pitch, roll, gees, thrust, fuel, east, north;
};

// The key pump samples the held arrow keys into the virtual stick on every step.
void holdKey(SDL_Scancode scancode, bool down) {
    const_cast<bool *>(SDL_GetKeyboardState(nullptr))[scancode] = down;
}

void releaseStick() {
    for (SDL_Scancode key : {SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_UP, SDL_SCANCODE_DOWN}) {
        holdKey(key, false);
    }
}

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << "\n";
        ++failures;
    }
}

// Level flight north at 5000 ft and 400 knots, gear up, stick centred.
void resetFlight() {
    std::memset(&comm, 0, sizeof(comm));
    std::memset(&game, 0, sizeof(game));
    std::memset(g_mapTargets, 0, sizeof(g_mapTargets));
    std::memset(g_targetSlots, 0, sizeof(struct TargetSlot) * 2);
    std::memset(g_viewSnapshotRing, 0, sizeof(struct ViewSnapshot) * 16);
    commData = &comm;
    gameData = &game;
    g_initPhase = 2;
    g_frameRateScaling = RATE;
    g_hudVisible = 0;
    frameTick = 1;
    g_missionTick = 0;
    g_missionEndedFlag[0] = 0;
    g_difficulty = 1;
    g_playerPlaneFlags = PLAYERF_GEAR_UP;
    g_gearDownArmed = 0;
    g_joyCalibTimer = 0;
    g_inputDisabled = 0;
    g_kbdSensitivity = 2;
    releaseStick();
    g_autopilotEngaged = 0;
    g_autopilotAltitude = 0;
    g_directorMode = 0;
    g_waypointBearing = 0;
    waypointIndex = 1;
    g_ejectState = 0;
    g_crashCamZ = 0;
    g_smokeSourceIdx = -1;
    g_gunHits = 0;
    g_gunFiredFlag = 1; // no pull-up assist
    g_autoCrashDive = 0;
    g_autoLandingActive = 0;
    g_inLandingCorridor = 0;
    g_groundAltitude = 0;
    g_currentWeaponType = WEAPONTYPE_AIR_TO_AIR;
    g_airTargetLock = -1;
    g_altitude = g_playerViewAlt = 5000;
    g_velocity = 400 * KNOT;
    g_knots = 400;
    g_setThrust = g_thrust = 70;
    g_fuelRemaining = 10000;
    g_stallSpeed = 0;
    g_rollPitchTrim = 0;
    g_playerWorldX = g_playerWorldY = (int32)0x4000 << 5;
    g_playerMapX = g_playerMapY = 0x4000;
    g_rotationCounter = 0;
    g_ourHead = g_ourPitch = g_ourRoll = 0;
    rebuildOrientation();
    g_orientationDirty = 0;
}

void fly(int steps) {
    for (int i = 0; i < steps; ++i) {
        stepFlightModel();
        ++frameTick;
        if (frameTick % RATE == 0) ++g_missionTick;
    }
}

void expectState(const char *scenario, const FlightState &want) {
    const FlightState got = {(int)g_altitude, (int)g_knots, (int16)g_ourHead, (int16)g_ourPitch, (int16)g_ourRoll,
                             g_gees, g_thrust, g_fuelRemaining,
                             (int)(g_playerWorldX - ((int32)0x4000 << 5)), (int)(g_playerWorldY - ((int32)0x4000 << 5))};
    if (std::memcmp(&got, &want, sizeof(got)) != 0) {
        std::cerr << "failed: " << scenario << " got {" << got.alt << ", " << got.knots << ", " << got.head << ", "
                  << got.pitch << ", " << got.roll << ", " << got.gees << ", " << got.thrust << ", " << got.fuel << ", "
                  << got.east << ", " << got.north << "}\n";
        ++failures;
    }
}

void testControls() {
    resetFlight();
    fly(5 * RATE);
    expectState("level flight", {5000, 413, 0, 0, 0, 16, 70, 9984, 0, 5466});
    require(g_playerWorldY > ((int32)0x4000 << 5), "level flight north moves north");

    resetFlight();
    holdKey(SDL_SCANCODE_RIGHT, true);
    fly(RATE / 2);
    require((int16)g_ourRoll != 0, "stick to the side rolls the aircraft");
    holdKey(SDL_SCANCODE_RIGHT, false);
    holdKey(SDL_SCANCODE_DOWN, true);
    fly(4 * RATE);
    expectState("banked turn", {7150, 342, 16138, 12146, 14012, 71, 70, 9984, 1158, 3161});

    resetFlight();
    holdKey(SDL_SCANCODE_UP, true);
    fly(2 * RATE);
    require((int16)g_ourPitch < 0, "stick forward lowers the nose");
    expectState("dive", {4630, 421, 0, -3827, 0, 9, 70, 9992, 0, 2151});
}

void testEngine() {
    resetFlight();
    g_setThrust = 100;
    fly(10 * RATE);
    require(g_thrust == 100, "the engine spools up to the set thrust");
    expectState("full thrust", {5015, 509, 0, 0, 0, 16, 100, 9925, 0, 12232});

    resetFlight();
    g_gunHits = 20;
    g_setThrust = g_thrust = 100;
    fly(1);
    require(g_setThrust == 0x90 - 20 * 4, "battle damage limits the thrust");

    resetFlight();
    g_fuelRemaining = 0;
    fly(1);
    require(g_thrust == 0 && g_fuelRemaining == 0, "the engine stops without fuel");

    resetFlight();
    g_setThrust = g_thrust = 0;
    g_velocity = 110 * KNOT;
    fly(4 * RATE);
    require((int16)g_ourPitch < 0 && g_altitude < 5000, "a stalled aircraft drops its nose and sinks");
    expectState("stall", {4674, 96, 0, -2763, 0, 16, 0, 10000, 0, 1045});
}

void testAutopilot() {
    resetFlight();
    g_autopilotAltitude = 6000;
    g_waypointBearing = 0x2000;
    fly(20 * RATE);
    expectState("autopilot turn and climb", {5987, 412, 7282, 42, 1884, 17, 70, 9920, 8607, 18518});

    // Approach to a carrier 0x200 map units to the north.
    resetFlight();
    g_autopilotAltitude = 2000;
    waypointIndex = 3;
    g_takeoffNorthDir = 1;
    g_targetSlots[1].viewIndex = 1;
    g_mapTargets[1].flags = TARGETF_CARRIER | TARGETF_FRIENDLY;
    g_mapTargets[1].mapX = 0x4000;
    g_mapTargets[1].mapY = 0x4000 - 0x200;
    fly(10 * RATE);
    expectState("carrier approach", {2444, 381, 0, -2945, 0, 16, 35, 9985, 0, 10048});

    // On the ground the approach cuts the engine and brakes.
    resetFlight();
    g_autopilotAltitude = 2000;
    waypointIndex = 3;
    g_takeoffNorthDir = 1;
    g_altitude = g_playerViewAlt = 0;
    fly(1);
    require(g_setThrust == 0 && (g_playerPlaneFlags & PLAYERF_BRAKES), "touching down cuts the engine and brakes");
}

void testGround() {
    resetFlight();
    g_altitude = g_playerViewAlt = 0;
    g_playerPlaneFlags = PLAYERF_BRAKES;
    g_velocity = 150 * KNOT;
    g_knots = 150;
    g_setThrust = g_thrust = 0;
    fly(3 * RATE);
    require(g_altitude == 0 && g_ourPitch == 0 && g_ourRoll == 0, "a rolling aircraft stays level on the ground");
    expectState("braking on the runway", {0, 38, 0, 0, 0, 16, 0, 10000, 0, 717});

    resetFlight();
    g_altitude = g_playerViewAlt = 0;
    g_playerPlaneFlags = 0;
    g_velocity = 0;
    g_knots = 0;
    g_setThrust = 100;
    g_thrust = 0;
    holdKey(SDL_SCANCODE_DOWN, true);
    fly(12 * RATE);
    require(g_altitude > 0, "full thrust and back stick take off");
}

void testEjection() {
    resetFlight();
    g_ejectState = 1;
    g_crashCamZ = 5000;
    fly(3 * RATE);
    require(g_ejectState == 1 + 3 * RATE, "the ejection timer advances every step");
    expectState("abandoned aircraft", {4708, 394, -4922, -1983, -24495, 36, 70, 9992, -319, 3080});
    require(g_crashCamZ > 5000, "the seat first rises");
    fly(5 * RATE);
    require(g_crashCamZ < 5000, "then the pilot drifts down");
}

void testSeeker() {
    resetFlight();
    fly(RATE);
    require(g_aamSeekerX == 0 && g_aamSeekerY == 0, "the seeker is centred in level flight");
    holdKey(SDL_SCANCODE_DOWN, true);
    fly(RATE);
    require(g_aamSeekerX == 0 && g_aamSeekerY > 0, "the seeker trails a pull-up");
}

} // namespace

int main() {
    test_headless_init();
    require(SDL_Init(SDL_INIT_VIDEO), "SDL initializes headless");

    testControls();
    testEngine();
    testAutopilot();
    testGround();
    testEjection();
    testSeeker();

    if (failures != 0) return 1;
    std::cout << "flight_behavior_tests passed\n";
    return 0;
}
