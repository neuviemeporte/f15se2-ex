#include "egcode.h"
#include "egdata.h"
#include "egsphere.h"
#include "egtypes.h"
#include "offsets.h"
#include "log.h"
#include "gfx_impl.h"
#include "const.h"

#include <dos.h>
#include <memory.h>

void drawProjectionSphere(int16 skyColor) {
    int16 radiusScale; // on-screen radius scale of the sphere
    int16 ringIx;      // ring/loop index
    // The two endpoints of each ring's projected silhouette edge, one entry
    // per ring boundary. (rearX,rearY) and (foreX,foreY) are paired into quads.
    int16 rearX[17];  // edge endpoint A, X screen coords
    int16 rearY[17];  // edge endpoint A, Y screen coords
    int16 foreX[17];  // edge endpoint B, X screen coords
    int16 foreY[17];  // edge endpoint B, Y screen coords
    int facePts[8]; // 4-point quad buffer for drawPolygonOutline
    int16 ringRad;    // ring radius temp

    if (*(char *)&g_detailLevel < DETAIL_VGA) {
        drawFlatHorizon(skyColor);
        return;
    }
    for (ringIx = 0; ringIx < 16; ringIx++)
        g_sphereRingRadii[ringIx] = g_sphereRingTable[ringIx];
    g_sphereTiltZ = (int16)(-g_spherePitch);
    radiusScale = (int16)(((int32)g_sphereRadius << 8) / (int32)(g_sphereDistZ < 0x200 ? 0x200 : g_sphereDistZ));
    if (g_extraScaleShift != 0) {
        radiusScale = (int16)(radiusScale << g_extraScaleShift);
    }
    if (g_halfScaleRender != 0) {
        radiusScale >>= 1;
    }
    {
        int16 i;
        int16 j;
        for (ringIx = 0; ringIx < 17; ringIx++) {
            if (ringIx < 16) {
                ringRad = g_sphereRingRadii[ringIx] + radiusScale;
            } else {
                ringRad = 0x5848;
            }
            i = (int16)fixedMulQ14(-0x5848, g_sphereRoll);
            j = (int16)fixedMulQ14(ringRad, g_sphereTiltZ);
            rearX[ringIx] = (int16)((g_viewCenterX + i) - j);
            foreX[ringIx] = (int16)(-i + g_viewCenterX - j);
            i = (int16)fixedMulQ14(ringRad, g_sphereRoll);
            j = (int16)fixedMulQ14(-0x5848, g_sphereTiltZ);
            rearY[ringIx] = (int16)(-(-(((i + j) >> 2) - i) + j) + g_viewCenterY);
            foreY[ringIx] = (int16)((((i - j) >> 2) + g_viewCenterY) - i + j);
        }
    }
    ringIx = 0;
    do {
        facePts[0] = rearX[ringIx];
        facePts[1] = rearY[ringIx];
        facePts[2] = foreX[ringIx];
        facePts[3] = foreY[ringIx];
        facePts[4] = foreX[ringIx + 1];
        facePts[5] = foreY[ringIx + 1];
        facePts[6] = rearX[ringIx + 1];
        facePts[7] = rearY[ringIx + 1];
        drawPolygonOutline(4, facePts, ringIx + 0x60);
        ringIx++;
    } while (ringIx < 16);
    g_sphereRingRadii[0] = g_viewPosZ / 0x200;
    ringIx = 1;
    do {
        g_sphereRingRadii[ringIx] = (int16)(g_viewPosZ / ((16 - ringIx) * 0x20) - g_sphereRingRadii[0]);
        ringIx++;
    } while (ringIx < 16);
    g_sphereRingRadii[0] = 0;
    {
        int16 i;
        int16 j;
        for (ringIx = 0; ringIx < 17; ringIx++) {
            if (ringIx < 16) {
                ringRad = radiusScale - g_sphereRingRadii[ringIx];
            } else {
                ringRad = -0x5848;
            }
            i = (int16)fixedMulQ14(-0x5848, g_sphereRoll);
            j = (int16)fixedMulQ14(ringRad, g_sphereTiltZ);
            rearX[ringIx] = (int16)((g_viewCenterX + i) - j);
            foreX[ringIx] = (int16)(-i + g_viewCenterX - j);
            i = (int16)fixedMulQ14(ringRad, g_sphereRoll);
            j = (int16)fixedMulQ14(-0x5848, g_sphereTiltZ);
            rearY[ringIx] = (int16)(-(-(((i + j) >> 2) - i) + j) + g_viewCenterY);
            foreY[ringIx] = (int16)((((i - j) >> 2) + g_viewCenterY) - i + j);
        }
    }
    ringIx = 0;
    do {
        facePts[0] = rearX[ringIx];
        facePts[1] = rearY[ringIx];
        facePts[2] = foreX[ringIx];
        facePts[3] = foreY[ringIx];
        facePts[4] = foreX[ringIx + 1];
        facePts[5] = foreY[ringIx + 1];
        facePts[6] = rearX[ringIx + 1];
        facePts[7] = rearY[ringIx + 1];
        drawPolygonOutline(4, facePts, ringIx + 0x70);
        ringIx++;
    } while (ringIx < 16);
}
