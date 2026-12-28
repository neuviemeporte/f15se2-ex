/* egskygnd.c - the shaded sky and ground, drawn as rings around the camera */
#include "egcode.h"
#include "egdata.h"
#include "egskygnd.h"
#include "egtypes.h"
#include "log.h"
#include "gfx_impl.h"
#include "const.h"

#include <dos.h>
#include <memory.h>

/* -rotSinRoll, for drawing the horizon */
int16 negSinOfRoll;
int16 horizonRadiuses[16];
int16 viewCenterX = 160;
int16 viewCenterY = 100;
/* How far each ring of the sky is above the horizon. Those of the ground depend on the altitude. */
extern const int16 horizonSkyRadiuses[16] = {
    0, 2, 3, 4, 6, 8, 0x0B, 0x0F, 0x14, 0x1B, 0x24, 0x30, 0x40, 0x57, 0x77, 0xA4};

void drawHorizonGradient(int16 skyColor) {
    int16 radiusScale; // where the horizon is on the screen, from the pitch
    int16 ringIx;      // ring/loop index
    // The two endpoints of each ring's projected silhouette edge, one entry
    // per ring boundary. (rearX,rearY) and (foreX,foreY) are paired into quads.
    int16 rearX[17];  // edge endpoint A, X screen coords
    int16 rearY[17];  // edge endpoint A, Y screen coords
    int16 foreX[17];  // edge endpoint B, X screen coords
    int16 foreY[17];  // edge endpoint B, Y screen coords
    int facePts[8];   // 4-point quad buffer for fillPolygon
    int16 ringRad;    // ring radius temp

    if (graphicsDetails < DETAIL_VGA) {
        drawFlatHorizon(skyColor);
        return;
    }
    for (ringIx = 0; ringIx < 16; ringIx++)
        horizonRadiuses[ringIx] = horizonSkyRadiuses[ringIx];
    negSinOfRoll = (int16)(-rotSinRoll);
    radiusScale = (int16)(((int32)rotSinPitch << 8) / (int32)(rotCosPitch < 0x200 ? 0x200 : rotCosPitch));
    if (extraScaleShift != 0) {
        radiusScale = (int16)(radiusScale << extraScaleShift);
    }
    if (halfScaleRender != 0) {
        radiusScale >>= 1;
    }
    for (ringIx = 0; ringIx < 17; ringIx++) {
        int16 i, j;
        if (ringIx < 16) {
            ringRad = horizonRadiuses[ringIx] + radiusScale;
        } else {
            ringRad = 0x5848;
        }
        i = (int16)fixedMulQ15Round(-0x5848, rotCosRoll);
        j = (int16)fixedMulQ15Round(ringRad, negSinOfRoll);
        rearX[ringIx] = (int16)((viewCenterX + i) - j);
        foreX[ringIx] = (int16)(-i + viewCenterX - j);
        i = (int16)fixedMulQ15Round(ringRad, rotCosRoll);
        j = (int16)fixedMulQ15Round(-0x5848, negSinOfRoll);
        rearY[ringIx] = (int16)(-(i + j - ((i + j) >> 2)) + viewCenterY);
        foreY[ringIx] = (int16)(-(i - j - ((i - j) >> 2)) + viewCenterY);
    }
    for (ringIx = 0; ringIx < 16; ringIx++) {
        facePts[0] = rearX[ringIx];
        facePts[1] = rearY[ringIx];
        facePts[2] = foreX[ringIx];
        facePts[3] = foreY[ringIx];
        facePts[4] = foreX[ringIx + 1];
        facePts[5] = foreY[ringIx + 1];
        facePts[6] = rearX[ringIx + 1];
        facePts[7] = rearY[ringIx + 1];
        fillPolygon(4, facePts, ringIx + 0x60);
    }
    horizonRadiuses[0] = viewPosZ / 0x200;
    for (ringIx = 1; ringIx < 16; ringIx++) {
        horizonRadiuses[ringIx] = (int16)(viewPosZ / ((16 - ringIx) * 0x20) - horizonRadiuses[0]);
    }
    horizonRadiuses[0] = 0;
    for (ringIx = 0; ringIx < 17; ringIx++) {
        int16 i, j;
        if (ringIx < 16) {
            ringRad = radiusScale - horizonRadiuses[ringIx];
        } else {
            ringRad = -0x5848;
        }
        i = (int16)fixedMulQ15Round(-0x5848, rotCosRoll);
        j = (int16)fixedMulQ15Round(ringRad, negSinOfRoll);
        rearX[ringIx] = (int16)((viewCenterX + i) - j);
        foreX[ringIx] = (int16)(-i + viewCenterX - j);
        i = (int16)fixedMulQ15Round(ringRad, rotCosRoll);
        j = (int16)fixedMulQ15Round(-0x5848, negSinOfRoll);
        rearY[ringIx] = (int16)(-(i + j - ((i + j) >> 2)) + viewCenterY);
        foreY[ringIx] = (int16)(-(i - j - ((i - j) >> 2)) + viewCenterY);
    }
    for (ringIx = 0; ringIx < 16; ringIx++) {
        facePts[0] = rearX[ringIx];
        facePts[1] = rearY[ringIx];
        facePts[2] = foreX[ringIx];
        facePts[3] = foreY[ringIx];
        facePts[4] = foreX[ringIx + 1];
        facePts[5] = foreY[ringIx + 1];
        facePts[6] = rearX[ringIx + 1];
        facePts[7] = rearY[ringIx + 1];
        fillPolygon(4, facePts, ringIx + 0x70);
    }
}
