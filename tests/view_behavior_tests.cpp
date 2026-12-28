#include "egcode.h"
#include "egdata.h"
#include "egflight.h"
#include "inttype.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>

// selectColorLut lives in eg3dview.c; the surrounding render orchestration
// (render3DView) moved to the r3d backend seam and is no longer isolable here.
extern void selectColorLut(int16 idx);
extern void computeAttitudeAngles(void);

namespace {

// Behavior-sensitive constants are named here or explained at the use site.
enum ViewOriginalConstant : int {
    kPaletteRecordBytes = 16,     // one 16-entry colour-remap record
    kGuardSentinel = 0xAB,        // canary just past the copied record
    kTestFailureExitCode = 1,
};

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(kTestFailureExitCode);
    }
}

// Flies one loop whose plane leans tilt from the vertical and returns how far the
// side camera strays from its starting direction (16-bit angle units).
int sideCameraStrayInLoop(int heading, int tilt, bool holdNearVertical) {
    const int maxStep = 0x222;   // 180deg/s at 60 fps
    const int pitchStep = 0x80;  // about 42deg/s
    int16 start[9], turn[9], pose[9];
    buildRotationMatrixFar(start, heading, 0, tilt);
    int16 side = static_cast<int16>(heading - 0x4000);
    const int16 sideStart = side;
    int stray = 0;
    for (int angle = 0; angle < 0x10000; angle += pitchStep) {
        buildRotationMatrixFar(turn, 0, angle, 0);
        multiplyMatrix3x3Far(start, turn, pose);
        std::memcpy(orientMatrix, pose, sizeof(pose));
        computeAttitudeAngles();
        const int limit = holdNearVertical ? sideCameraTurnLimit(maxStep, ourPitch) : maxStep;
        side = followCameraHeading(side, nearestSideHeading(side, ourHeading), limit);
        stray = std::max(stray, std::abs(static_cast<int16>(side - sideStart)));
    }
    return stray;
}

// The point the camera looks at, distance units ahead of the eye (world coordinates).
struct LookPoint {
    double x, y, z;
};

LookPoint lookAhead(double distance) {
    const double unit = 3.14159265358979 / 0x8000;
    const double heading = static_cast<int16>(lookHeadingAngle) * unit;
    const double pitch = static_cast<int16>(lookPitchAngle) * unit;
    return {camWorldX + distance * std::cos(pitch) * std::sin(heading),
            camWorldY + distance * std::cos(pitch) * std::cos(heading),
            camWorldZ + distance * std::sin(pitch)};
}

void placePlayer(ViewMode view) {
    curViewNo = view;
    directorMode = 0;
    externalCamDist = 4;
    playerJetFinePosX = 0x80000;
    playerJetFinePosY = 0x80000;
    scaledAltitude = 5000;
    ourHeading = 0x1000;
    ourPitch = 0x800;
    ourRoll = 0x400;
}

void testCameraPlacement() {
    placePlayer(VIEW_COCKPIT);
    computeCamera();
    require(camWorldX == 0x80000 && camWorldY == 0x80000 && camWorldZ == 5000 + 0x18,
            "the cockpit camera sits at the pilot's head");
    require(lookHeadingAngle == 0x1000 && lookPitchAngle == 0x800 && currentViewBank == 0x400,
            "the cockpit camera follows the aircraft's attitude");
    int16 matrix[9];
    buildRotationMatrixFar(matrix, 0x1000, 0x800, 0x400);
    require(std::memcmp(matrix, camOrientMatrix, sizeof(matrix)) == 0,
            "the HUD projects with the camera's own rotation");

    placePlayer(VIEW_REAR);
    computeCamera();
    require(static_cast<int16>(lookHeadingAngle) == static_cast<int16>(0x9000) &&
                lookPitchAngle == -0x800 && currentViewBank == -0x400,
            "the rear view looks back along the fuselage");
    placePlayer(VIEW_RIGHT);
    computeCamera();
    require(lookHeadingAngle == 0x5000 && lookPitchAngle == -0x400 && currentViewBank == 0x800,
            "the right view turns bank into pitch");
    placePlayer(VIEW_LEFT);
    computeCamera();
    require(lookHeadingAngle == 0x1000 - 0x4000 && lookPitchAngle == 0x400 && currentViewBank == -0x800,
            "the left view mirrors the right one");

    // Past the vertical the view is expressed from the other side.
    placePlayer(VIEW_COCKPIT);
    ourPitch = 0x5000;
    computeCamera();
    require(lookPitchAngle == 0x3000 && static_cast<int16>(lookHeadingAngle) == static_cast<int16>(0x9000) &&
                static_cast<int16>(currentViewBank) == static_cast<int16>(0x7c00),
            "a pitch past the vertical is folded back");

    placePlayer(VIEW_EXT_SIDE);
    scaledAltitude = -0x18;
    computeCamera();
    require(camWorldZ == 0x10 && g_camEyeFracZ == 0, "the camera stays above the ground");

    // --- chase view ----------------------------------------------------------------
    for (int dist = 1; dist <= 9; dist += 4) {
        placePlayer(VIEW_COCKPIT);
        computeCamera();
        placePlayer(VIEW_EXT_FOLLOW);
        externalCamDist = dist;
        computeCamera();
        const int clamped = std::clamp(dist, 2, 8);
        require(externalCamDist == clamped, "the camera distance is limited");
        const LookPoint point = lookAhead(0x18 << clamped);
        require(std::abs(point.x - playerJetFinePosX) < 8 && std::abs(point.y - playerJetFinePosY) < 8 &&
                    camWorldZ == 5000 + (4 << clamped),
                "the chase camera looks at the aircraft from behind and above");
    }

    // --- tracking views --------------------------------------------------------------
    std::memset(mapPlaneList, 0, sizeof(struct Aircraft) * 20);
    std::memset(targetObjectTable, 0, sizeof(targetObjectTable));
    mapPlaneList[3].worldX = 0x90000;
    mapPlaneList[3].worldY = 0x70000;
    mapPlaneList[3].alt = 9000;
    targetObjectTable[7].mapX = 0x3800;
    targetObjectTable[7].mapY = 0x4400;
    for (int ground = 0; ground < 2; ++ground) {
        placePlayer(VIEW_TARGET);
        curCombatMode = ground ? WEAPONTYPE_AIR_TO_GROUND : WEAPONTYPE_AIR_TO_AIR;
        airTargetLock = 3;
        groundTargetLock = 7;
        computeCamera();
        require(viewTargetRef == (ground ? 7 + VIEWOBJ_TARGET : 3 + VIEWOBJ_AIRCRAFT),
                "the target view shows the locked target of the selected weapon");
        const double x = ground ? 0x3800 * 32 : 0x90000;
        const double y = 0x100000 - (ground ? 0x4400 * 32 : 0x70000);
        const double dx = x - camWorldX, dy = y - camWorldY;
        const double distance = std::sqrt(dx * dx + dy * dy);
        const LookPoint point = lookAhead(distance);
        require(distance > 0x100 && distance < 0x200, "the target view is close to the target");
        require(std::abs(point.x - x) < 0x30 && std::abs(point.y - y) < 0x30,
                "the target view looks at the target");
        const double toPlayerX = playerJetFinePosX - x, toPlayerY = playerJetFinePosY - y;
        require(dx * toPlayerX + dy * toPlayerY > 0, "with the player behind it");
    }

    airTargetLock = -1;
    viewTargetRef = 5;
    placePlayer(VIEW_TARGET);
    curCombatMode = WEAPONTYPE_AIR_TO_AIR;
    std::memset(projectiles, 0, sizeof(struct Projectile) * 12);
    computeCamera();
    require(viewTargetRef == 5, "without a lock the target view keeps its object");

    placePlayer(VIEW_EJECT);
    pilotViewXMap = 0x1234;
    pilotViewYMap = 0x2345;
    pilotViewZMap = 700;
    computeCamera();
    require(camWorldX == 0x1234 << 5 && camWorldY == (0x8000 - 0x2345) << 5 && camWorldZ == 700,
            "the ejection camera follows the parachute");
    curViewNo = VIEW_COCKPIT;
}

} // namespace

int main() {
    testCameraPlacement();

    // selectColorLut copies exactly one 16-byte record from colorPalettes,
    // selected by idx, into the front of colorLut. Assert the record, that
    // distinct indices select distinct records, and that it
    // stops at 16 bytes (guard byte untouched).
    colorLut[kPaletteRecordBytes] = kGuardSentinel;
    selectColorLut(2);
    require(std::memcmp(colorLut, colorPalettes[2],
                        kPaletteRecordBytes) == 0,
            "selectColorLut copies the palette record into colorLut");
    require(colorLut[kPaletteRecordBytes] == kGuardSentinel,
            "selectColorLut copies exactly one 16-byte record without overrun");

    selectColorLut(0);
    require(std::memcmp(colorLut, colorPalettes[0], kPaletteRecordBytes) == 0,
            "selectColorLut reselects record 0");
    require(std::memcmp(colorPalettes[0], colorPalettes[2],
                        kPaletteRecordBytes) != 0,
            "distinct palette indices map to distinct 16-byte records");

    // --- chase and side cameras through a loop ------------------------------
    // The aircraft heading reverses at the top and again at the bottom vertical.
    const int maxStep = 0x222; // 180deg/s at 60 fps
    for (int start = 0; start < 0x10000; start += 0x111) {
        const int16 upright = static_cast<int16>(start);
        const int16 inverted = static_cast<int16>(start + 0x8000);
        int16 side = static_cast<int16>(upright - 0x4000);
        int16 chase = upright;
        const int16 sideStart = side;
        const int16 legs[] = {upright, inverted, upright};
        for (int16 heading : legs) {
            for (int frame = 0; frame < 70; ++frame) {
                side = followCameraHeading(side, nearestSideHeading(side, heading), maxStep);
                require(side == sideStart, "the side camera stays put through a loop");
                const int16 before = chase;
                chase = followCameraHeading(chase, heading, maxStep);
                require(std::abs(static_cast<int16>(chase - before)) <= maxStep,
                        "the chase camera never jumps");
            }
            require(chase == heading, "the chase camera ends up behind the aircraft");
        }
    }

    // Real loops lean a little, so the heading spins past vertical instead of
    // reversing at once. The side camera must not chase that spin.
    require(sideCameraTurnLimit(maxStep, 0x2000) == maxStep &&
                sideCameraTurnLimit(maxStep, 0x3000) == 0 &&
                sideCameraTurnLimit(maxStep, -0x4000) == 0,
            "the side camera holds still near vertical, up and down");
    for (int tilt : {0x40, 0xb6, 0x16c, 0x38e}) { // 0.35, 1, 2 and 5deg
        int held = 0, chasing = 0;
        for (int heading = 0; heading < 0x10000; heading += 0x555) {
            held = std::max(held, sideCameraStrayInLoop(heading, tilt, true));
            chasing = std::max(chasing, sideCameraStrayInLoop(heading, tilt, false));
        }
        std::cout << "side camera stray, tilt " << tilt * 360.0 / 65536 << ": "
                  << held * 360.0 / 65536 << "deg, without the hold "
                  << chasing * 360.0 / 65536 << "deg\n";
        // tan(60deg) * tilt is the true heading change where the hold starts; the
        // rest allows 1deg for integer angle rounding.
        require(held < tilt * 1.732 + 0xb6, "the side camera barely moves in a leaning loop");
    }

    // A hard 60deg/s turn is followed without lag.
    int16 chase = 0, side = -0x4000;
    for (int heading = 0; heading < 0x20000; heading += 0xb6) {
        const int16 aircraft = static_cast<int16>(heading);
        chase = followCameraHeading(chase, aircraft, maxStep);
        side = followCameraHeading(side, nearestSideHeading(side, aircraft), maxStep);
        require(chase == aircraft && side == static_cast<int16>(aircraft - 0x4000),
                "ordinary turns do not lag or change side");
    }

    std::cout << "view_behavior_tests passed\n";
    return 0;
}
