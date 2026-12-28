/* eg3dmap.c - map objects (finding, replacing and hitting them), the terrain of the map displays, and drawing a 3D scene */
#include "eg3dcam.h"
#include "eg3dgrid.h"
#include "eg3dmap.h"
#include "eg3dproj.h"
#include "eg3dvp.h"
#include "egcode.h"
#include "egdata.h"
#include "egskygnd.h"
#include "egtypes.h"
#include "log.h"
#include "gfx_impl.h"
#include "const.h"
#include "comm.h"

#include <stdlib.h>
#include <string.h>

int16 tacmapZoomShiftBits;
int16 addedTileIdx = 0;
int16 tileSize = 0;
int16 tilesPerSide = 0;
int16 mapPixelX = 0;
int16 mapPixelY = 0;
int16 lodBit = 0;
int16 passNo = 0;
/* mapTileLodTable: LOD level selected per object pass, indexed by passNo (0..4) in
   the tile-object draw loop; feeds mapDetailLevel / lookupGridCell. */
extern const int16 mapTileLodTable[5] = {3, 4, 2, 3, 4};

/* Private helpers for this translation unit. */
void drawMapTiles(int16 originX, int16 originY, int16 zoomShift);
void computeTileBounds(int16 *, int16 *, int16 *, int16 *);
void screenToTileIndex(int16, int16, int16 *, int16 *);
void drawMapTileObject(char FAR *, int16, int16);
void drawModelPoint(int16 x, int16 y);
void findPlanesFacingUp();
void projectModelVertices(int16 screenX, int16 screenY);
int16 aspectScaleY(int16 screenY);

struct TileObject *findNearestTileObject(uint32 worldX, uint32 worldY) {
    int16 offsetX, tileNum;
    uint32 scaledPos;
    int16 gridRow, relY, tileCol, relX, curShape, entryIdx, ringIdx, fracY, lodIdx, fracX, gridDy, tileDist, gridDx, offsetY;

    hitTileObject.dist = 0x7fff;
    for (lodIdx = 1; lodIdx <= 2; lodIdx++) {
        for (ringIdx = 0; ringIdx < 9; ringIdx++) {
            scaledPos = scaleCoordToLod(lodIdx, worldX);
            tileCol = (int16)(scaledPos >> 12);
            fracX = scaledPos & 0xfff;
            scaledPos = scaleCoordToLod(lodIdx, worldY);
            gridRow = (int16)(scaledPos >> 12);
            fracY = scaledPos & 0xfff;
            gridDx = neighborX[ringIdx];
            gridDy = neighborY[ringIdx];
            offsetX = (int16)(gridDx * 0x1000 - fracX + 0x800);
            offsetY = (int16)(gridDy * 0x1000 - fracY + 0x800);
            tileNum = lookupGridCell(lodIdx, tileCol += gridDx, gridRow += gridDy);
            if (tileNum != -1) {
                nextTileObj = terrainTileStarts[lodIdx][tileNum];
                for (entryIdx = 0; entryIdx < tileObjectCounts[lodIdx][tileNum]; entryIdx++) {
                    if (unitSideTable[nextTileObj->shape & OBJECT_ID_MASK] != 0) {
                        relX = offsetX + nextTileObj->x;
                        relY = nextTileObj->y + offsetY;
                        tileDist = (int16)(abs(relX) + abs(relY));
                        if (lodIdx == 1) {
                            tileDist >>= 2;
                        } else {
                            relX = (int16)(relX << 2);
                            relY = (int16)(relY << 2);
                        }
                        curShape = nextTileObj->shape;
                        if ((nextTileObj->shape & TILESHAPE_REPLACED) != 0 &&
                            findReplacedTileObject(lodIdx, entryIdx, tileCol, gridRow) != 0) {
                            curShape = addedTileList[addedTileIdx].shape;
                        }
                        /* TILESHAPE_REPLACED is set for the tile type, so it is also seen in other cells that use the
                         * same tile. Nothing is found for those, and the bit isn't part of the index. */
                        curShape &= OBJECT_ID_MASK;
                        if (tileDist < hitTileObject.dist) {
                            modelStreamPtr = world3dData + regionShapeOffsets[curShape];
                            if (rdI16(modelStreamPtr) != 0 ||
                                *(modelStreamPtr + 2) != 0 ||
                                render3DTiles != 0) {
                                hitTileObject.lod = (uint8)lodIdx;
                                hitTileObject.subIndex = (uint8)entryIdx;
                                hitTileObject.tileX = (uint8)tileCol;
                                hitTileObject.tileY = (uint8)gridRow;
                                hitTileObject.entry = nextTileObj;
                                hitTileObject.id = curShape;
                                hitTileObject.dist = tileDist;
                                hitTileObject.x = worldX + (int32)relX;
                                hitTileObject.y = worldY + (int32)relY;
                            }
                        }
                    }
                    nextTileObj++;
                }
            }
        }
    }
    if (hitTileObject.dist != 0x7fff) {
        return &hitTileObject;
    }
    return 0;
}

void replaceTileObject(struct TileObject *rec, int16 value, char tag) {
    /* The original has no limit here and overruns the table. */
    if (tileItemsUsed >= DYN_TILE_ENTRY_MAX) {
        LogWarn(("replaceTileObject: override table full, tile object %d keeps its shape", rec->id));
        return;
    }
    rec->shapeOff = value;
    rec->flag = tag;
    memcpy(&addedTileList[tileItemsUsed++], &rec->lod, 8);
    rec->entry->shape |= TILESHAPE_REPLACED;
}

int16 findReplacedTileObject(int16 lod, int16 subIndex, int16 tileX, int16 tileY) {
    for (addedTileIdx = tileItemsUsed - 1; addedTileIdx >= 0; addedTileIdx--) {
        if (addedTileList[addedTileIdx].lod == lod &&
            addedTileList[addedTileIdx].subIndex == subIndex &&
            addedTileList[addedTileIdx].tileX == tileX &&
            addedTileList[addedTileIdx].tileY == tileY) {
            return addedTileList[addedTileIdx].value;
        }
    }
    return 0;
}

void testInsideNearestObject(uint32 worldX, uint32 worldY, uint32 worldZ) {
    int16 lodIdx, fracX, yOff, fracY, relX, objNum, relY, nearTileX, nearTileY, tileNum, offsetX;
    uint32 scaledPos;

    insideObjectCount = 0;
    hitTileObject.dist = 0x7fff;
    lodIdx = 4;
    scaledPos = scaleCoordToLod(lodIdx, worldX);
    nearTileX = (int16)(scaledPos >> 12);
    fracX = scaledPos & 0xfff;
    scaledPos = scaleCoordToLod(lodIdx, worldY);
    nearTileY = (int16)(scaledPos >> 12);
    fracY = scaledPos & 0xfff;
    viewPosZ = (int16)scaleCoordToLod(lodIdx, worldZ);
    offsetX = 0x800 - fracX;
    yOff = 0x800 - fracY;
    viewPosX = fracX - 0x800;
    viewPosY = fracY - 0x800;
    tileNum = lookupGridCell(lodIdx, nearTileX, nearTileY);
    if (tileNum != -1) {
        nextTileObj = terrainTileStarts[lodIdx][tileNum];
        /* This counts from 1 but starts at the first object, so the last one is never tested. The first is the ground,
         * but in most tiles with mountains the last is one of them, and can be flown through. */
        for (objNum = 1; objNum < tileObjectCounts[lodIdx][tileNum]; objNum++) {
            relX = nextTileObj->x + offsetX;
            relY = nextTileObj->y + yOff;
            objDistance = (int16)(abs(relX) + abs(relY));
            if (hitTileObject.dist > objDistance) {
                hitTileObject.entry = nextTileObj;
                hitTileObject.dist = objDistance;
            }
            nextTileObj++;
        }
    }
    if (hitTileObject.dist != 0x7fff) {
        nextTileObj = hitTileObject.entry;
        modelStreamPtr = world3dData + regionShapeOffsets[hitTileObject.entry->shape & OBJECT_ID_MASK];
        objRelX = nextTileObj->x - viewPosX;
        objRelY = nextTileObj->y - viewPosY;
        objTransform[0] = nextTileObj->z - viewPosZ;
        modelStreamPtr++;
        objSizeClass = 0;
        objDistance = 0;
        advanceModelPointerLod();
        if (*modelStreamPtr & MODELF_RAISED) {
            objHasRotation = 0;
            findVisiblePlanesFar();
        }
    }
}

void renderMapTerrain(const struct PageDesc *viewParams, int16 mapX, int16 mapY, int16 zoomShift) {
    objShade = 0;
    beginScene(viewParams, 0, 0, 0, 0, 0, 0, 0);
    gfx_setBlitOffset(gfx_calcRowAddr(viewParams->clipLeft, viewParams->clipTop));
    drawMapTiles(mapX, mapY, zoomShift);
    drawQueuedObjects();
}

void drawMapTiles(int16 originX, int16 originY, int16 zoomShift) {
    int16 dotY, endY, minTileX, objNum, minTileY, tileNum, gridRow, col, dotX, endX;

    mapPixelX = (int16)(originX >> zoomShift);
    mapPixelY = (int16)(originY >> zoomShift);
    for (passNo = 4; passNo >= 0; passNo--) {
        mapDetailLevel = mapTileLodTable[passNo];
        lodBit = (passNo <= 1) ? MODELF_RAISED : 0;
        tacmapZoomShiftBits = (int16)(zoomShift - mapDetailLevel * 2 + 8);
        tileSize = 0x1000 >> tacmapZoomShiftBits;
        if (tileSize > 16) {
            tilesPerSide = 4 << (8 - mapTileLodTable[passNo] * 2);
            computeTileBounds(&minTileX, &endX, &minTileY, &endY);
            for (gridRow = minTileY; gridRow <= endY; gridRow++) {
                for (col = minTileX; col <= endX; col++) {
                    dotX = (int16)(col * tileSize - mapPixelX + (tileSize >> 1));
                    dotY = (int16)(gridRow * tileSize - mapPixelY + (tileSize >> 1));
                    tileNum = lookupGridCell(mapDetailLevel, col, gridRow);
                    if (tileNum != -1) {
                        nextTileObj = terrainTileStarts[mapDetailLevel][tileNum];
                        for (objNum = 0; objNum < tileObjectCounts[mapDetailLevel][tileNum]; objNum++) {
                            if (nextTileObj->z == 0) {
                                modelStreamPtr = world3dData + regionShapeOffsets[nextTileObj->shape & OBJECT_ID_MASK];
                                drawMapTileObject(modelStreamPtr,
                                                  (int16)((nextTileObj->x >> tacmapZoomShiftBits) + dotX),
                                                  (int16)((nextTileObj->y >> tacmapZoomShiftBits) + dotY));
                            }
                            nextTileObj++;
                        }
                    }
                }
            }
        }
    }
}

void computeTileBounds(int16 *minTileX, int16 *maxTileX, int16 *minTileY, int16 *maxTileY) {
    screenToTileIndex(0, 0, minTileX, minTileY);
    if (*minTileX < 0) {
        *minTileX = 0;
    }
    if (*minTileY < 0) {
        *minTileY = 0;
    }
    screenToTileIndex(clipMaxX, clipMaxY, maxTileX, maxTileY);
    if (*maxTileX >= tilesPerSide) {
        *maxTileX = tilesPerSide - 1;
    }
    if (*maxTileY >= tilesPerSide) {
        *maxTileY = tilesPerSide - 1;
    }
}

void screenToTileIndex(int16 screenX, int16 screenY, int16 *outCol, int16 *outRow) {
    *outCol = (int16)((screenX - viewCenterX + mapPixelX) / tileSize);
    *outRow = (int16)(((screenY - viewCenterY) * 4 / 3 + mapPixelY) / tileSize);
}

void drawMapTileObject(char FAR *modelData, int16 screenX, int16 screenY) {
    modelStreamPtr = modelData;
    modelStreamPtr++;
    objDistance = 0;
    advanceModelPointerLod();
    if ((*modelStreamPtr & 0x60) == 0x60) modelStreamPtr++; /* spin marker */
    if (mapDetailLevel >= 3) {
        if ((*modelStreamPtr & MODELF_RAISED) != lodBit)
            return;
    }
    switch ((uint8)*modelStreamPtr & MODELTYPE_MASK) {
    case MODELTYPE_POINT_CLOUD:
        return;
    case MODELTYPE_POINT:
        drawModelPoint(screenX, screenY);
        return;
    }
    findPlanesFacingUp();
    projectModelVertices(screenX, screenY);
    projectModelEdgesFar();
    drawModelDisplayList();
}

void drawModelPoint(int16 x, int16 y) {
    lineX2 = lineX1 = x + viewCenterX;
    lineY2 = lineY1 = (int16)(-y + viewCenterY);
    ++modelStreamPtr;
    gfx_setColor((uint8)*modelStreamPtr++);
    drawClipLineGlobal();
}

void findPlanesFacingUp() {
    int16 edgeIdx;
    int32 vertexMask;

    vertexMask = 1L;
    modelPlaneCount = (uint8)*modelStreamPtr++ & 0x1f;
    visiblePlanesLo = -1;
    visiblePlanesHi = -1;
    modelWidePlaneMasks = (modelPlaneCount > 16) ? 1 : 0;
    for (edgeIdx = 0; edgeIdx < modelPlaneCount; edgeIdx++) {
        modelStreamPtr += 4;
        if (rdI16(modelStreamPtr) < 0) {
            visiblePlanesLo ^= (int16)vertexMask;
            visiblePlanesHi ^= (int16)(vertexMask >> 16);
        }
        modelStreamPtr += 4; /* the word read above and the one after it */
        vertexMask <<= 1;
    }
}

void projectModelVertices(int16 screenX, int16 screenY) {
    int16 vtxIdx, packed, vertexData, screenVtxX, screenVtxY;

    packed = (uint8)*modelStreamPtr & MODELF_SHARED_VERTICES;
    modelVtxCount = (uint8)*modelStreamPtr++ & 0x7F;
    for (vtxIdx = 0; vtxIdx < modelVtxCount; vtxIdx++) {
        modelStreamPtr += modelWidePlaneMasks * 2 + 2;
        if (packed != 0) {
            vertexData = (uint8)*modelStreamPtr++;
            screenVtxX = (int16)((pointVertPoolOfX[objectPointXSlots[vertexData]] >> tacmapZoomShiftBits) + screenX);
            screenVtxY = (int16)((pointVertPoolOfY[objectPointYSlots[vertexData]] >> tacmapZoomShiftBits) + screenY);
        } else {
            screenVtxX = (int16)((rdI16(modelStreamPtr) >> tacmapZoomShiftBits) + screenX);
            modelStreamPtr += 2;
            screenVtxY = (int16)((rdI16(modelStreamPtr) >> tacmapZoomShiftBits) + screenY);
            modelStreamPtr += 4; /* the Y word and the one after it */
        }
        vtxScratch.vproj.in[vtxIdx].num = 1;
        vtxScratch.vproj.in[vtxIdx].div = 1;
        vtxScratch.vproj.x.v[vtxIdx] = screenVtxX + viewCenterX;
        vtxScratch.vproj.y.v[vtxIdx] = -aspectScaleY(screenVtxY) + viewCenterY;
    }
}

int16 aspectScaleY(int16 screenY) {
    return screenY - (screenY >> 2);
}

void beginScene(const struct PageDesc *viewParams, int16 heading, int16 pitch, int16 bank, int16 posX, int16 posY, int16 posZ, int16 renderScene) {
    setupViewport(viewParams);
    setViewRotation(heading, pitch, bank);
    setViewPosition(posX, posY, posZ);
    if (renderScene != 0) {
        insideObjectCount = 0;
        if (graphicsDetails == DETAIL_LOW) {
            skipSharedVertices = 1;
        }
        if (skipSharedVertices == 0) {
            rotateSharedVerticesFar();
        }
        drawHorizonGradient(viewParams->color);
    }
    sortedObjCount = 0;
    /* Scaled by sim steps this frame so the spin advances at the sim rate, not
     * the (now higher) render rate; 0 on pure interpolation frames. */
    spinAngle = (int16)(spinAngle - (g_simStepsThisFrame * (0x3000 / framesPerSecond)));
}

void drawQueuedObjects(void) {
    renderSortedListFar();
    gfx_setBlitOffset2();
    skipSharedVertices = 0;
}
