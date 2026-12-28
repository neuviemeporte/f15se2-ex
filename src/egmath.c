/* egmath.c - aircraft models and the target view, bearings, random numbers and joystick buttons */
#include "inttype.h"
#include "eg3dcam.h"
#include "eg3dload.h"
#include "eg3dmap.h"
#include "egcode.h"
#include "egdata.h"
#include "egframe.h"
#include "egmath.h"
#include "egmsg.h"
#include "r3dmesh.h"
#include "egdraw.h"
#include "egtacmap.h"
#include "egthreat.h"
#include "egtypes.h"
#include "log.h"
#include "slot.h"
#include "const.h"
#include "r3d.h"

#include <stdlib.h>
#include <string.h>

/* Never set, so always 0 */
int16 chaseViewPitch;

/* 15FLT.3D3 starts with a word nobody needs and the offsets of its shapes, which all regions share */
int16 fileHeaderWord = 0;
int16 sharedShapeOffsets[32];
size_t offsetCount = 0;
/* The camera that follows a target */
int16 trkRange = 0;
int16 trackBearing = 0;
int16 trackSize = 0;
int16 trackCamRollAngle = 0;
int16 trackCamPitch = 0;
int16 trackZoom = 0;
int16 seedNumber = 0;

uint8 extraScaleShift = 0;
char aircraftModelFile[] = "15FLT.xxx";

bool loadAircraftModels() {
    static const char truncated[] = "15flt.3d3 is too short.";
    uint16 modelBytes;
    int bytesLeft, chunkSize;
    char FAR *modelPtr;
    replaceExtension(aircraftModelFile, ".3D3");
    diskFilePtr = openFile(aircraftModelFile, 0);
    if (diskFilePtr == NULL) {
        showLoadError("Open Error on *.3D3");
        return false;
    }
    if (fileRead(&fileHeaderWord, 2, 1, diskFilePtr) != 1 ||
        fileRead(&offsetCount, 2, 1, diskFilePtr) != 1) {
        closeFile(diskFilePtr);
        showLoadError(truncated);
        return false;
    }
    if (offsetCount * 2 > sizeof(sharedShapeOffsets)) {
        closeFile(diskFilePtr);
        showLoadError("Too many aircraft in 15flt.3d3.");
        return false;
    }
    if (fileRead(sharedShapeOffsets, 2, offsetCount, diskFilePtr) != offsetCount ||
        fileRead(&modelBytes, 2, 1, diskFilePtr) != 1) {
        closeFile(diskFilePtr);
        showLoadError(truncated);
        return false;
    }
    if (modelBytes > WORLD3D_DATA_SIZE - AIRCRAFT_MODELS_OFFSET) {
        closeFile(diskFilePtr);
        showLoadError("Too much data in 15flt.3d3.");
        return false;
    }
    bytesLeft = modelBytes;
    modelPtr = aircraftModels;
    while (bytesLeft > 0) {
        chunkSize = bytesLeft <= 0x800 ? bytesLeft : 0x800;
        if (fileRead(modelPtr, 1, chunkSize, diskFilePtr) != (size_t)chunkSize) {
            closeFile(diskFilePtr);
            showLoadError(truncated);
            return false;
        }
        bytesLeft -= 0x800;
        modelPtr += 0x800;
    }
    closeFile(diskFilePtr);
    if (offsetCount < AIRCRAFT_MODEL_COUNT) {
        showLoadError("Aircraft are missing in 15flt.3d3.");
        return false;
    }
    for (int i = 0; i < (int)offsetCount; i++) {
        if (!r3dmesh_check((const uint8 *)aircraftModels, modelBytes, (uint16)sharedShapeOffsets[i], 0)) {
            printBadModel("15flt.3d3", i);
            return false;
        }
    }
    return true;
}

static void drawWorldObjectCore(int16 shapeId, int isShadow,
                                int32 worldX, int32 worldY, int16 altitude, int16 objYaw,
                                int16 objPitch, int16 objRoll, int16 scaleShift) {
    int dataOff;
    long relX;
    long relY;
    int relHeight;
    int rightShift;
    int efx = 0, efy = 0, efz = 0;
    int vfx, vfy, vfz;

    dataOff = shapeDataOffset(shapeId);
    relX = worldX - playerJetFinePosX;
    relY = worldY + playerJetFinePosY - DRAW_WORLD_SIZE;
    relHeight = altitude - scaledAltitude;
    if ((curViewNo & VIEWF_EXTERNAL) != 0) {
        relX += playerJetFinePosX - camWorldX;
        relY += camWorldY - playerJetFinePosY;
        relHeight += scaledAltitude - camWorldZ;
        /* Q8 remainder of the external eye position (true eye is frac/256
         * further along each axis than the integer subtracted above). */
        efx = g_camEyeFracX;
        efy = g_camEyeFracY;
        efz = g_camEyeFracZ;
    }
    scaleShift = (halfScaleRender != 0) ? (scaleShift - 2) : (scaleShift - 3);
    if (scaleShift > 0) {
        shiftLongLeftInPlace(scaleShift, &relX);
        shiftLongLeftInPlace(scaleShift, &relY);
        relHeight <<= (char)scaleShift;
        vfx = efx << scaleShift;
        vfy = efy << scaleShift;
        vfz = efz << scaleShift;
    } else if (scaleShift < 0) {
        /* full int, not just the low byte: native shift uses all 32 bits */
        long preX = relX, preY = relY;
        int preZ = relHeight;
        rightShift = -scaleShift;
        shiftLongRightInPlace(rightShift, &relX);
        shiftLongRightInPlace(rightShift, &relY);
        relHeight >>= (char)rightShift;
        /* Viewer fraction (Q8, submit units) combining the fraction the
         * arithmetic shift floors away (up to 8 fine units at full scale) with
         * the eye remainder — close objects (own plane in chase view,
         * just-fired missiles) otherwise step. Signs follow the submit below:
         * posX carries +relX, posY carries −relY, viewPosZ = −relHeight. */
        vfx = (efx - ((int)(preX - (relX << rightShift)) << 8)) >> rightShift;
        vfy = (((int)(preY - (relY << rightShift)) << 8) + efy) >> rightShift;
        vfz = (efz - ((preZ - (relHeight << rightShift)) << 8)) >> rightShift;
    } else {
        vfx = efx;
        vfy = efy;
        vfz = efz;
    }
    if ((long)(int16)labs(relX) < (long)0x7FFF) {
        if ((long)(int16)labs(relY) < (long)0x7FFF) {
            setViewPosition(0, 0, (int16)-relHeight);
            setViewPositionFrac(vfx, vfy, vfz);
            mapDetailLevel = 1;
            {
                R3DSubmit obj = {world3dData + dataOff, -objYaw, objPitch, objRoll,
                                 (int16)relX, -(int16)relY, altitude != 0, isShadow};
                r3d_submit(&obj);
            }
        }
    }
}

void drawWorldObject(int16 shapeId, int32 worldX, int32 worldY, int16 altitude, int16 objYaw, int16 objPitch, int16 objRoll, int16 scaleShift) {
    drawWorldObjectCore(shapeId, 0, worldX, worldY, altitude, objYaw, objPitch, objRoll, scaleShift);
}

/* An aircraft's ground shadow: its own model (`shapeId`) at the terrain altitude,
 * carrying the plane's true attitude. The GPU backend flattens the oriented model
 * onto the ground plane and draws it translucent (a banking plane's shadow
 * foreshortens); the software backend draws it level in flat black. */
void drawAircraftShadow(int16 shapeId, int32 worldX, int32 worldY, int16 groundAltitude,
                        int16 objYaw, int16 objPitch, int16 objRoll, int16 scaleShift) {
    drawWorldObjectCore(shapeId, 1, worldX, worldY, groundAltitude, objYaw, objPitch, objRoll, scaleShift);
}

/* Transform one world point (worldX/worldY in drawWorldObject's long convention,
 * altitude) into scene camera space, mirroring drawWorldObject's origin math at
 * scaleShift 0. A bare origin's projected screen position is scaleShift-invariant,
 * so this lands exactly where a smoke particle at the point would. Returns 1 if
 * the relative offset overflows int16 (too far — drop the endpoint). */
static int worldPointToCamera(long worldX, long worldY, int altitude,
                              long *baseX, long *camX, long *camY) {
    long relX, relY;
    int relHeight, rightShift;

    relX = worldX - playerJetFinePosX;
    relY = worldY + playerJetFinePosY - DRAW_WORLD_SIZE;
    relHeight = altitude - scaledAltitude;
    if ((curViewNo & VIEWF_EXTERNAL) != 0) {
        relX += playerJetFinePosX - camWorldX;
        relY += camWorldY - playerJetFinePosY;
        relHeight += scaledAltitude - camWorldZ;
    }
    /* scaleShift 0 -> -2 (half-scale) / -3 (full) in drawWorldObject; a right shift. */
    rightShift = (halfScaleRender != 0) ? 2 : 3;
    shiftLongRightInPlace(rightShift, &relX);
    shiftLongRightInPlace(rightShift, &relY);
    relHeight >>= (char)rightShift;
    if ((long)(int16)labs(relX) >= (long)0x7FFF) return 1;
    if ((long)(int16)labs(relY) >= (long)0x7FFF) return 1;
    /* Matches drawOrQueueObject's inputs after setViewPosition(0,0,-relHeight):
     * objRelX = (int16)relX, objRelY = -(int16)relY, objTransform[0] = relHeight
     * (+1 when altitude != 0, from posZ). */
    r3d_worldPointToCameraFar(-(int16)relY, relHeight + (altitude != 0),
                              (int16)relX, baseX, camX, camY);
    return 0;
}

/* Submit a world-space 3D line segment (cannon tracer / explosion spark) into the
 * current scene. worldX/worldY are in drawWorldObject's long convention (fine map
 * coord << 5), alt is altitude, color is a final palette index. Drawn like a model
 * line: depth-sorted + occluded (software), z-tested + fogged (GL). */
void drawWorldLine(long worldX1, long worldY1, int alt1,
                   long worldX2, long worldY2, int alt2, int color) {
    R3DLine ln;
    if (worldPointToCamera(worldX1, worldY1, alt1, &ln.baseXA, &ln.camXA, &ln.camYA))
        return;
    if (worldPointToCamera(worldX2, worldY2, alt2, &ln.baseXB, &ln.camXB, &ln.camYB))
        return;
    ln.color = color;
    r3d_submitLine(&ln);
}

static int roundToInt(float v) {
    return (int)(v < 0.0f ? v - 0.5f : v + 0.5f);
}

/* Fast 2D distance approximation (rangeApprox) at full 32-bit width: no int16
 * truncation and no 0x7FFF cap, so it can feed a bearing off FINE world deltas. */
int32 rangeApprox32(int32 dx, int32 dy) {
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    return dx > dy ? dx + (dy >> 1) : dy + (dx >> 1);
}

/* computeBearing on a delta pair too wide for its int16 inputs: shift both by the
 * same amount (the angle depends only on the ratio) until they fit. Lets the target
 * view take the bearing off the FINE world deltas instead of the coarse (>>5) map
 * units the original fed it — those coarse deltas requantize every render frame
 * under the sim/render decouple, so the tracked model shivered; the fine deltas
 * vary smoothly, so it steps at most one pixel at a time. */
int16 computeBearing32(int32 deltaX, int32 deltaY) {
    int32 m = (deltaX < 0 ? -deltaX : deltaX) | (deltaY < 0 ? -deltaY : deltaY);
    int sh = 0;
    while ((m >> sh) > 0x3fff) sh++;
    return computeBearing((int16)(deltaX >> sh), (int16)(deltaY >> sh));
}

/* worldX/worldY are the target's FINE world position (mapX<<5 scale, matching
 * playerJetFinePosX/playerJetFinePosY and Aircraft.worldX). The original took the coarse map coords
 * and subtracted the coarse jetCoarsePosX; with the port's render/sim
 * decouple both operands round to the ÷32 grid independently and beat ±1 against
 * each other between sim ticks, so the tracked model jittered on a ~32-unit grid.
 * Differencing the fine coords (once, below) and taking the bearing/pitch off those
 * fine deltas removes both the beat and the coarse angular snapping. */
void drawTargetView(int shapeId, int32 worldX, int32 worldY, int altitude, int objYaw, int objPitch, int objRoll, int mode, int shift) {
    int32 dxFine, dyFine, dzFine;
    int horizonY;
    int bearing;
    int viewRange;
    int vertOffset;
    int objGroup;
    int pitch;
    int modelOffset;
    int horizonColor;
    int headingDelta;
    int relX;
    int relY;
    int relZ;
    int fracX = 0, fracY = 0, fracZ = 0; /* Q8 sub-unit remainders of the submit position */
    char modelGroup;

    targetPanelShown = 1;

    modelOffset = shapeDataOffset(shapeId);
    targetViewParams->page = 1;

    dxFine = worldX - playerJetFinePosX;
    dyFine = worldY - playerJetFinePosY;
    dzFine = altitude - scaledAltitude;

    if (mode < 2) {
        trackCamRollAngle = 0;
        relX = (int)(dxFine >> WORLD_COORD_SHIFT);
        relY = (int)(dyFine >> WORLD_COORD_SHIFT);
        relZ = (int)(dzFine >> WORLD_COORD_SHIFT);
        /* Bearing/pitch off the fine deltas so the tracked model glides; the viewRange
         * (model size / tracking scale) keeps the original coarse magnitude. */
        bearing = computeBearing32(dxFine, -dyFine);
        pitch = computeBearing32(dzFine, rangeApprox32(dxFine, dyFine));
        viewRange = rangeApprox(relZ, rangeApprox(relX, relY));

        if (mode == 1) {
            trkRange = (int16)viewRange;
            trackSize = (int16)((viewRange >> 4) + 400);
            trackZoom = (int16)((trackSize << 5) / (viewRange + 1));
            viewRange = trackSize << 2;
            trackBearing = (int16)bearing;
            trackCamPitch = (int16)pitch;
        } else {
            /* Clamp before narrowing: an object much closer than the tracked one
             * has a scale that does not fit int16. */
            trackZoom = (int16)clampValue((trkRange << 5) / (viewRange + 1), 4, 0x100);
            headingDelta = ((int16)(bearing - trackBearing) >> 5) * trackZoom;
            vertOffset = ((pitch - trackCamPitch) >> 5) * trackZoom;
            if (abs(headingDelta) > 0x1000) {
                return;
            }
            if (abs(vertOffset) > 0x1000) {
                return;
            }
            bearing = (headingDelta << 2) + trackBearing;
            pitch = (vertOffset << 2) + trackCamPitch;
            viewRange = (trackSize << 5) / trackZoom << 2;
        }

        extraScaleShift = 2;
        if (shift < 0) {
            extraScaleShift = (uint8)(shift + 2);
            shift = 0;
        }
        /* The MFD is a ~1° telephoto: one whole unit of this offset is ~3 screen
         * pixels, and the original's integer sinMul/cosMul (truncating to whole
         * units) made the model saw-tooth around the aim point as the quantized
         * bearing/position raced each other. Compute the offset in float off the
         * same sine table the view matrix uses, round once, and hand the sub-unit
         * remainder to the transform as the Q8 viewer fraction — the model then
         * tracks the quantized camera exactly and sits still. */
        {
            float radius = (float)cosine((int16)pitch) * (float)viewRange * (1.0f / 32768.0f);
            float div = (float)(1 << (char)shift);
            float relXf = (float)sine((int16)bearing) * radius * (1.0f / 32768.0f) / div;
            float relYf = -((float)cosine((int16)bearing) * radius * (1.0f / 32768.0f)) / div;
            float relZf = (float)sine((int16)pitch) * (float)viewRange * (1.0f / 32768.0f) / div;
            relX = roundToInt(relXf);
            relY = roundToInt(relYf);
            relZ = roundToInt(relZf);
            /* transformAndCullObject folds `true rel = rel - frac/256`; the Y axis
             * is submitted negated (see the R3DSubmit below). */
            fracX = roundToInt(((float)relX - relXf) * 256.0f);
            fracY = roundToInt((relYf - (float)relY) * 256.0f);
            fracZ = roundToInt(((float)relZ - relZf) * 256.0f);
        }
    } else {
        relX = (int)(dxFine >> WORLD_COORD_SHIFT) << 4;
        relY = (int)(dyFine >> WORLD_COORD_SHIFT) << 4;
        relZ = (int)(dzFine >> 1);
        trackBearing = ourHeading;
        trackCamPitch = chaseViewPitch;
        trackCamRollAngle = ourRoll;
        trackZoom = 0x20;
        extraScaleShift = 2;
    }
    if (mode == 1 || mode == 3) {
        horizonY = (int16)((int32)trackZoom * (int32)(trackCamPitch >> 2) >> 5) + 156;
        if (horizonY < TARGET_PANEL_Y1 || trackCamPitch < (int16)0xe800) {
            horizonY = TARGET_PANEL_Y1;
        }
        if (horizonY > TARGET_PANEL_Y2 || trackCamPitch > 0x1800) {
            horizonY = TARGET_PANEL_Y2;
        }
        targetViewParams->color = colorLut[COLOR_CYAN];
        if (horizonY != TARGET_PANEL_Y1) {
            fillSpanRectImmediate(targetViewParams, TARGET_PANEL_X1, TARGET_PANEL_Y1, TARGET_PANEL_X2, horizonY);
        }
        horizonColor = world3dData[GROUND_COLOR_OFFSET];
        objGroup = (signed char)unitSideTable[shapeId & OBJECT_ID_MASK];
        if (objGroup & UNITSIDE_PAVED) {
            horizonColor = COLOR_DARKGRAY;
        }
        modelGroup = (char)(objGroup & UNITSIDE_KIND_MASK);
        if (modelGroup == TARGETKIND_SHIP || modelGroup == TARGETKIND_OIL_RIG || modelGroup == TARGETKIND_SUB_PEN) {
            horizonColor = COLOR_BLUE;
        }
        targetViewParams->color = colorLut[horizonColor];
        if (horizonY != TARGET_PANEL_Y2) {
            fillSpanRectImmediate(targetViewParams, TARGET_PANEL_X1, horizonY, TARGET_PANEL_X2, TARGET_PANEL_Y2);
        }
    }

    skipSharedVertices = 1;
    {
        R3DScene scene = {targetViewParams, -trackBearing, trackCamPitch, trackCamRollAngle, 0, 0, 0, 0};
        R3DSubmit obj = {world3dData + modelOffset, -objYaw, objPitch, objRoll, relX, -relY, relZ};
        r3d_beginScene(&scene);
        /* after beginScene: beginScene's setViewPosition cleared the frac */
        setViewPositionFrac(fracX, fracY, fracZ);
        r3d_submit(&obj);
        r3d_endScene();
    }
    skipSharedVertices = 0;

    if (mode == 1) {
        msgSet("BRG ");
        /* DOS `unsigned int` was 16-bit: a negative bearing wrapped into 0-359°.
         * Truncate to uint16 before the divide so the native 32-bit unsigned cast
         * doesn't blow a small negative up into millions. */
        msgAddInt((uint16)trackBearing / 0xb6);
        drawStringActivePage(stringBuffer, 248, 176, COLOR_WHITE);
    }
    extraScaleShift = 0;
}

int shapeDataOffset(int shapeId) {
    if (shapeId & SHAPEF_REGION) {
        return regionShapeOffsets[shapeId & OBJECT_ID_MASK];
    }
    return (int)(&aircraftModels[sharedShapeOffsets[shapeId]] - world3dData);
}

int16 clampRange(int16 value, int16 minVal, int16 maxVal) {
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

int clampValue(int value, int minVal, int maxVal) {
    if (value > maxVal) {
        return maxVal;
    }
    if (value < minVal) {
        return minVal;
    }
    return value;
}

#define XYDIST_MAX 0x7FFF

int rangeApprox(int deltaX, int deltaY) {
    long dist;
    deltaX = abs16Compat(deltaX);
    deltaY = abs16Compat(deltaY);
    /* Fast 2D distance approximation: max(abs) + half of min(abs). */
    if (deltaX > deltaY)
        dist = (int32)(deltaY >> 1) + (int32)deltaX;
    else
        dist = (int32)(deltaX >> 1) + (int32)deltaY;
    if (dist > XYDIST_MAX) dist = XYDIST_MAX;
    return (int16)dist;
}

int16 computeBearing(int16 deltaX, int16 deltaY) {
    int angle, bearing;
    int32 scaled;
    int larger, isSteep;
    int16 ratio;

    if (deltaX == 0) {
        if (deltaY > 0) return BEARING_NORTH;
        return (int16)BEARING_SOUTH;
    }
    if (deltaY == 0) {
        if (deltaX > 0) return BEARING_EAST;
        return (int16)BEARING_WEST;
    }
    if (abs16Compat(deltaX) > abs16Compat(deltaY)) {
        scaled = (int32)abs16Compat(deltaY) << 0xe;
        larger = abs16Compat(deltaX);
        isSteep = 1;
    } else {
        scaled = (int32)abs16Compat(deltaX) << 0xe;
        larger = abs16Compat(deltaY);
        isSteep = 0;
    }
    ratio = (int16)(scaled / larger);
    angle = ((0x2800 - ((abs(0x1333 - ratio) * 0xB00) >> 0xe)) * ratio) >> 0xe;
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
    return (int16)bearing;
}

int16 sinMul(int16 angle, int16 value) {
    /* Sine table values are fixed-point; fixedMulQ15Round applies the scale. */
    return (int16)fixedMulQ15Round(sine(angle), value);
}

int16 cosMul(int16 angle, int16 value) {
    enum { WORD_DEGREES_QUARTER_TURN = 0x4000 };
    return sinMul((int16)(angle + WORD_DEGREES_QUARTER_TURN), value);
}

/* sinMul/cosMul keeping 8 fractional bits (result = sinMul<<8 without the Q15
 * truncation) — for the external camera eye, where a whole-unit result makes
 * the view lurch as the offset rotates. */
long sinMulQ8(int angle, int value) {
    return ((long)sine((int16)angle) * value) >> 7;
}

long cosMulQ8(int angle, int value) {
    return sinMulQ8(angle + 0x4000, value);
}

int16 signOf(int16 value) {
    if (value == 0) {
        return 0;
    }
    if (value > 0) {
        return 1;
    }
    return -1;
}

void seedRng(void) {
    if (inputDisabled == 0) {
        seedNumber = (int16)getTimeOfDay();
    }
    srand(seedNumber);
}

#define RAND_SCALE_SHIFT 15

/* Random number from 0 up to, but not including, maxVal */
int randomRange(int maxVal) {
    /* DOS rand() is 15-bit (RAND_MAX 0x7fff); mask to match so the >>15 scaling yields [0, maxVal). */
    return (int)(((long)(rand() & 0x7fff) * (long)maxVal) >> RAND_SCALE_SHIFT);
}

/* One axis of a gun's dispersion, in 16-bit angle units (0x10000 = full turn,
 * so 1 milliradian ~= 10.4 units). The M61's spec cone is ~8 mil diameter; the
 * sum of two rolls gives a triangular distribution peaked on the aim line. */
int16 gunSpreadAngle(void) {
    return (int16)(randomRange(45) + randomRange(45) - 44);
}

int16 readButton(int16 button) {
    int16 value;

    if (inputDisabled) {
        value = 0;
    } else {
        value = (int16)(((commonInfo->setupUseJoy) ? misc_readJoyButton(button) : 0) + buttonKeys[button]);
    }
    return value;
}
