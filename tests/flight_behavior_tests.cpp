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
const int KNOT = 27; // airspeed units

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
    std::memset(targetObjectTable, 0, sizeof(targetObjectTable));
    std::memset(targetData, 0, sizeof(struct Target) * 2);
    std::memset(oldSnapshotsRing, 0, sizeof(struct ViewSnapshot) * 16);
    commonInfo = &comm;
    gameVars = &game;
    gameStartup = 2;
    framesPerSecond = RATE;
    cockpitVisible = 0;
    frameTick = 1;
    missionFrameTick = 0;
    missionDoneSignal[0] = 0;
    difficulty = 1;
    ownAircraftFlags = PLAYERF_GEAR_UP;
    gearAutoRaiseArmed = 0;
    inputDisabled = 0;
    kbdSensitivity = 2;
    releaseStick();
    demoMode = 0;
    autopilotAltitude = 0;
    directorMode = 0;
    navBearingAngle = 0;
    waypointIndex = 1;
    ejected = 0;
    pilotViewZMap = 0;
    smokeSourceIdx = -1;
    gunDamageTally = 0;
    shotFiredFlag = 1; // no pull-up assist
    arrestingWireSnagged = 0;
    autoLandingActive = 0;
    inLandingCorridor = 0;
    surfaceGroundHeight = 0;
    curCombatMode = WEAPONTYPE_AIR_TO_AIR;
    airTargetLock = -1;
    altitude = scaledAltitude = 5000;
    airspeed = 400 * KNOT;
    currentSpeedKnots = 400;
    throttle = jetThrottleSpeed = 70;
    fuelRemaining = 10000;
    stallSpeedScaled = 0;
    flightPathPitchOffset = 0;
    playerJetFinePosX = playerJetFinePosY = (int32)0x4000 << 5;
    jetCoarsePosX = jetCoarsePosY = 0x4000;
    rotationCounter = 0;
    ourHeading = ourPitch = ourRoll = 0;
    rebuildOrientation();
    orientationDirty = 0;
}

void fly(int steps) {
    for (int i = 0; i < steps; ++i) {
        stepFlightModel();
        ++frameTick;
        if (frameTick % RATE == 0) ++missionFrameTick;
    }
}

void expectState(const char *scenario, const FlightState &want) {
    const FlightState got = {(int)altitude, (int)currentSpeedKnots, (int16)ourHeading, (int16)ourPitch, (int16)ourRoll,
                             totalAccelX16, jetThrottleSpeed, fuelRemaining,
                             (int)(playerJetFinePosX - ((int32)0x4000 << 5)), (int)(playerJetFinePosY - ((int32)0x4000 << 5))};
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
    require(playerJetFinePosY > ((int32)0x4000 << 5), "level flight north moves north");

    resetFlight();
    holdKey(SDL_SCANCODE_RIGHT, true);
    fly(RATE / 2);
    require((int16)ourRoll != 0, "stick to the side rolls the aircraft");
    holdKey(SDL_SCANCODE_RIGHT, false);
    holdKey(SDL_SCANCODE_DOWN, true);
    fly(4 * RATE);
    expectState("banked turn", {7150, 342, 16138, 12146, 14012, 71, 70, 9984, 1158, 3161});

    resetFlight();
    holdKey(SDL_SCANCODE_UP, true);
    fly(2 * RATE);
    require((int16)ourPitch < 0, "stick forward lowers the nose");
    expectState("dive", {4630, 421, 0, -3827, 0, 9, 70, 9992, 0, 2151});
}

void testEngine() {
    resetFlight();
    throttle = 100;
    fly(10 * RATE);
    require(jetThrottleSpeed == 100, "the engine spools up to the set thrust");
    expectState("full thrust", {5015, 509, 0, 0, 0, 16, 100, 9925, 0, 12232});

    resetFlight();
    gunDamageTally = 20;
    throttle = jetThrottleSpeed = 100;
    fly(1);
    require(throttle == 0x90 - 20 * 4, "battle damage limits the thrust");

    resetFlight();
    fuelRemaining = 0;
    fly(1);
    require(jetThrottleSpeed == 0 && fuelRemaining == 0, "the engine stops without fuel");

    resetFlight();
    throttle = jetThrottleSpeed = 0;
    airspeed = 110 * KNOT;
    fly(4 * RATE);
    require((int16)ourPitch < 0 && altitude < 5000, "a stalled aircraft drops its nose and sinks");
    expectState("stall", {4674, 96, 0, -2763, 0, 16, 0, 10000, 0, 1045});
}

void testAutopilot() {
    resetFlight();
    autopilotAltitude = 6000;
    navBearingAngle = 0x2000;
    fly(20 * RATE);
    expectState("autopilot turn and climb", {5987, 412, 7282, 42, 1884, 17, 70, 9920, 8607, 18518});

    // Approach to a carrier 0x200 map units to the north.
    resetFlight();
    autopilotAltitude = 2000;
    waypointIndex = 3;
    startYDirection = 1;
    targetData[1].baseIdx = 1;
    targetObjectTable[1].flags = TARGETF_CARRIER | TARGETF_FRIENDLY;
    targetObjectTable[1].mapX = 0x4000;
    targetObjectTable[1].mapY = 0x4000 - 0x200;
    fly(10 * RATE);
    expectState("carrier approach", {2444, 381, 0, -2945, 0, 16, 35, 9985, 0, 10048});

    // On the ground the approach cuts the engine and brakes.
    resetFlight();
    autopilotAltitude = 2000;
    waypointIndex = 3;
    startYDirection = 1;
    altitude = scaledAltitude = 0;
    fly(1);
    require(throttle == 0 && (ownAircraftFlags & PLAYERF_BRAKES), "touching down cuts the engine and brakes");
}

void testGround() {
    resetFlight();
    altitude = scaledAltitude = 0;
    ownAircraftFlags = PLAYERF_BRAKES;
    airspeed = 150 * KNOT;
    currentSpeedKnots = 150;
    throttle = jetThrottleSpeed = 0;
    fly(3 * RATE);
    require(altitude == 0 && ourPitch == 0 && ourRoll == 0, "a rolling aircraft stays level on the ground");
    expectState("braking on the runway", {0, 38, 0, 0, 0, 16, 0, 10000, 0, 717});

    resetFlight();
    altitude = scaledAltitude = 0;
    ownAircraftFlags = 0;
    airspeed = 0;
    currentSpeedKnots = 0;
    throttle = 100;
    jetThrottleSpeed = 0;
    holdKey(SDL_SCANCODE_DOWN, true);
    fly(12 * RATE);
    require(altitude > 0, "full thrust and back stick take off");
}

void testEjection() {
    resetFlight();
    ejected = 1;
    pilotViewZMap = 5000;
    fly(3 * RATE);
    require(ejected == 1 + 3 * RATE, "the ejection timer advances every step");
    expectState("abandoned aircraft", {4708, 394, -4922, -1983, -24495, 36, 70, 9992, -319, 3080});
    require(pilotViewZMap > 5000, "the seat first rises");
    fly(5 * RATE);
    require(pilotViewZMap < 5000, "then the pilot drifts down");
}

void testSeeker() {
    resetFlight();
    fly(RATE);
    require(missileSeekerCirclePosX == 0 && missileSeekerCirclePosY == 0, "the seeker is centred in level flight");
    holdKey(SDL_SCANCODE_DOWN, true);
    fly(RATE);
    require(missileSeekerCirclePosX == 0 && missileSeekerCirclePosY > 0, "the seeker trails a pull-up");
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
