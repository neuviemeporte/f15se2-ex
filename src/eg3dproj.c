/* eg3dproj.c - drawing the terrain tiles around the camera and the objects on them */
#include "eg3dcam.h"
#include "eg3dgrid.h"
#include "eg3dmap.h"
#include "eg3dproj.h"
#include "egcode.h"
#include "egdata.h"
#include "egtypes.h"
#include "comm.h"
#include "r3d.h"

/* What drawTerrainObjects projects, in world coordinates */
struct Proj3d projectedViewpoint;

/* The object being drawn, relative to the camera */
int16 objLocalX = 0;
int16 objLocalY = 0;
int16 objLocalZ = 0;

/* The cells around the viewer in the order they are drawn, far to near, for each of the 8 directions. These are the X
   offsets, the Y offsets are those of the direction two further on. */
static const int16 dirGridOffsets[8][9] = {
    {-1, 1, 0, -1, 1, 0, -1, 1, 0},
    {2, 1, 2, 0, 2, 1, 0, 1, 0},
    {2, 2, 2, 1, 1, 1, 0, 0, 0},
    {2, 2, 1, 2, 0, 1, 1, 0, 0},
    {1, -1, 0, 1, -1, 0, 1, -1, 0},
    {-2, -1, -2, 0, -2, -1, 0, -1, 0},
    {-2, -2, -2, -1, -1, -1, 0, 0, 0},
    {-2, -2, -1, -2, 0, -1, -1, 0, 0}};
/* The same for the 15 cells of the high detail loop. See dirGridOffsetHigh(). */
static const int16 dirGridOffsetsHigh[8][15] = {
    {-2, 2, -1, 1, 0, -2, 2, -1, 1, 0, -2, 2, -1, 1, 0},
    {2, 1, 2, 0, 2, 1, -1, 2, 0, 1, -2, 2, -1, 1, 0},
    {2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0},
    {2, 2, 1, 2, 0, 1, 2, -1, 1, 0, 2, -2, 1, -1, 0},
    {2, -2, 1, -1, 0, 2, -2, 1, -1, 0, 2, -2, 1, -1, 0},
    {-2, -1, -2, 0, -2, -1, 1, -2, 0, -1, 2, -2, 1, -1, 0},
    {-2, -2, -2, -2, -2, -1, -1, -1, -1, -1, 0, 0, 0, 0, 0},
    /* The 10th value, a 0, is missing, so those after it are one place too early and the last one is filled with 0 */
    {-2, -2, -1, -2, 0, -1, -2, 1, -1, -2, 2, -1, 1, 0, 0}};

/* The cell itself, which is the last one, and its neighbours */
extern const int16 neighborX[9] = {-1, 1, 1, -1, 0, 1, 0, -1, 0};
extern const int16 neighborY[9] = {1, 1, -1, -1, 1, 0, -1, 0, 0};
/* lodEnabled: per-LOD enable flag for the secondary 3D grid, indexed by LOD
   level (0..4); every level is enabled. */
static const int16 lodEnabled[5] = {1, 1, 1, 1, 1};

/* The offset that the high detail loop uses for a cell. It walks 15 cells but reads dirGridOffsets, which has 9 for
   each direction, so the last 6 are those of the next direction. The last direction runs on into
   dirGridOffsetsHigh. */
static int dirGridOffsetHigh(int facingOctant, int ringIdx) {
    if (ringIdx >= 9) {
        facingOctant++;
        ringIdx -= 9;
    }
    return facingOctant < 8 ? dirGridOffsets[facingOctant][ringIdx] : dirGridOffsetsHigh[0][ringIdx];
}

/* Q8 sub-LOD-unit remainder scaleCoordToLod discards (signed, around its
 * round-to-nearest bias). Without it the viewer position feeding the terrain
 * transform steps in whole LOD units — 64 fine units at LOD 4 — which made
 * large far tiles (ocean shoreline, mountains) visibly judder while the
 * fine-resolution moving objects glided. */
static int lodCoordFracQ8(int level, uint32 coord) {
    switch (level) {
    case 4:
        return (int)(((coord + 0x20) & 0x3f) - 0x20) << 2;
    case 3:
        return (int)(((coord + 8) & 0xf) - 8) << 4;
    case 2:
        return (int)(((coord + 2) & 3) - 2) << 6;
    default: /* LOD 1/0 scaling is exact */
        return 0;
    }
}

/* Scale the eye's Q8 sub-fine-unit remainder (g_camEyeFrac*, the scene camera
 * drawTerrainObjects renders from) into the LOD level's unit. */
static int lodEyeFracQ8(int level, int fracQ8) {
    switch (level) {
    case 4:
        return fracQ8 >> 6;
    case 3:
        return fracQ8 >> 4;
    case 2:
        return fracQ8 >> 2;
    case 1:
        return fracQ8;
    default:
        return fracQ8 << 1;
    }
}

/* Viewer fraction for the LOD level currently being walked (renderGridTile's
 * setViewPosition clears the frac state, so it re-applies these). */
static int16 s_lodViewFracX, s_lodViewFracY, s_lodViewFracZ;

/* Bounds test mirroring lookupGridCell's own clamp (LOD 4 uses a +2 origin offset).
   Used by the detail-4 extended-radius walk so it never samples off-grid. */
static int gridTileInBounds(int lod, int col, int row) {
    if (lod == 4) {
        col += 2;
        row += 2;
    }
    return col >= 0 && row >= 0 && col < lodGridDim[lod] && row < lodGridDim[lod];
}

/* Render every scene object in one grid tile at (tileX+ofsX, tileY+ofsY).
   Mirrors the full-detail tile branch of drawTerrainObjects' main loop; used only by
   the extended-radius sampling below. Tiles whose camera-space distance would
   overflow the Q16 (int32) transform accumulators (integer part capped ±0x7fff)
   are skipped — rotation preserves length, so a length test bounds every
   component. 0x7800 leaves margin; this caps the extra reach to a distance
   sphere that auto-shrinks with altitude, so far tiles never glitch. */
static void renderGridTile(int lod, int tileX, int tileY, int ofsX, int ofsY, int fracX, int fracY) {
    int col = tileX + ofsX;
    int row = tileY + ofsY;
    int tileNum, itemIdx;
    long mag2;
    objLocalX = (int16)(fracX - (ofsX << 12) - 0x800);
    objLocalY = (int16)(fracY - (ofsY << 12) - 0x800);
    mag2 = (long)objLocalX * objLocalX + (long)objLocalY * objLocalY +
           (long)objLocalZ * objLocalZ;
    if (mag2 >= (long)0x7800 * 0x7800) {
        return;
    }
    setViewPosition(objLocalX, objLocalY, objLocalZ);
    setViewPositionFrac(s_lodViewFracX, s_lodViewFracY, s_lodViewFracZ);
    tileNum = lookupGridCell((int16)lod, (int16)col, (int16)row);
    if (tileNum == -1) {
        return;
    }
    objColorBase = (graphicsDetails == DETAIL_HIGH) ? 0 : (int16)(lod << 8);
    nextTileObj = terrainTileStarts[lod][tileNum];
    for (itemIdx = 0; itemIdx < tileObjectCounts[lod][tileNum]; itemIdx++) {
        if (nextTileObj->shape & TILESHAPE_REPLACED) {
            modelStreamPtr = world3dData + findReplacedTileObject((int16)lod, (int16)itemIdx, (int16)col, (int16)row);
            if (modelStreamPtr == (char FAR *)world3dData) {
                modelStreamPtr = world3dData + regionShapeOffsets[nextTileObj->shape & OBJECT_ID_MASK];
            }
        } else {
            modelStreamPtr = world3dData + regionShapeOffsets[nextTileObj->shape];
        }
        {
            R3DSubmit obj = {modelStreamPtr, 0, 0, 0,
                             nextTileObj->x, nextTileObj->y, nextTileObj->z};
            r3d_submit(&obj);
        }
        nextTileObj++;
        objColorBase++;
    }
}

void drawTerrainObjects(int16 heading, int16 pitch, int32 worldX, int32 worldY, int32 worldZ) {
    uint16 facingOctant;
    int ofsX, ofsY, itemIdx, fracX, ringIdx, tileX, tileY;
    uint32 scaled;
    int fracY, tileNum;

    projectedViewpoint.x = worldX;
    projectedViewpoint.y = worldY;
    projectedViewpoint.z = worldZ;
    worldX = projectedViewpoint.x;
    worldY = projectedViewpoint.y;
    worldZ = projectedViewpoint.z;
    /* The cast keeps facingOctant in 0..7 */
    facingOctant = (uint16)(-heading + 0x1000) >> 13;
    for (mapDetailLevel = (graphicsDetails != DETAIL_LOW) ? 4 : 3; mapDetailLevel >= 1; mapDetailLevel--) {
        if (lodEnabled[mapDetailLevel] != 0) {
            scaled = scaleCoordToLod(mapDetailLevel, worldX);
            tileX = scaled >> 12;
            fracX = scaled & 0xfff;
            s_lodViewFracX = (int16)(lodCoordFracQ8(mapDetailLevel, (uint32)worldX) +
                                     lodEyeFracQ8(mapDetailLevel, g_camEyeFracX));
            scaled = scaleCoordToLod(mapDetailLevel, worldY);
            tileY = scaled >> 12;
            fracY = scaled & 0xfff;
            s_lodViewFracY = (int16)(lodCoordFracQ8(mapDetailLevel, (uint32)worldY) +
                                     lodEyeFracQ8(mapDetailLevel, g_camEyeFracY));
            scaled = scaleCoordToLod(mapDetailLevel, worldZ);
            if (scaled < 0x7fff) {
                objLocalZ = (int16)((scaled < 2UL) ? 2UL : scaled);
                s_lodViewFracZ = (scaled < 2UL)
                                     ? 0
                                     : (int16)(lodCoordFracQ8(mapDetailLevel, (uint32)worldZ) +
                                               lodEyeFracQ8(mapDetailLevel, g_camEyeFracZ));
                for (ringIdx = 0;; ringIdx++) {
                    if (graphicsDetails >= 4) break; /* detail 4: the dense walk below replaces this sparse pattern */
                    if (mapDetailLevel == 4 && graphicsDetails >= DETAIL_HIGH) {
                        if (ringIdx == 15) {
                            break;
                        }
                        ofsX = dirGridOffsetHigh(facingOctant, ringIdx);
                        ofsY = dirGridOffsetHigh((facingOctant + 2) & 7, ringIdx);
                        objLocalX = (int16)(fracX - (ofsX << 12) - 0x800);
                        objLocalY = (int16)(fracY - (ofsY << 12) - 0x800);
                        objSizeClass = 7;
                        if (transformAndCullObjectFar(-objLocalX, -objLocalY, -objLocalZ) != 0) {
                            goto next_iter;
                        }
                    } else {
                        if (ringIdx == 9) {
                            break;
                        }
                        if (mapDetailLevel != 4) {
                            if (graphicsDetails < DETAIL_HIGH) {
                                if (ringIdx < 4) {
                                    goto next_iter;
                                }
                            }
                        }
                        if (pitch < (int16)0xd555) {
                            ofsX = neighborX[ringIdx];
                            ofsY = neighborY[ringIdx];
                        } else {
                            ofsX = dirGridOffsets[facingOctant][ringIdx];
                            ofsY = dirGridOffsets[(facingOctant + 2) & 7][ringIdx];
                        }
                        objLocalX = (int16)(fracX - (ofsX << 12) - 0x800);
                        objLocalY = (int16)(fracY - (ofsY << 12) - 0x800);
                    }
                    setViewPosition(objLocalX, objLocalY, objLocalZ);
                    setViewPositionFrac(s_lodViewFracX, s_lodViewFracY, s_lodViewFracZ);
                    tileNum = lookupGridCell(mapDetailLevel, (int16)(tileX + ofsX), (int16)(tileY + ofsY));
                    if (tileNum != -1) {
                        if (ringIdx >= 4 || graphicsDetails >= DETAIL_HIGH) {
                            objColorBase = (graphicsDetails == DETAIL_HIGH) ? 0 : (int16)(mapDetailLevel << 8);
                            nextTileObj = terrainTileStarts[mapDetailLevel][tileNum];
                            for (itemIdx = 0; itemIdx < tileObjectCounts[mapDetailLevel][tileNum]; itemIdx++) {
                                if (nextTileObj->shape & TILESHAPE_REPLACED) {
                                    modelStreamPtr = world3dData + findReplacedTileObject(mapDetailLevel, (int16)itemIdx, (int16)(tileX + ofsX), (int16)(tileY + ofsY));
                                    if (modelStreamPtr == (char FAR *)world3dData) {
                                        modelStreamPtr = world3dData + regionShapeOffsets[nextTileObj->shape & OBJECT_ID_MASK];
                                    }
                                } else {
                                    modelStreamPtr = world3dData + regionShapeOffsets[nextTileObj->shape];
                                }
                                {
                                    R3DSubmit obj = {modelStreamPtr, 0, 0, 0,
                                                     nextTileObj->x, nextTileObj->y, nextTileObj->z};
                                    r3d_submit(&obj);
                                }
                                nextTileObj++;
                                objColorBase++;
                            }
                        } else {
                            if (mapDetailLevel == 4 && tileObjectCounts[mapDetailLevel][tileNum] != 0) {
                                nextTileObj = terrainTileStarts[mapDetailLevel][tileNum];
                                modelStreamPtr = world3dData + regionShapeOffsets[nextTileObj->shape];
                                objColorBase = 0x400;
                                {
                                    R3DSubmit obj = {modelStreamPtr, 0, 0, 0,
                                                     nextTileObj->x, nextTileObj->y, nextTileObj->z};
                                    r3d_submit(&obj);
                                }
                            }
                        }
                    }
                next_iter:;
                }
                /* Detail level 4: replace the sparse directional ±2 walk above with a
                   dense omnidirectional square out to a fixed radius. This both
                   extends draw distance and fills the directional gaps the sparse
                   pattern leaves around the original range (which otherwise show as
                   objects vanishing then reappearing through their LODs as you
                   approach). Off-grid and Q16-unsafe tiles are skipped in
                   renderGridTile; far tiles still cull inside drawOrQueueObject. */
                if (graphicsDetails >= 4) {
                    const int radius = 7;
                    int gx, gy;
                    for (gy = -radius; gy <= radius; gy++) {
                        for (gx = -radius; gx <= radius; gx++) {
                            if (gridTileInBounds(mapDetailLevel, tileX + gx, tileY + gy)) {
                                renderGridTile(mapDetailLevel, tileX, tileY, gx, gy, fracX, fracY);
                            }
                        }
                    }
                }
            }
        }
    }
}

uint32 scaleCoordToLod(int16 level, uint32 coord) {
    switch (level) {
    case 4:
        return (coord + 0x20) >> 6;
    case 3:
        return (coord + 8) >> 4;
    case 2:
        return (coord + 2) >> 2;
    case 1:
        return coord;
    default: // case 0
        return coord << 1;
    }
}
