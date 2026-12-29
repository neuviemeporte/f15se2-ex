// 3D projection / tile-grid / map-geometry behavior tests (LINK_CORE + headless).
//
// Exercises the real deterministic geometry math against the linked core library:
// LOD coordinate scaling, shape-offset resolution, the 3DG tile-grid traversal,
// dynamic tile overrides, world<->tile index math, nearest-tile / waypoint
// selection, model vertex sign-mask + screen projection, aspect scaling, tac-map
// screen mapping, radar-scope + world->HUD projection, target range/bearing/loft,
// target-symbol category remap, and viewport setup. Golden values were
// hand-checked against the current source.
#include "egdata.h"
#include "egmsg.h"
#include "egtypes.h"
#include "inttype.h"
#include "struct.h"
#include "comm.h"
#include "headless.h"

#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <tuple>

extern uint32 scaleCoordToLod(int16 level, uint32 coord);
extern int mapXToScreen(int mapX);
extern int mapYToScreen(int mapY);
extern int objectToScreen(int mapX, int mapY, int16 *outScreenX, int16 *outScreenY);
extern void projectWorldToHud(int16 worldX, int16 worldY, int16 worldZ);
extern int32 rotateVectorComponent(int16 axis, int16 vecX, int16 vecY, int16 vecZ);
extern int16 computeMapTargetRange(int16 targetIdx);
extern int16 computeAircraftRange(int16 objIdx);
extern int16 computePlayerRange(int16 targetX, int16 targetY, int16 wantBearing);
extern int16 findOrPlaceTarget(int16 mapX, int16 mapY);
extern int16 computeBombFallPitch();
extern int16 getTargetShape(int16 wpIdx);
extern int16 isTargetOverWater(int16 wpIdx);
extern void setupViewport(const struct PageDesc *rect);
extern int16 lookupGridCell(int16 lod, int16 col, int16 row);
extern void replaceTileObject(struct TileObject *rec, int16 value, char tag);
extern int16 findReplacedTileObject(int16 lod, int16 subIndex, int16 tileX, int16 tileY);
extern void screenToTileIndex(int16 screenX, int16 screenY, int16 *outCol, int16 *outRow);
extern void computeTileBounds(int16 *minTileX, int16 *maxTileX, int16 *minTileY, int16 *maxTileY);
extern void setViewPosition(int16 viewX, int16 viewY, int16 viewZ);
extern struct TileObject *findNearestTileObject(uint32 worldX, uint32 worldY);
extern void testInsideNearestObject(uint32 worldX, uint32 worldY, uint32 worldZ);
extern int weaponEffectOnTarget(int weaponType, int objIdx);
extern void projectScopePoint(int mapX, int mapY);
extern void showTopMessage(const char *src);
extern void showBottomMessage(char *message);
extern void findPlanesFacingUp();
extern void projectModelVertices(int16 screenX, int16 screenY);
extern int16 aspectScaleY(int16 screenY);
extern int16 readButton(int16 button);
extern int shapeDataOffset(int shapeId);
extern int16 sine(int16 angle);
extern int16 cosine(int16 angle);

namespace {

// The scope's 5/6 vertical aspect (see projectScopePoint / scopeAspectY in egscope.c):
// the projection pre-divides the vertical offset so the GL x1.2 present restores a
// square top-down scope. Rounds to whole 320-space pixels the same way scopeRound
// does (half away from zero).
constexpr float kScopeAspectY = 5.0f / 6.0f;
inline int scopeRoundExpect(float v) {
    return static_cast<int>(v < 0.0f ? v - 0.5f : v + 0.5f);
}

// Behavior-sensitive constants are named here or explained at the use site.
// Remaining numeric literals are fixture data, indices, loop/math mechanics,
// or zero/null/sentinel resets.
enum GeometryOriginalConstant : int {
    kAngleQuarterTurn = 0x4000,
    kAngleHalfTurn = 0x8000,
    kAngleThreeQuarterTurn = 0xC000,
    kBearingCurveBase = 0x2800,
    kBearingCurveCenter = 0x1333,
    kBearingCurveScale = 0x0B00,
    kRangeMax = 0x7FFF,
    kQ15ProductShift = 15,
    kQ15RoundBitShift = 14,
    kGridParentCell = 3,
    kGridLeafCell = 9,
    kTileOverrideValueOld = 0x1234,
    kTileOverrideValueNew = 0x4567,
    kTileOverrideShapeOld = 0x22,
    kTileOverrideShapeNew = 0x33,
    kCompatWeaponType = 4,
    kCompatTargetCategory = 7,
    kDynamicShapeFlag = 0x100,
    kShapeOffsetTableSlot = 50,
    kAircraftModelSlotOffset = 0x92,
    kDynamicShapeSlotOffset = 0xC3,
    kShapeOffsetTableEntries = 100,
    kWorld3dClearBytes = 0x100, /* model-header region the tile tests touch */
    kRadarProjectionCenterX = 160,
    kRadarProjectionCenterY = 152,
    kRadarClipRight = 195,
    kRadarClipTop = 107,
    kRadarBaseShift = 7,
    kReadAxisDisabledAccum = 77,
    kAspectInputY = 40,
    kAspectScaledY = 30,
    kVertexSignMaskCount = 2,
    kVertexNegativeNormal = -1,
    kVertexPositiveNormal = 1,
    kVertexSignMaskAfterNegativeFirstEdge = -2,
    kProjectVertexCount = 2,
    kProjectVertexX0 = 32,
    kProjectVertexY0 = 16,
    kProjectVertexX1 = -8,
    kProjectVertexY1 = -4,
    kPackedVertexCount = 1,
    kPackedVertexOpcode = 0x80 | kPackedVertexCount,
    kPackedVertexRef = 2,
    kPackedVertexXIndex = 3,
    kPackedVertexYIndex = 4,
    kPackedVertexX = 64,
    kPackedVertexY = -32,
    kProjectScreenX = 10,
    kProjectScreenY = 20,
    kProjectTileZoomShift = 1,
    kMapModelCenterX = 100,
    kMapModelCenterY = 80,
    kHudProjCenterX = 160,
    kHudProjFullHeightCenterY = 100,
    kHudProjWorldX = 1000,
    kHudProjWorldY = 2000,
    kHudProjViewZ = 320,
    kHudProjStoredDepth = -2,
    kHudProjOffscreenWorldX = 900,
    kHudCrashCamFlag = 0x80,
    kHudCamEyeDelta = 32,
    kHudProjNearPositiveZ = 640,
    kHudProjPostClipXWorld = 1009,
    kHudProjPostClipYWorld = 2010,
    kHudProjNarrowPageBottom = 56,
    kMapRangeTargetIdx = 6,
    kSimRangeObjIdx = 3,
    kTargetIdentifiedFlag = 0x80,
    kWaterTargetCategory = 12,
    kLandTargetCategory = 7,
    kWaterTargetSymbol = 0x22,
    kLandTargetSymbol = 0x33,
    kExplicitTargetSymbol = 0x155,
    kWaypointLookupMapX = 128,
    kWaypointLookupMapY = 32640,
    kWaypointLookupShape = 2,
    kWaypointDynamicNameBase = 0x100,
    kWaypointExistingIndex = 1,
    kWaypointSmokeSourceReset = -1,
    kTimedMessageFrames = 12,
    kNearestTileShape = 5,
    kNearestTileDynamicShape = 7,
    kNearestTileDynamicValue = 0x2345,
    kNearestTileTargetCategory = 1,
    kNearestTileModelOffset = 0,
};

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(1);
    }
}

int sar32(int32 value, int count) {
    return value >= 0
        ? static_cast<int>(static_cast<uint32>(value) >> count)
        : -static_cast<int>((static_cast<uint32>(-value) + ((1u << count) - 1u)) >> count);
}

int expectedFixedMulQ14(int a, int b) {
    const int32 p = static_cast<int32>(a) * static_cast<int32>(b);
    return sar32(p, kQ15ProductShift) + (sar32(p, kQ15RoundBitShift) & 1);
}

int expectedRangeApprox(int dx, int dy) {
    dx = std::abs(dx);
    dy = std::abs(dy);
    const long dist = dx > dy ? static_cast<long>(dy >> 1) + dx
                              : static_cast<long>(dx >> 1) + dy;
    return dist > kRangeMax ? kRangeMax : static_cast<int>(dist);
}

int expectedBearing(int deltaX, int deltaY) {
    if (deltaX == 0) return deltaY > 0 ? 0 : kAngleHalfTurn;
    if (deltaY == 0) return deltaX > 0 ? kAngleQuarterTurn : kAngleThreeQuarterTurn;

    const int absX = std::abs(deltaX);
    const int absY = std::abs(deltaY);
    const bool swapped = absX > absY;
    const int32 numer = static_cast<int32>(swapped ? absY : absX) << 14;
    const int denom = swapped ? absX : absY;
    const int ratio = static_cast<int>(numer / denom);
    const int angle = static_cast<int>(
        ((kBearingCurveBase - (((long)std::abs(kBearingCurveCenter - ratio) * kBearingCurveScale) >> 14)) *
         static_cast<long>(ratio)) >> 14);

    if (deltaX > 0) {
        return deltaY > 0 ? (swapped ? kAngleQuarterTurn - angle : angle)
                          : (swapped ? angle + kAngleQuarterTurn : kAngleHalfTurn - angle);
    }
    return deltaY > 0 ? (swapped ? angle + kAngleThreeQuarterTurn : -angle)
                      : (swapped ? kAngleThreeQuarterTurn - angle : angle + kAngleHalfTurn);
}

void setLe16(uint8 *p, int value) {
    p[0] = static_cast<uint8>(value & 0xff);
    p[1] = static_cast<uint8>((value >> 8) & 0xff);
}

void zeroTileGridBuffers() {
    for (int i = 0; i < 64; ++i) gridResWorld[i] = 0;
    for (int i = 0; i < 0x100; ++i) gridRes3[i] = 0;
    for (int i = 0; i < 0x200; ++i) {
        gridRes2[i] = 0;
        gridRes1[i] = 0;
        gridRes0[i] = 0;
    }
}

} // namespace

int main() {
    test_headless_init();

    // --- scaleCoordToLod rounded LOD shifts (eg3dproj) ----------------------
    for (auto [level, coord, expected] : {std::tuple{4, 0x10000u, (0x10000u + 0x20u) >> 6},
                                          std::tuple{3, 0x10000u, (0x10000u + 8u) >> 4},
                                          std::tuple{2, 0x10000u, (0x10000u + 2u) >> 2},
                                          std::tuple{1, 0x10000u, 0x10000u},
                                          std::tuple{0, 0x10000u, 0x20000u},
                                          std::tuple{-1, 0x1234u, 0x2468u}}) {
        require(scaleCoordToLod(level, coord) == expected,
                "scaleCoordToLod matches original rounded LOD shifts");
    }

    // --- shapeDataOffset aircraft vs dynamic model resolution (egmath) ------
    regionShapeOffsets[0] = 0;
    regionShapeOffsets[kShapeOffsetTableSlot] = kDynamicShapeSlotOffset;
    sharedShapeOffsets[0] = 0;
    sharedShapeOffsets[1] = kAircraftModelSlotOffset;
    require(shapeDataOffset(0) == AIRCRAFT_MODELS_OFFSET,
            "shapeDataOffset maps zero aircraft model slot to aircraft base");
    require(shapeDataOffset(1) == AIRCRAFT_MODELS_OFFSET + kAircraftModelSlotOffset,
            "shapeDataOffset adds aircraft model table offsets");
    require(shapeDataOffset(kDynamicShapeFlag) == 0,
            "shapeDataOffset maps dynamic shape zero through buf3d3");
    require(shapeDataOffset(kDynamicShapeFlag | kShapeOffsetTableSlot) == kDynamicShapeSlotOffset,
            "shapeDataOffset maps dynamic shape ids through buf3d3");

    // --- lookupGridCell recursive tile-grid traversal (eg3dgrid) ----------------
    zeroTileGridBuffers();
    gridResWorld[(1 + 2) + ((-1 + 2) << 3)] = kGridParentCell;
    gridRes3[6 + (7 << 4)] = kGridParentCell;
    gridRes2[1 + ((2 << 2) + (kGridParentCell << 4))] = kGridParentCell;
    gridRes1[3 + ((1 << 2) + (kGridParentCell << 4))] = kGridParentCell;
    gridRes0[2 + ((3 << 2) + (kGridParentCell << 4))] = kGridLeafCell;
    require(lookupGridCell(4, 1, -1) == kGridParentCell,
            "egLookupGridCell LOD 4 applies original +2 top-grid offset");
    require(lookupGridCell(3, 6, 7) == kGridParentCell,
            "egLookupGridCell LOD 3 reads first 3DG child grid");
    require(lookupGridCell(2, 25, 30) == kGridParentCell,
            "egLookupGridCell LOD 2 recurses through LOD 3 parent cell");
    require(lookupGridCell(1, 103, 121) == kGridParentCell,
            "egLookupGridCell LOD 1 recurses through LOD 2 parent cell");
    require(lookupGridCell(0, 414, 487) == kGridLeafCell,
            "egLookupGridCell LOD 0 recurses through LOD 1 parent cell");
    require(lookupGridCell(4, -3, 0) == 0 && lookupGridCell(0, 0x400, 0) == 0,
            "egLookupGridCell rejects original out-of-bounds coordinates");

    // --- replaceTileObject / findReplacedTileObject dynamic overrides (eg3dmap) ---------
    struct TileSceneObject sceneObject = {};
    struct TileObject tileObject = {};
    tileItemsUsed = 0;
    addedTileIdx = -1;
    tileObject.entry = &sceneObject;
    tileObject.lod = 2;
    tileObject.subIndex = 4;
    tileObject.tileX = 6;
    tileObject.tileY = 8;
    replaceTileObject(&tileObject, kTileOverrideValueOld, static_cast<char>(kTileOverrideShapeOld));
    require(tileItemsUsed == 1, "replaceTileObject appends one dynamic tile override");
    require((sceneObject.shape & 0x80) != 0, "replaceTileObject marks the source scene object as overridden");
    require(addedTileList[0].lod == tileObject.lod &&
                addedTileList[0].subIndex == tileObject.subIndex &&
                addedTileList[0].tileX == tileObject.tileX &&
                addedTileList[0].tileY == tileObject.tileY &&
                addedTileList[0].value == kTileOverrideValueOld &&
                addedTileList[0].shape == kTileOverrideShapeOld,
            "replaceTileObject preserves original packed lod/sub/tile/value/shape bytes");
    tileObject.shapeOff = 0;
    tileObject.flag = 0;
    replaceTileObject(&tileObject, kTileOverrideValueNew, static_cast<char>(kTileOverrideShapeNew));
    require(findReplacedTileObject(2, 4, 6, 8) == kTileOverrideValueNew,
            "findReplacedTileObject returns the newest matching override");
    require(addedTileIdx == 1, "findReplacedTileObject leaves index at the matching override");
    require(findReplacedTileObject(2, 4, 6, 7) == 0,
            "findReplacedTileObject returns zero for missing tile keys");

    struct TileSceneObject lastSceneObject = {};
    tileObject.entry = &lastSceneObject;
    tileItemsUsed = DYN_TILE_ENTRY_MAX - 1;
    replaceTileObject(&tileObject, kTileOverrideValueNew, static_cast<char>(kTileOverrideShapeNew));
    require(tileItemsUsed == DYN_TILE_ENTRY_MAX && (lastSceneObject.shape & 0x80) != 0,
            "replaceTileObject fills the last slot of the override table");
    struct TileSceneObject rejectedSceneObject = {};
    const int16 threatRefZBefore = aimPointZ;
    tileObject.entry = &rejectedSceneObject;
    replaceTileObject(&tileObject, kTileOverrideValueOld, static_cast<char>(kTileOverrideShapeOld));
    require(tileItemsUsed == DYN_TILE_ENTRY_MAX && rejectedSceneObject.shape == 0 &&
                aimPointZ == threatRefZBefore,
            "replaceTileObject leaves the tile object alone when the table is full");
    tileItemsUsed = 0;

    // --- screenToTileIndex centered 4:3 conversion (eg3dmap) -----------------
    viewCenterX = 100;
    viewCenterY = 50;
    mapPixelX = 120;
    mapPixelY = 90;
    tileSize = 16;
    int16 tileCol = 0;
    int16 tileRow = 0;
    screenToTileIndex(140, 80, &tileCol, &tileRow);
    require(tileCol == ((140 - 100 + 120) / 16) &&
                tileRow == (((80 - 50) * 4 / 3 + 90) / 16),
            "screenToTileIndex preserves original centered 4:3 tile conversion");

    // --- computeTileBounds clamps (eg3dmap) ---------------------------------
    clipMaxX = 319;
    clipMaxY = 199;
    tilesPerSide = 20;
    viewCenterX = 200;
    viewCenterY = 160;
    mapPixelX = 0;
    mapPixelY = 0;
    tileSize = 16;
    int16 minTileX = -1;
    int16 maxTileX = -1;
    int16 minTileY = -1;
    int16 maxTileY = -1;
    computeTileBounds(&minTileX, &maxTileX, &minTileY, &maxTileY);
    require(minTileX == 0 && minTileY == 0,
            "computeTileBounds clamps negative minimum tile bounds to zero");
    require(maxTileX == ((clipMaxX - viewCenterX + mapPixelX) / tileSize) &&
                maxTileY == (((clipMaxY - viewCenterY) * 4 / 3 + mapPixelY) / tileSize),
            "computeTileBounds computes unclamped maximum tile bounds with original formula");
    viewCenterX = -100;
    viewCenterY = -100;
    computeTileBounds(&minTileX, &maxTileX, &minTileY, &maxTileY);
    require(maxTileX == tilesPerSide - 1 && maxTileY == tilesPerSide - 1,
            "computeTileBounds clamps maximum tile bounds to grid dimension");

    // --- setViewPosition camera-position store (eg3dcam) --------------------
    setViewPosition(123, -456, 789);
    require(viewPosX == 123 && viewPosY == -456 && viewPosZ == 789,
            "setViewPosition stores original camera position globals");

    // --- readButton disabled-input path (egmath) -------------------------
    struct GameComm axisComm = {};
    commonInfo = &axisComm;
    inputDisabled = 1;
    buttonKeys[0] = kReadAxisDisabledAccum;
    require(readButton(0) == 0,
            "readButton preserves original disabled-input zero return");
    inputDisabled = 0;

    // --- testInsideNearestObject skips the ground (eg3dmap) -----------------
    {
        struct TileSceneObject tile[3] = {};
        zeroTileGridBuffers();
        std::memset(tileObjectCounts, 0, sizeof(tileObjectCounts));
        std::memset(terrainTileStarts, 0, sizeof(terrainTileStarts));
        std::memset(regionShapeOffsets, 0, sizeof(uint16) * kShapeOffsetTableEntries);
        std::memset(world3dData, 0, kWorld3dClearBytes);
        tileObjectCounts[4][0] = 3;
        terrainTileStarts[4][0] = tile;
        tile[1].x = 0x700;
        tile[2].x = 0x100;
        testInsideNearestObject(0x800 << 6, 0x800 << 6, 0);
        require(hitTileObject.entry == &tile[2] && hitTileObject.dist == 0x100,
                "testInsideNearestObject tests the last object of a tile and not the ground");
    }

    // --- findNearestTileObject target-model selection (eg3dmap) -------------
    {
        struct TileSceneObject targetScene = {};
        zeroTileGridBuffers();
        std::memset(tileObjectCounts, 0, sizeof(tileObjectCounts));
        std::memset(terrainTileStarts, 0, sizeof(terrainTileStarts));
        std::memset(regionShapeOffsets, 0, sizeof(uint16) * kShapeOffsetTableEntries);
        std::memset(unitSideTable, 0, sizeof(unitSideTable));
        std::memset(world3dData, 0, kWorld3dClearBytes);
        tileItemsUsed = 0;
        addedTileIdx = -1;
        targetScene.shape = kNearestTileShape;
        tileObjectCounts[1][0] = 1;
        tileObjectCounts[2][0] = 1;
        terrainTileStarts[1][0] = &targetScene;
        terrainTileStarts[2][0] = &targetScene;
        unitSideTable[kNearestTileShape] = kNearestTileTargetCategory;
        render3DTiles = 0;
        require(findNearestTileObject(0, 0) == nullptr,
                "findNearestTileObject skips original empty target models when tile rendering is disabled");

        world3dData[kNearestTileModelOffset + 2] = 1;
        require(findNearestTileObject(0, 0) == &hitTileObject &&
                    hitTileObject.id == kNearestTileShape,
                "findNearestTileObject accepts original target models with a nonzero third header byte");

        world3dData[kNearestTileModelOffset + 2] = 0;
        render3DTiles = 1;
        require(findNearestTileObject(0, 0) == &hitTileObject &&
                    hitTileObject.id == kNearestTileShape,
                "findNearestTileObject keeps empty target models when original 3D tile rendering is enabled");

        tileItemsUsed = 0;
        addedTileIdx = -1;
        targetScene.shape = 0x80 | kNearestTileShape;
        tileObjectCounts[2][0] = 0;
        for (int sample = 0; sample < 9; ++sample) {
            addedTileList[tileItemsUsed].lod = 1;
            addedTileList[tileItemsUsed].subIndex = 0;
            addedTileList[tileItemsUsed].tileX =
                static_cast<uint8>(1 + neighborX[sample]);
            addedTileList[tileItemsUsed].tileY =
                static_cast<uint8>(1 + neighborY[sample]);
            addedTileList[tileItemsUsed].value = kNearestTileDynamicValue;
            addedTileList[tileItemsUsed].shape = kNearestTileDynamicShape;
            ++tileItemsUsed;
        }
        regionShapeOffsets[kNearestTileDynamicShape] = kNearestTileModelOffset;
        require(findNearestTileObject(0x1000, 0x1000) == &hitTileObject &&
                    hitTileObject.id == kNearestTileDynamicShape &&
                    addedTileIdx >= 0,
                "findNearestTileObject applies the newest original dynamic tile override before choosing model data");
    }

    // --- aspectScaleY 3/4 vertical scale (eg3dmap) --------------------------
    require(aspectScaleY(kAspectInputY) == kAspectScaledY,
            "aspectScaleY preserves the original 3/4 vertical scale");

    // --- findPlanesFacingUp edge-normal sign bits (eg3dmap) ----------------
    {
        uint8 edgeStream[20] = {};
        edgeStream[0] = kVertexSignMaskCount;
        setLe16(edgeStream + 5, kVertexNegativeNormal);
        setLe16(edgeStream + 13, kVertexPositiveNormal);
        modelStreamPtr = reinterpret_cast<char *>(edgeStream);
        findPlanesFacingUp();
        require(modelPlaneCount == kVertexSignMaskCount &&
                    modelWidePlaneMasks == 0 &&
                    visiblePlanesLo == kVertexSignMaskAfterNegativeFirstEdge &&
                    visiblePlanesHi == -1,
                "findPlanesFacingUp flips the original low sign-mask bit for negative edge normals");
    }

    // --- projectModelVertices inline + packed vertex expansion (eg3dmap) ----
    {
        uint8 vertexStream[24] = {};
        vertexStream[0] = kProjectVertexCount;
        setLe16(vertexStream + 3, kProjectVertexX0);
        setLe16(vertexStream + 5, kProjectVertexY0);
        setLe16(vertexStream + 11, kProjectVertexX1);
        setLe16(vertexStream + 13, kProjectVertexY1);
        modelStreamPtr = reinterpret_cast<char *>(vertexStream);
        modelWidePlaneMasks = 0;
        tacmapZoomShiftBits = kProjectTileZoomShift;
        viewCenterX = kMapModelCenterX;
        viewCenterY = kMapModelCenterY;
        projectModelVertices(kProjectScreenX, kProjectScreenY);
        require(modelVtxCount == kProjectVertexCount &&
                    vtxScratch.vproj.in[0].num == 1 &&
                    vtxScratch.vproj.in[0].div == 1 &&
                    vtxScratch.vproj.x.v[0] == ((kProjectVertexX0 >> kProjectTileZoomShift) + kProjectScreenX + kMapModelCenterX) &&
                    vtxScratch.vproj.y.v[0] == (-aspectScaleY((kProjectVertexY0 >> kProjectTileZoomShift) + kProjectScreenY) + kMapModelCenterY) &&
                    vtxScratch.vproj.x.v[1] == ((kProjectVertexX1 >> kProjectTileZoomShift) + kProjectScreenX + kMapModelCenterX),
                "projectModelVertices expands inline vertex coordinates into original screen-space vproj slots");

        uint8 packedVertexStream[8] = {};
        packedVertexStream[0] = kPackedVertexOpcode;
        packedVertexStream[3] = kPackedVertexRef;
        objectPointXSlots[kPackedVertexRef] = kPackedVertexXIndex;
        objectPointYSlots[kPackedVertexRef] = kPackedVertexYIndex;
        pointVertPoolOfX[kPackedVertexXIndex] = kPackedVertexX;
        pointVertPoolOfY[kPackedVertexYIndex] = kPackedVertexY;
        modelStreamPtr = reinterpret_cast<char *>(packedVertexStream);
        modelWidePlaneMasks = 0;
        projectModelVertices(kProjectScreenX, kProjectScreenY);
        require(modelVtxCount == kPackedVertexCount &&
                    vtxScratch.vproj.x.v[0] == ((kPackedVertexX >> kProjectTileZoomShift) + kProjectScreenX + kMapModelCenterX) &&
                    vtxScratch.vproj.y.v[0] == (-aspectScaleY((kPackedVertexY >> kProjectTileZoomShift) + kProjectScreenY) + kMapModelCenterY),
                "projectModelVertices expands original packed vertex references through the optional coordinate tables");
    }

    // --- weaponEffectOnTarget weapon/category table lookup (egtacmap) --------
    targetObjectTable[5].objectIdx = 0x80 | 2;
    unitSideTable[2] = kCompatTargetCategory;
    require(weaponEffectOnTarget(kCompatWeaponType, 5) ==
                static_cast<int>(static_cast<int8>(
                    targetCompatTable[kCompatWeaponType][kCompatTargetCategory])),
            "missileTargetCompat masks target name and indexes original weapon/category table");

    // --- mapXToScreen / mapYToScreen zoom mapping (egtacmap) ----------------
    mapCenterX = 0x2000;
    mapCenterY = 0x3000;
    mapZoomLevel = 8;
    require(mapXToScreen(0x2400) == (((0x2400 - 0x2000) >> 2) + 60),
            "mapXToScreen uses original center and zoom formula");
    require(mapYToScreen(0x3400) == ((((0x3400 - 0x3000) >> 2) * 3 >> 1 >> 1) + 140),
            "mapYToScreen uses original 3/4 vertical aspect formula");

    // --- projectScopePoint radar-scope projection + clip (egui) ---------------
    jetCoarsePosX = 0x2000;
    jetCoarsePosY = 0x3000;
    ourHeading = 0;
    radarScopeRange = 1;
    projectScopePoint(0x2100, 0x2F00);
    {
        // projectScopePoint carries the fraction the original's >>shift dropped: it
        // scales the world delta in float, rotates by ourHeading with the shared
        // sine table, applies the 5/6 vertical aspect, then rounds. Reproduce that
        // to track the intended projection rather than the old pure-integer form.
        const int shift = kRadarBaseShift - static_cast<char>(radarScopeRange);
        const float inv = 1.0f / static_cast<float>(1 << shift);
        const float c = static_cast<float>(cosine(ourHeading)) / 32768.0f;
        const float s = static_cast<float>(sine(ourHeading)) / 32768.0f;
        const float fsx = static_cast<float>(0x2100 - 0x2000) * inv;
        const float fsy = static_cast<float>(0x3000 - 0x2F00) * inv;
        const int expX = scopeRoundExpect(static_cast<float>(kRadarProjectionCenterX) + (c * fsx - s * fsy));
        const int expY = scopeRoundExpect(static_cast<float>(kRadarProjectionCenterY) - (c * fsy + s * fsx) * kScopeAspectY);
        require(vtxScratch.vproj.x.lo == expX &&
                    vtxScratch.vproj.y.lo == expY &&
                    screenProjectedDist == 0,
                "projectMapPoint projects to the float radar-center mapping (5/6 aspect) for visible points");
    }
    projectScopePoint(0x4000, 0x3000);
    require(screenProjectedDist == -1 && vtxScratch.vproj.x.lo > kRadarClipRight,
            "projectMapPoint marks points outside the original radar clip as hidden");
    projectScopePoint(0x2000, 0x1000);
    require(screenProjectedDist == -1 && vtxScratch.vproj.y.lo < kRadarClipTop,
            "projectMapPoint applies the original vertical radar clip bounds");

    // --- objectToScreen scope-clip acceptance (egtacmap) --------------------
    cockpitVisible = 1;
    scopeClipBoundXMin = 10;
    scopeClipBoundXMax = 200;
    scopeClipBoundYMin = 20;
    scopeLimitBoundYMax = 180;
    int16 sx = 0;
    int16 sy = 0;
    require(objectToScreen(0x2000, 0x3000, &sx, &sy) == 1 && sx == 60 && sy == 140,
            "objectToScreen accepts points inside scope clip");
    require(objectToScreen(0, 0, &sx, &sy) == 0,
            "objectToScreen rejects points outside scope clip");
    cockpitVisible = 0;
    require(objectToScreen(0x2000, 0x3000, &sx, &sy) == 0,
            "objectToScreen rejects when HUD is hidden");

    // --- showTopMessage / showBottomMessage HUD text + timers (egtacmap) ----------
    framesPerSecond = 4; // timer = frameRateScaling * 3
    showTopMessage("status");
    require(std::strcmp(viewMessageText, "status") == 0 &&
                topMessageTimer == kTimedMessageFrames,
            "hudMessage copies HUD text and sets the original three-second timer");
    char timedMessage[] = "director";
    showBottomMessage(timedMessage);
    require(std::strcmp(hudMsgShown, "director") == 0 &&
                bottomMessageTimer == kTimedMessageFrames,
            "setTimedMessage copies director text and sets the original three-second timer");

    const std::string longText(200, 'x');
    msgSet("Range ");
    msgAddInt(-12);
    require(std::strcmp(stringBuffer, "Range -12") == 0, "message helpers build text and numbers");
    msgAdd(longText.c_str());
    require(std::strlen(stringBuffer) == sizeof(stringBuffer) - 1, "msgAdd cuts off text that does not fit");
    msgAddInt(7);
    require(std::strlen(stringBuffer) == sizeof(stringBuffer) - 1, "msgAddInt leaves a full buffer alone");
    msgSet(longText.c_str());
    require(std::strlen(stringBuffer) == sizeof(stringBuffer) - 1, "msgSet cuts off text that does not fit");
    showTopMessage(longText.c_str());
    require(std::strlen(viewMessageText) == sizeof(viewMessageText) - 1, "hudMessage cuts off text that does not fit");

    // --- rotateVectorComponent X,Z,Y column access (egtgt2) -----------------
    for (int i = 0; i < 9; ++i) {
        camOrientMatrix[i] = 0;
    }
    camOrientMatrix[0] = 0x4000;
    camOrientMatrix[3] = -0x2000;
    camOrientMatrix[6] = 0x3000;
    const long expectedRot =
        expectedFixedMulQ14(camOrientMatrix[0], 3000) +
        expectedFixedMulQ14(camOrientMatrix[3], 1000) +
        expectedFixedMulQ14(camOrientMatrix[6], -2000);
    require(rotateVectorComponent(0, 3000, -2000, 1000) == expectedRot,
            "rotateVectorComponent preserves X,Z,Y column access");

    // --- projectWorldToHud perspective projection + clipping (egtgt2) -------
    // Permutation view matrix maps relX->camX, relY->camY, relZ->camDepth.
    for (int i = 0; i < 9; ++i) {
        camOrientMatrix[i] = 0;
    }
    camOrientMatrix[0] = kRangeMax;
    camOrientMatrix[5] = kRangeMax;
    camOrientMatrix[7] = kRangeMax;
    jetCoarsePosX = kHudProjWorldX;
    jetCoarsePosY = kHudProjWorldY;
    scaledAltitude = kHudProjViewZ;
    curViewNo = VIEW_COCKPIT;
    halfScaleRender = 0;
    pageFront->clipBottom = 199;
    projectWorldToHud(kHudProjWorldX, kHudProjWorldY, 0);
    require(vtxScratch.vproj.x.lo == kHudProjCenterX &&
                vtxScratch.vproj.y.lo == kHudProjFullHeightCenterY &&
                screenProjectedDist == kHudProjStoredDepth,
            "projectWorldToHud projects centered points through the original full-height HUD center");
    curViewNo = (ViewMode)kHudCrashCamFlag;
    playerJetFinePosX = camWorldX + kHudCamEyeDelta;
    playerJetFinePosY = camWorldY;
    camWorldZ = scaledAltitude;
    projectWorldToHud(kHudProjWorldX, kHudProjWorldY, 0);
    require(vtxScratch.vproj.x.lo != -1,
            "projectWorldToHud preserves original crash-camera relative-eye adjustment path");
    curViewNo = VIEW_COCKPIT;
    projectWorldToHud(kHudProjWorldX, kHudProjWorldY, kHudProjNearPositiveZ);
    require(vtxScratch.vproj.x.lo == -1,
            "projectWorldToHud rejects points behind the original camera depth plane");
    halfScaleRender = 1;
    projectWorldToHud(kHudProjPostClipXWorld, kHudProjWorldY, 0);
    require(vtxScratch.vproj.x.lo != -1,
            "projectWorldToHud preserves original half-scale projection path");
    halfScaleRender = 0;
    projectWorldToHud(kHudProjOffscreenWorldX, kHudProjWorldY, 0);
    require(vtxScratch.vproj.x.lo == -1,
            "projectWorldToHud rejects points outside the original depth-vs-X frustum");
    projectWorldToHud(kHudProjPostClipXWorld, kHudProjWorldY, 0);
    require(vtxScratch.vproj.x.lo == -1,
            "projectWorldToHud preserves original post-projection X clipping");
    projectWorldToHud(kHudProjWorldX, kHudProjPostClipYWorld, 0);
    require(vtxScratch.vproj.x.lo == -1,
            "projectWorldToHud preserves original post-projection Y clipping");
    pageFront->clipBottom = kHudProjNarrowPageBottom;
    projectWorldToHud(kHudProjWorldX, kHudProjWorldY, 0);
    require(vtxScratch.vproj.y.lo == kHudProjNarrowPageBottom,
            "projectWorldToHud uses the original narrow-HUD vertical center");
    pageFront->clipBottom = 199;

    // --- computePlayerRange / map / sim range (egtgt2) --------------------
    jetCoarsePosX = 5000;
    jetCoarsePosY = 7000;
    const int range = computePlayerRange(4700, 7600, 1);
    require(range == expectedRangeApprox(300, -600),
            "computeTargetBearing stores original range approximation");
    require(targetRange == range, "computeTargetBearing writes g_targetRange");
    require(static_cast<uint16>(targetDir) == static_cast<uint16>(expectedBearing(-300, -600)),
            "computeTargetBearing writes original bearing when requested");
    targetDir = 1234;
    computePlayerRange(4700, 7600, 0);
    require(targetDir == 1234, "computeTargetBearing leaves bearing unchanged when not requested");

    targetObjectTable[kMapRangeTargetIdx].mapX = 4700;
    targetObjectTable[kMapRangeTargetIdx].mapY = 7600;
    require(computeMapTargetRange(kMapRangeTargetIdx) == expectedRangeApprox(300, -600) &&
                static_cast<uint16>(targetDir) == static_cast<uint16>(expectedBearing(-300, -600)),
            "computeMapTargetRange reads map target coordinates and requests original bearing update");
    targetDir = 4321;
    mapPlaneList[kSimRangeObjIdx].mapX = 4700;
    mapPlaneList[kSimRangeObjIdx].mapY = 7600;
    require(computeAircraftRange(kSimRangeObjIdx) == expectedRangeApprox(300, -600) &&
                targetDir == 4321,
            "computeSimObjectRange reads sim-object coordinates without updating bearing");

    // --- computeBombFallPitch unsigned divide (egtgt2) --------------------------
    ourPitch = 0x1000;
    scaledAltitude = 0x2000;
    require(computeBombFallPitch() ==
                static_cast<int>((static_cast<unsigned long>((0x4000 - std::abs(ourPitch)) << 12) /
                                  static_cast<unsigned int>(scaledAltitude + 0x1000)) -
                                 0x4000),
            "computeBombFallPitch matches original unsigned divide formula");

    // --- isTargetOverWater / getTargetShape category remap (egtgt2) --------
    waterWreckShape[0] = kWaterTargetSymbol;
    groundWreckageObjectShape[0] = kLandTargetSymbol;
    targetObjectTable[kMapRangeTargetIdx].flags = kTargetIdentifiedFlag;
    targetObjectTable[kMapRangeTargetIdx].objectIdx = 2;
    unitSideTable[2] = kWaterTargetCategory;
    require(isTargetOverWater(kMapRangeTargetIdx) == 1 &&
                getTargetShape(kMapRangeTargetIdx) == kWaterTargetSymbol + 0x100,
            "isTargetOverWater and getTargetSymbol preserve original water-category symbol remap");
    unitSideTable[2] = kLandTargetCategory;
    require(isTargetOverWater(kMapRangeTargetIdx) == 0 &&
                getTargetShape(kMapRangeTargetIdx) == kLandTargetSymbol + 0x100,
            "getTargetSymbol uses the original land symbol for identified non-water targets");
    targetObjectTable[kMapRangeTargetIdx].flags = 0;
    targetObjectTable[kMapRangeTargetIdx].objectIdx = kExplicitTargetSymbol;
    require(getTargetShape(kMapRangeTargetIdx) == kExplicitTargetSymbol,
            "getTargetSymbol returns the explicit target name index when the identified flag is clear");

    // --- findOrPlaceTarget dynamic-waypoint creation + reuse (egtgt2) -------
    {
        struct TileSceneObject waypointScene = {};
        zeroTileGridBuffers();
        std::memset(tileObjectCounts, 0, sizeof(tileObjectCounts));
        std::memset(terrainTileStarts, 0, sizeof(terrainTileStarts));
        std::memset(unitSideTable, 0, sizeof(unitSideTable));
        std::memset(targetObjectTable, 0, sizeof(targetObjectTable));
        std::memset(world3dData, 0, kWorld3dClearBytes);
        std::memset(regionShapeOffsets, 0, sizeof(uint16) * kShapeOffsetTableEntries);
        tileItemsUsed = 0;
        addedTileIdx = -1;
        world3dData[0] = 1;
        waypointScene.shape = kWaypointLookupShape;
        tileObjectCounts[1][0] = 1;
        tileObjectCounts[2][0] = 1;
        terrainTileStarts[1][0] = &waypointScene;
        terrainTileStarts[2][0] = &waypointScene;
        unitSideTable[kWaypointLookupShape] = kWaterTargetCategory;
        render3DTiles = 1;
        mapObjTotal = 2;
        smokeSourceIdx = 0;
        const int createdIdx = findOrPlaceTarget(kWaypointLookupMapX, kWaypointLookupMapY);
        require(createdIdx == 0 &&
                    targetObjectTable[0].objectIdx ==
                        hitTileObject.id + kWaypointDynamicNameBase &&
                    smokeSourceIdx == kWaypointSmokeSourceReset,
                "findWaypointEntry creates the original dynamic waypoint in slot zero when no plane matches");
        targetObjectTable[kWaypointExistingIndex].mapX = targetObjectTable[0].mapX;
        targetObjectTable[kWaypointExistingIndex].mapY = targetObjectTable[0].mapY;
        require(findOrPlaceTarget(kWaypointLookupMapX, kWaypointLookupMapY) == kWaypointExistingIndex,
                "findWaypointEntry returns the original existing waypoint index when map coordinates match");
        std::memset(tileObjectCounts, 0, sizeof(tileObjectCounts));
        std::memset(unitSideTable, 0, sizeof(unitSideTable));
        require(findOrPlaceTarget(kWaypointLookupMapX, kWaypointLookupMapY) == -1,
                "findWaypointEntry returns the original no-waypoint sentinel when no nearest tile object exists");
    }

    // --- setupViewport clip/center/overlay math (eg3dvp) --------------------
    // gfx_setBlitOffset stores into private gfx state (not readable
    // here), so only the clip/center/overlay globals are asserted.
    struct PageDesc rect = {0, 0, 0, 0, 0, 0, 0, 10, 109, 20, 219};
    halfScaleRender = 0;
    cockpitVisible = 0;
    setupViewport(&rect);
    require(viewCenterX == 99 && viewCenterY == 49,
            "setupViewport centers non-top viewport from rectangle size");
    require(clipMaxX == 199 && clipMaxY == 99,
            "setupViewport updates clip bounds");
    require(curPaddingX == cullPaddingTableX && curPaddingY == cullPaddingTableY,
            "setupViewport starts overlay center pointers at base tables");
    rect.clipTop = 0;
    rect.clipBottom = 199;
    halfScaleRender = 1;
    cockpitVisible = 1;
    setupViewport(&rect);
    require(viewCenterY == 100, "setupViewport uses full-screen top viewport center");
    require(curPaddingX == cullPaddingTableX + 8 && curPaddingY == cullPaddingTableY + 24,
            "setupViewport applies half-scale and HUD overlay pointer offsets");

    std::cout << "geometry_behavior_tests passed\n";
    return 0;
}
