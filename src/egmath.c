// seg000 optimized code (/Ot)
#include "inttype.h"
#include "eg3dcam.h"
#include "eg3dload.h"
#include "eg3dmap.h"
#include "egcode.h"
#include "egdata.h"
#include "egframe.h"
#include "egmath.h"
#include "egtacmap.h"
#include "egthreat.h"
#include "egtypes.h"
#include "offsets.h"
#include "pointers.h"
#include "log.h"
#include "slot.h"
#include "const.h"

#include <dos.h>
#include <memory.h>

// ==== seg000:0xc8de ====

void load15Flt3d3() {
    int16 bytesLeft, chunkSize;
    struct SREGS segs;
    char FAR *modelPtr;
    strcpyFromDot(a15flt_xxx, ".3D3");
    fileHandle = fopen(a15flt_xxx, "rb");
    if (fileHandle == NULL) {
        printError("Open Error on *.3D3");
        return;
    }
    fread(&flt15HeaderWord, 2, 1, fileHandle);
    fread(&flt15_size, 2, 1, fileHandle);
    fread(flt15_buf1, 2, flt15_size, fileHandle);
    fread(&bytesLeft, 2, 1, fileHandle);
    segread(&segs);
    modelPtr = g_aircraftModels;
    Log(("load15Flt3d3: DS=%04x dest=%04x:%04x", segs.ds, FP_SEG(modelPtr), FP_OFF(modelPtr)));
    while (bytesLeft > 0) {
        chunkSize = bytesLeft <= 0x800 ? bytesLeft : 0x800;
        fread(flt15_buf2, 1, chunkSize, fileHandle);
        movedata(segs.ds, PTR_OFF(flt15_buf2), FP_SEG(modelPtr), FP_OFF(modelPtr), chunkSize);
        bytesLeft -= 0x800;
        FP_OFF(modelPtr) += 0x800;
    }
    fclose(fileHandle);
}

void drawWorldObject(int16 shapeId, int32 worldX, int32 worldY, int16 altitude, int16 objYaw, int16 objPitch, int16 objRoll, int16 scaleShift) {
    int16 dataOff, *drawPg;
    int32 relX;
    int16 rightShift, relHeight;
    int32 relY;
    dataOff = shapeDataOffset(shapeId);
    drawPg = (g_drawPage == 0) ? g_pageFront : g_pageBack;
    relX = worldX - g_playerWorldX;
    relY = worldY + g_playerWorldY - 0x01000000L;
    relHeight = altitude - g_playerViewAlt;
    if ((g_viewMode & VIEWF_EXTERNAL) != 0) {
        relX += g_playerWorldX - g_camEyeX;
        relY += g_camEyeY - g_playerWorldY;
        relHeight += g_playerViewAlt - g_camEyeZ;
    }
    scaleShift = (g_halfScaleRender != 0) ? (scaleShift - 2) : (scaleShift - 3);
    if (scaleShift > 0) {
        shiftLongLeftInPlace(scaleShift, &relX);
        shiftLongLeftInPlace(scaleShift, &relY);
        relHeight <<= (char)scaleShift;
    }
    if (scaleShift < 0) {
        *(char *)&rightShift = -scaleShift;
        shiftLongRightInPlace(rightShift, &relX);
        shiftLongRightInPlace(rightShift, &relY);
        relHeight >>= (char)rightShift;
    }
    if ((int32)(int16)labs(relX) < (int32)0x7FFF) {
        if ((int32)(int16)labs(relY) < (int32)0x7FFF) {
            setViewPosition(0, 0, -relHeight);
            g_curLod = 1;
            projectSceneObject(g_world3dData + dataOff, -objYaw, objPitch, objRoll, (int16)relX, -(int16)relY, altitude != 0);
        }
    }
}

// ==== seg000:0xcb42 ====
void drawTargetView(int16 shapeId, int16 worldX, int16 worldY, int16 altitude, int16 objYaw, int16 objPitch, int16 objRoll, int16 mode, int16 shift) {
    int16 horizonY, radius, horizonColor, modelOffset, pitch, objGroup, vertOffset, viewRange, bearing, headingDelta, relX, relY, relZ;
    char modelGroup;
    int16 unusedL;

    (void)unusedL;

    g_targetInHudFlag = 1;
    if (mode == 1 && g_detailLevel == DETAIL_LOW && *(char *)&gfxModeUnset != 0 && (frameTick & 3) != 0) {
        return;
    }

    modelOffset = shapeDataOffset(shapeId);
    if (g_drawPage == 0) {
        *g_targetViewParams = 0;
    } else {
        *g_targetViewParams = 1;
    }

    if (mode < 2) {
        g_trkRoll = 0;
        relX = worldX - g_playerMapX;
        relY = worldY - g_playerMapY;
        relZ = (altitude - g_playerViewAlt) >> 5;
        bearing = computeBearing(relX, -relY);
        pitch = computeBearing(relZ, rangeApprox(relX, relY));
        viewRange = rangeApprox(relZ, rangeApprox(relX, relY));

        if (mode == 1) {
            g_trkRange = viewRange;
            g_trkSize = (viewRange >> 4) + 400;
            g_trkScale = (g_trkSize << 5) / (viewRange + 1);
            viewRange = g_trkSize << 2;
            g_trkBearing = bearing;
            g_trkPitch = pitch;
        } else {
            g_trkScale = (g_trkRange << 5) / (viewRange + 1);
            if (g_trkScale > 0x100) {
                g_trkScale = 0x100;
            }
            if (g_trkScale < 4) {
                g_trkScale = 4;
            }
            headingDelta = ((bearing - g_trkBearing) >> 5) * g_trkScale;
            vertOffset = ((pitch - g_trkPitch) >> 5) * g_trkScale;
            if (abs(headingDelta) > 0x1000) {
                return;
            }
            if (abs(vertOffset) > 0x1000) {
                return;
            }
            bearing = (headingDelta << 2) + g_trkBearing;
            pitch = (vertOffset << 2) + g_trkPitch;
            viewRange = (g_trkSize << 5) / g_trkScale << 2;
        }

        radius = cosMul(pitch, viewRange);
        g_extraScaleShift = 2;
        if (shift < 0) {
            g_extraScaleShift = (uint8)(shift + 2);
            shift = 0;
        }
        relX = sinMul(bearing, radius) >> (char)shift;
        relY = -(cosMul(bearing, radius)) >> (char)shift;
        relZ = sinMul(pitch, viewRange) >> (char)shift;
    } else {
        relX = (worldX - g_playerMapX) << 4;
        relY = (worldY - g_playerMapY) << 4;
        relZ = (altitude - g_playerViewAlt) >> 1;
        g_trkBearing = g_ourHead;
        g_trkPitch = g_extViewPitch;
        g_trkRoll = g_ourRoll;
        g_trkScale = 0x20;
        g_extraScaleShift = 2;
    }
    if (mode == 1 || mode == 3) {
        horizonY = (int16)((int32)g_trkScale * (int32)(g_trkPitch >> 2) >> 5) + 156;
        if (horizonY < 128 || g_trkPitch < (int16)0xe800) {
            horizonY = 128;
        }
        if (horizonY > 184 || g_trkPitch > 0x1800) {
            horizonY = 184;
        }
        *(g_targetViewParams + 2) = colorLut[3];
        if (horizonY != 128) {
            fillSpanRect(g_targetViewParams, 232, 128, 304, horizonY);
        }
        horizonColor = g_world3dData[0x2f];
        objGroup = (int16)(signed char)g_shapeTargetCategory[shapeId & 0x7f];
        if (objGroup & 0x10) {
            horizonColor = 8;
        }
        modelGroup = (char)(objGroup & 0xf);
        if (modelGroup == 12 || modelGroup == 9 || modelGroup == 11) {
            horizonColor = 1;
        }
        *(g_targetViewParams + 2) = colorLut[horizonColor];
        if (horizonY != 184) {
            fillSpanRect(g_targetViewParams, 232, horizonY, 304, 184);
        }
    }

    g_offscreenRender = 1;
    setup3DTransform(g_targetViewParams, -g_trkBearing, g_trkPitch, g_trkRoll, 0, 0, 0, 0);
    projectSceneObject(g_world3dData + modelOffset, -objYaw, objPitch, objRoll, relX, -relY, relZ);
    rasterize3DWorld();
    g_offscreenRender = 0;

    if (mode == 1) {
        strcpy(strBuf, "BRG ");
        strcat(strBuf, itoa((uint16)g_trkBearing / 0xb6, g_itoaScratch, 10));
        drawStringActivePage(strBuf, 248, 176, 0xf);
    }
    g_extraScaleShift = 0;
}

// ==== seg000:0xcf32 ====
int16 shapeDataOffset(int16 shapeId) {
    if (shapeId & 0x100) {
        return buf3d3[shapeId & 0x7f];
    }
    return (int16)(&g_aircraftModels[((int16 *)flt15_buf1)[shapeId]] - g_world3dData);
}

// ==== seg000:0xcf64 ====
int16 clampRange(int16 value, int16 minVal, int16 maxVal) { /* Original: rng(x,a,b). Clamp value, preserving the <= -0x4000 wrap-to-max case. */
    enum { RNG_WRAP_FLOOR = -0x4000 };
    /* Unlike a plain clamp, very negative wrapped angles select the high end. */
    if (value > maxVal) {
        return maxVal;
    }
    if (value >= minVal) {
        return value;
    }
    if (value <= RNG_WRAP_FLOOR) {
        return maxVal;
    }
    return minVal;
}

// ==== seg000:0xcf8e ====
int16 clampValue(int16 value, int16 minVal, int16 maxVal) { /* Original: rng2(x,a,b). Plain clamp between min and max. */
    if (value > maxVal) {
        return maxVal;
    }
    if (value < minVal) {
        return minVal;
    }
    return value;
}

#define XYDIST_MAX 0x7FFF

// ==== seg000:0xcfa6 ====
int16 rangeApprox(int16 deltaX, int16 deltaY) { /* Original: xydist(x,y). Fast 2D distance approximation capped at 0x7fff. */
    int32 dist;
    deltaX = abs(deltaX);
    deltaY = abs(deltaY);
    /* Fast 2D distance approximation: max(abs) + half of min(abs). */
    if (deltaX > deltaY)
        dist = (int32)(deltaY >> 1) + (int32)deltaX;
    else
        dist = (int32)(deltaX >> 1) + (int32)deltaY;
    if (dist > XYDIST_MAX) dist = XYDIST_MAX;
    return (int16)dist;
}

// ==== seg000:0xd008 ====
int16 computeBearing(int16 deltaX, int16 deltaY) {
    int16 angle, bearing;
    int32 scaled;
    int16 isSteep, larger, ratio;
    if (deltaX == 0) {
        if (deltaY > 0) return 0;
        return BEARING_SOUTH;
    }
    if (deltaY == 0) {
        if (deltaX > 0) return BEARING_EAST;
        return BEARING_WEST;
    }
    if (abs(deltaX) > abs(deltaY)) {
        scaled = (int32)abs(deltaY) << 0xe;
        larger = abs(deltaX);
        isSteep = 1;
    } else {
        scaled = (int32)abs(deltaX) << 0xe;
        larger = abs(deltaY);
        isSteep = 0;
    }
    ratio = scaled / (int32)larger;
    angle = ((0x2800L - (((int32)abs(0x1333 - ratio) * 0xB00L) >> 0xe)) * (int32)ratio) >> 0xe;
    if (deltaX > 0) {
        if (deltaY > 0)
            bearing = isSteep ? BEARING_EAST - angle : angle;
        else
            bearing = isSteep ? angle + BEARING_EAST : BEARING_SOUTH - angle;
    } else {
        if (deltaY > 0)
            bearing = isSteep ? angle + BEARING_WEST : -angle;
        else
            bearing = isSteep ? BEARING_WEST - angle : angle + BEARING_SOUTH;
    }
    return bearing;
}

// ==== seg000:0xd178 sinMul ====
int16 sinMul(int16 angle, int16 value) { /* Original: sinX(angle,x). Fixed-point sine lookup multiplied by value. */
    /* Sine table values are fixed-point; fixedMulQ14 applies the scale. */
    return fixedMulQ14(sine(angle), value);
}

// ==== seg000:0xd190 cosMul ====
int16 cosMul(int16 angle, int16 value) { /* Original: cosX(angle,x). Cosine via sine phase shift. */
    enum { WORD_DEGREES_QUARTER_TURN = 0x4000 };
    return sinMul(angle + WORD_DEGREES_QUARTER_TURN, value);
}

// ==== seg000:0xd1c8 ====
int16 signOf(int16 value) { /* Original: sgn(x). Return -1, 0, or 1. */
    if (value == 0) {
        return 0;
    }
    if (value > 0) {
        return 1;
    }
    return -1;
}

void seedRng(void) {
    if (g_inputDisabled == 0) {
        g_rngSeed = getTimeOfDay();
    }
    srand(g_rngSeed);
}

#define RAND_SCALE_SHIFT 15

// ==== seg000:0xd200 randomRange ====
int16 randomRange(int16 maxVal) { /* Original: rnd(Max). Deterministic ((int32)Max * rand()) >> 15 range scaling. */
    return (int16)(((int32)rand() * (int32)maxVal) >> RAND_SCALE_SHIFT);
}

// ==== seg000:0xd21e ====
int16 readAxisInput(int16 axisIdx) {
    int16 value;

    if (g_inputDisabled) {
        value = 0;
    } else {
        value = ((commData->setupUseJoy) ? misc_readJoystick(axisIdx) : 0) + g_axisInputAccum[axisIdx];
    }
    return value;
}
