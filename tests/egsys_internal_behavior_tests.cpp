#include "egdata.h"
#include "egtypes.h"
#include "struct.h"

#include <cstdlib>
#include <cstring>
#include <iostream>

// Reach egsys.c's file-local interpolation internals (camera/object snapshot +
// lerp helpers) directly. The rest of the game is linked from f15se2_core, so
// the externals these reference resolve to the real implementations.
#include "../src/egsys.c"

namespace {

// Behavior-sensitive constants are named here or explained at the use site.
// Remaining numeric literals are fixture data, indices, loop/math mechanics,
// or zero/null/sentinel resets.
enum EgSysInternalOriginalConstant : int {
    kTestFailureExitCode = 1,
    kFrameRateScalingFour = 4,
    kFrameRateScalingZero = 0,
    kHalfNumerator = 1,
    kHalfDenominator = 2,
    kTeleportGuard = 0x2000,
    kAliveFlag = 2,
    kSimObjectClampCount = 20,
    kProjectileSlot = 2,
    kProjectilePrevTtl = 10,
    kProjectileNextTtl = 9,
};

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(kTestFailureExitCode);
    }
}

void seedCameraState(int base) {
    playerJetFinePosX = base + 10;
    playerJetFinePosY = base + 20;
    scaledAltitude = static_cast<int16>(base + 30);
    ourHeading = static_cast<int16>(base + 40);
    ourPitch = base + 50;
    ourRoll = static_cast<int16>(base + 60);
    jetCoarsePosX = static_cast<int16>(base + 70);
    jetCoarsePosY = static_cast<int16>(base + 80);
    pilotViewXMap = static_cast<int16>(base + 90);
    pilotViewYMap = static_cast<int16>(base + 100);
    pilotViewZMap = static_cast<int16>(base + 110);
    shotDownPlaneX = static_cast<int16>(base + 120);
    shotDownPlaneY = static_cast<int16>(base + 130);
    shotDownPlaneHeight = static_cast<int16>(base + 140);
}

void clearObjects() {
    std::memset(mapPlaneList, 0, sizeof(struct Aircraft) * 20);
    std::memset(projectiles, 0, sizeof(struct Projectile) * 12);
}

} // namespace

int main() {
    CamSnapshot prev = {};
    CamSnapshot next = {};
    SimObjSnap simPrev[SIM_OBJ_MAX] = {};
    SimObjSnap simNext[SIM_OBJ_MAX] = {};
    ProjSnap projPrev[PROJ_MAX] = {};
    ProjSnap projNext[PROJ_MAX] = {};

    require(iabs32(-123456) == 123456 && iabs32(123456) == 123456,
            "iabs32 preserves signed absolute value behavior");
    require(lerpLinear(100, 200, kHalfNumerator, kHalfDenominator) == 150,
            "lerpLinear uses truncating integer interpolation");
    require(lerpAngle(0x0100, 0xFF00, kHalfNumerator, kHalfDenominator) == 0,
            "lerpAngle follows the original shortest signed 16-bit arc");

    framesPerSecond = kFrameRateScalingFour;
    require(simStepNsNow() == NS_PER_SEC / kFrameRateScalingFour,
            "simStepNsNow divides one second by frameRateScaling");
    framesPerSecond = kFrameRateScalingZero;
    require(simStepNsNow() == NS_PER_SEC,
            "simStepNsNow clamps zero scaling to one step per second");

    seedCameraState(1000);
    camCapture(&prev);
    seedCameraState(2000);
    camCapture(&next);
    camApplyInterp(&prev, &next, kHalfNumerator, kHalfDenominator);
    require(playerJetFinePosX == 1510 &&
                playerJetFinePosY == 1520 &&
                scaledAltitude == 1530 &&
                ourPitch == 1550 &&
                jetCoarsePosX == 1570 &&
                pilotViewZMap == 1610 &&
                shotDownPlaneX == 1620 &&
                shotDownPlaneHeight == 1640,
            "camApplyInterp interpolates camera, map, crash, and wreck state");
    camRestore(&next);
    require(playerJetFinePosX == 2010 &&
                jetCoarsePosY == 2080 &&
                shotDownPlaneHeight == 2140,
            "camRestore restores the authoritative next camera snapshot");

    prev.head = 0x0100;
    next.head = 0xFF00;
    prev.pitch = 0x0100;
    next.pitch = 0xFF00;
    prev.roll = 0x0100;
    next.roll = 0xFF00;
    prev.wreckAlt = 100;
    next.wreckAlt = 100;
    camApplyInterp(&prev, &next, kHalfNumerator, kHalfDenominator);
    require(ourHeading == 0 &&
                ourPitch == 0 &&
                ourRoll == 0,
            "camApplyInterp interpolates angles through 16-bit wraparound");

    prev.wreckX = 0;
    prev.wreckY = 0;
    prev.wreckAlt = 100;
    next.wreckX = kTeleportGuard;
    next.wreckY = 0;
    next.wreckAlt = 80;
    shotDownPlaneX = 77;
    shotDownPlaneY = 88;
    shotDownPlaneHeight = 99;
    camApplyInterp(&prev, &next, kHalfNumerator, kHalfDenominator);
    require(shotDownPlaneX == 77 &&
                shotDownPlaneY == 88 &&
                shotDownPlaneHeight == 99,
            "camApplyInterp skips wreck interpolation across teleport-sized jumps");

    clearObjects();
    mapPlanesNumber = -1;
    require(simObjCount() == 0, "simObjCount clamps negative object count to zero");
    mapPlanesNumber = 50;
    require(simObjCount() == kSimObjectClampCount,
            "simObjCount clamps object count to the snapshot array capacity");

    mapPlanesNumber = 1;
    mapPlaneList[0].worldX = 1000;
    mapPlaneList[0].worldY = 2000;
    mapPlaneList[0].mapX = 31;
    mapPlaneList[0].mapY = 62;
    mapPlaneList[0].alt = 300;
    mapPlaneList[0].heading = 0x0100;
    mapPlaneList[0].pitch = 0x0200;
    mapPlaneList[0].bank = 0x0300;
    mapPlaneList[0].flags = kAliveFlag;
    projectiles[kProjectileSlot].mapX = 100;
    projectiles[kProjectileSlot].mapY = 200;
    projectiles[kProjectileSlot].fineX = 100 << 5;
    projectiles[kProjectileSlot].fineY = 200 << 5;
    projectiles[kProjectileSlot].alt = 300;
    projectiles[kProjectileSlot].heading = 0x0100;
    projectiles[kProjectileSlot].pitch = 0x0200;
    projectiles[kProjectileSlot].ttl = kProjectilePrevTtl;
    objCapture(simPrev, projPrev);

    mapPlaneList[0].worldX = 1200;
    mapPlaneList[0].worldY = 2400;
    mapPlaneList[0].mapX = 37;
    mapPlaneList[0].mapY = 75;
    mapPlaneList[0].alt = 500;
    mapPlaneList[0].heading = 0x0300;
    mapPlaneList[0].pitch = 0x0400;
    mapPlaneList[0].bank = 0x0500;
    mapPlaneList[0].flags = kAliveFlag;
    projectiles[kProjectileSlot].mapX = 300;
    projectiles[kProjectileSlot].mapY = 600;
    projectiles[kProjectileSlot].fineX = 300 << 5;
    projectiles[kProjectileSlot].fineY = 600 << 5;
    projectiles[kProjectileSlot].alt = 900;
    projectiles[kProjectileSlot].heading = 0x0300;
    projectiles[kProjectileSlot].pitch = 0x0400;
    projectiles[kProjectileSlot].ttl = kProjectileNextTtl;
    objCapture(simNext, projNext);

    objApplyInterp(simPrev, simNext, projPrev, projNext, kHalfNumerator, kHalfDenominator);
    require(mapPlaneList[0].worldX == 1100 &&
                mapPlaneList[0].worldY == 2200 &&
                mapPlaneList[0].mapX == static_cast<uint16>(1100 >> 5) &&
                mapPlaneList[0].mapY == static_cast<uint16>(2200 >> 5) &&
                mapPlaneList[0].alt == 400 &&
                mapPlaneList[0].heading == 0x0200 &&
                projectiles[kProjectileSlot].mapX == 200 &&
                projectiles[kProjectileSlot].mapY == 400 &&
                projectiles[kProjectileSlot].alt == 600 &&
                projectiles[kProjectileSlot].heading == 0x0200,
            "objApplyInterp interpolates alive objects and one-step projectiles");

    objRestore(simNext, projNext);
    require(mapPlaneList[0].worldX == 1200 &&
                mapPlaneList[0].mapX == 37 &&
                projectiles[kProjectileSlot].mapX == 300 &&
                projectiles[kProjectileSlot].ttl == kProjectileNextTtl,
            "objRestore restores authoritative object and projectile snapshots");

    simPrev[0].alive = 0;
    mapPlaneList[0].worldX = 777;
    objApplyInterp(simPrev, simNext, projPrev, projNext, kHalfNumerator, kHalfDenominator);
    require(mapPlaneList[0].worldX == 777,
            "objApplyInterp skips inactive previous sim objects");
    simPrev[0].alive = 1;
    simPrev[0].worldX = 0;
    simPrev[0].worldY = 0;
    simNext[0].alive = 1;
    simNext[0].worldX = kTeleportGuard;
    simNext[0].worldY = 0;
    mapPlaneList[0].worldX = 888;
    objApplyInterp(simPrev, simNext, projPrev, projNext, kHalfNumerator, kHalfDenominator);
    require(mapPlaneList[0].worldX == 888,
            "objApplyInterp skips original teleport-sized object movement");
    projNext[kProjectileSlot].ttl = kProjectilePrevTtl;
    projectiles[kProjectileSlot].mapX = 555;
    objApplyInterp(simNext, simNext, projPrev, projNext, kHalfNumerator, kHalfDenominator);
    require(projectiles[kProjectileSlot].mapX == 555,
            "objApplyInterp skips projectiles whose ttl did not decrement by one");

    std::cout << "egsys_internal_behavior_tests passed\n";
    return 0;
}
