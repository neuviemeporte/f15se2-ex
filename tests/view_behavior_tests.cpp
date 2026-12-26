#include "egcode.h"
#include "egdata.h"
#include "egflight.h"
#include "inttype.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>

// loadColorPalette lives in eg3dview.c; the surrounding render orchestration
// (render3DView) moved to the r3d backend seam and is no longer isolable here.
extern void loadColorPalette(int16 idx);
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
        std::memcpy(g_orientMatrix, pose, sizeof(pose));
        computeAttitudeAngles();
        const int limit = holdNearVertical ? sideCameraTurnLimit(maxStep, g_ourPitch) : maxStep;
        side = followCameraHeading(side, nearestSideHeading(side, g_ourHead), limit);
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
    const double heading = static_cast<int16>(g_viewHeading) * unit;
    const double pitch = static_cast<int16>(g_viewPitch) * unit;
    return {g_camEyeX + distance * std::cos(pitch) * std::sin(heading),
            g_camEyeY + distance * std::cos(pitch) * std::cos(heading),
            g_camEyeZ + distance * std::sin(pitch)};
}

void placePlayer(ViewMode view) {
    g_viewMode = view;
    g_directorMode = 0;
    g_externalCamDist = 4;
    g_playerWorldX = 0x80000;
    g_playerWorldY = 0x80000;
    g_playerViewAlt = 5000;
    g_ourHead = 0x1000;
    g_ourPitch = 0x800;
    g_ourRoll = 0x400;
}

void testCameraPlacement() {
    placePlayer(VIEW_COCKPIT);
    computeCamera();
    require(g_camEyeX == 0x80000 && g_camEyeY == 0x80000 && g_camEyeZ == 5000 + 0x18,
            "the cockpit camera sits at the pilot's head");
    require(g_viewHeading == 0x1000 && g_viewPitch == 0x800 && g_viewRoll == 0x400,
            "the cockpit camera follows the aircraft's attitude");
    int16 matrix[9];
    buildRotationMatrixFar(matrix, 0x1000, 0x800, 0x400);
    require(std::memcmp(matrix, g_camRotMatrix, sizeof(matrix)) == 0,
            "the HUD projects with the camera's own rotation");

    placePlayer(VIEW_REAR);
    computeCamera();
    require(static_cast<int16>(g_viewHeading) == static_cast<int16>(0x9000) &&
                g_viewPitch == -0x800 && g_viewRoll == -0x400,
            "the rear view looks back along the fuselage");
    placePlayer(VIEW_RIGHT);
    computeCamera();
    require(g_viewHeading == 0x5000 && g_viewPitch == -0x400 && g_viewRoll == 0x800,
            "the right view turns bank into pitch");
    placePlayer(VIEW_LEFT);
    computeCamera();
    require(g_viewHeading == 0x1000 - 0x4000 && g_viewPitch == 0x400 && g_viewRoll == -0x800,
            "the left view mirrors the right one");

    // Past the vertical the view is expressed from the other side.
    placePlayer(VIEW_COCKPIT);
    g_ourPitch = 0x5000;
    computeCamera();
    require(g_viewPitch == 0x3000 && static_cast<int16>(g_viewHeading) == static_cast<int16>(0x9000) &&
                static_cast<int16>(g_viewRoll) == static_cast<int16>(0x7c00),
            "a pitch past the vertical is folded back");

    placePlayer(VIEW_EXT_SIDE);
    g_playerViewAlt = -0x18;
    computeCamera();
    require(g_camEyeZ == 0x10 && g_camEyeFracZ == 0, "the camera stays above the ground");

    // --- chase view ----------------------------------------------------------------
    for (int dist = 1; dist <= 9; dist += 4) {
        placePlayer(VIEW_COCKPIT);
        computeCamera();
        placePlayer(VIEW_EXT_FOLLOW);
        g_externalCamDist = dist;
        computeCamera();
        const int clamped = std::clamp(dist, 2, 8);
        require(g_externalCamDist == clamped, "the camera distance is limited");
        const LookPoint point = lookAhead(0x18 << clamped);
        require(std::abs(point.x - g_playerWorldX) < 8 && std::abs(point.y - g_playerWorldY) < 8 &&
                    g_camEyeZ == 5000 + (4 << clamped),
                "the chase camera looks at the aircraft from behind and above");
    }

    // --- tracking views --------------------------------------------------------------
    std::memset(g_simObjects, 0, sizeof(struct SimObject) * 20);
    std::memset(g_mapTargets, 0, sizeof(g_mapTargets));
    g_simObjects[3].worldX = 0x90000;
    g_simObjects[3].worldY = 0x70000;
    g_simObjects[3].alt = 9000;
    g_mapTargets[7].mapX = 0x3800;
    g_mapTargets[7].mapY = 0x4400;
    for (int ground = 0; ground < 2; ++ground) {
        placePlayer(VIEW_TARGET);
        g_currentWeaponType = ground ? WEAPONTYPE_AIR_TO_GROUND : WEAPONTYPE_AIR_TO_AIR;
        g_airTargetLock = 3;
        g_groundTargetLock = 7;
        computeCamera();
        require(g_viewTargetObj == (ground ? 7 + VIEWOBJ_TARGET : 3 + VIEWOBJ_AIRCRAFT),
                "the target view shows the locked target of the selected weapon");
        const double x = ground ? 0x3800 * 32 : 0x90000;
        const double y = 0x100000 - (ground ? 0x4400 * 32 : 0x70000);
        const double dx = x - g_camEyeX, dy = y - g_camEyeY;
        const double distance = std::sqrt(dx * dx + dy * dy);
        const LookPoint point = lookAhead(distance);
        require(distance > 0x100 && distance < 0x200, "the target view is close to the target");
        require(std::abs(point.x - x) < 0x30 && std::abs(point.y - y) < 0x30,
                "the target view looks at the target");
        const double toPlayerX = g_playerWorldX - x, toPlayerY = g_playerWorldY - y;
        require(dx * toPlayerX + dy * toPlayerY > 0, "with the player behind it");
    }

    g_airTargetLock = -1;
    g_viewTargetObj = 5;
    placePlayer(VIEW_TARGET);
    g_currentWeaponType = WEAPONTYPE_AIR_TO_AIR;
    std::memset(g_projectiles, 0, sizeof(struct Projectile) * 12);
    computeCamera();
    require(g_viewTargetObj == 5, "without a lock the target view keeps its object");

    placePlayer(VIEW_EJECT);
    g_crashCamX = 0x1234;
    g_crashCamY = 0x2345;
    g_crashCamZ = 700;
    computeCamera();
    require(g_camEyeX == 0x1234 << 5 && g_camEyeY == (0x8000 - 0x2345) << 5 && g_camEyeZ == 700,
            "the ejection camera follows the parachute");
    g_viewMode = VIEW_COCKPIT;
}

} // namespace

int main() {
    testCameraPlacement();

    // loadColorPalette copies exactly one 16-byte record from g_colorPalettes,
    // selected by idx*16, into the front of colorLut. Assert the record, the
    // idx*16 stride (distinct records select distinct windows), and that it
    // stops at 16 bytes (guard byte untouched).
    colorLut[kPaletteRecordBytes] = kGuardSentinel;
    loadColorPalette(2);
    require(std::memcmp(colorLut, g_colorPalettes + 2 * kPaletteRecordBytes,
                        kPaletteRecordBytes) == 0,
            "loadColorPalette copies the idx*16 palette record into colorLut");
    require(colorLut[kPaletteRecordBytes] == kGuardSentinel,
            "loadColorPalette copies exactly one 16-byte record without overrun");

    loadColorPalette(0);
    require(std::memcmp(colorLut, g_colorPalettes, kPaletteRecordBytes) == 0,
            "loadColorPalette reselects record 0 via the idx*16 stride");
    require(std::memcmp(g_colorPalettes, g_colorPalettes + 2 * kPaletteRecordBytes,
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
