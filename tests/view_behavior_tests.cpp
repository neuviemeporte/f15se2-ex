#include "egcode.h"
#include "egdata.h"
#include "egflight.h"
#include "inttype.h"

#include <algorithm>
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

} // namespace

int main() {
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
