/* Terrain parsing */
// offsets based on F-15 SE2 v451.03 start.exe (unpacked) MD5: cf6e997ed4582cf82db6ec37d2b1a6fd
#include "struct.h"
#include "stdata.h"
#include "stterr.h"
#include "pointers.h"
#include "comm.h"
#include "log.h"
#include "const.h"

#include <memory.h>
#include <dos.h>
#include <string.h>
#include <stdio.h>

/* Private helpers for this translation unit. */
uint32 scaleCoordByLevel(int16, uint32);
int16 lookupGridCell(int16, int16, int16);

/* The cell itself and its neighbours */
extern const int16 dirDeltaX[] = {-1, 1, 1, -1, 0, 1, 0, -1, 0};
extern const int16 dirDeltaY[] = {1, 1, -1, -1, 1, 0, -1, 0, 0, -8192, -4096};
extern const int16 gridLevelSize[] = {0, 0x1000, 0x2000, 0x400, 0x100, 0x40, 0x10, 4};

struct NearestTerrain *findNearestTerrain(int32 worldX, int32 worldY) {
    int16 offsetY, dist, stepX, stepY, level, cellX, i, cellY, objNum, distY, terrainX, tileNum;
    uint32 fx;
    int16 offsetX, distX, terrainY;
    foundTile.dist = 0x7fff;
    for (level = 1; level <= 2; level++) {
        for (i = 0; i < 9; i++) {
            fx = scaleCoordByLevel(level, worldX);
            terrainX = fx >> 0xc;
            cellX = (int16)fx & 0xfff;
            fx = scaleCoordByLevel(level, worldY);
            terrainY = fx >> 0xc;
            cellY = (int16)fx & 0xfff;
            stepX = dirDeltaX[i];
            stepY = dirDeltaY[i];
            offsetX = gridLevelSize[stepX] - cellX + 0x800;
            offsetY = gridLevelSize[stepY] - cellY + 0x800;
            terrainY += stepY;
            tileNum = lookupGridCell(level, terrainX += stepX, terrainY);
            if (tileNum != -1) {
                nextTileObj = terrainTileStarts[level].entries[tileNum];
                for (objNum = 0; terrainTileCounts[level].entries[tileNum] > objNum; objNum++) {
                    if (objKinds[nextTileObj->idx] != 0) {
                        distX = nextTileObj->buf3 + offsetX;
                        distY = nextTileObj->buf4 + offsetY;
                        dist = abs(distX) + abs(distY);
                        if (level == 1) {
                            dist >>= 2;
                        } else {
                            distX <<= 2;
                            distY <<= 2;
                        }
                        if (dist < foundTile.dist) {
                            foundTile.level = (int8)level;
                            foundTile.cellIdx = (int8)objNum;
                            foundTile.gridX = (int8)terrainX;
                            foundTile.gridY = (int8)terrainY;
                            foundTile.tilePtr = nextTileObj;
                            foundTile.objectType = foundTile.tilePtr->idx;
                            foundTile.dist = dist;
                            foundTile.worldX = distX + worldX;
                            foundTile.worldY = distY + worldY;
                        }
                    }
                    nextTileObj++;
                }
            }
        }
    }
    if (foundTile.dist != 0x7fff) {
        return &foundTile;
    } else
        return NULL;
}

uint32 scaleCoordByLevel(int16 level, uint32 coord) {
    switch (level) {
    case 4:
        return coord >> 6;
    case 3:
        return coord >> 4;
    case 2:
        return coord >> 2;
    case 1:
        return coord;
    case 0:
        return coord << 1;
    }
}

int16 lookupGridCell(int16 level, int16 col, int16 row) {
    if (col < 0 || row < 0 || col >= gridLevelSize[level + 3] || row >= gridLevelSize[level + 3])
        return -1;
    switch (level) {
    case 4:
        return gridResWorld[col + (row << 2)];
    case 3:
        return gridRes3[col + (row << 4)];
    case 2:
        return gridRes2[(col & 3) + (((row & 3) << 2) + (lookupGridCell(3, col >> 2, row >> 2) << 4))];
    case 1:
        return gridRes1[(col & 3) + (((row & 3) << 2) + (lookupGridCell(2, col >> 2, row >> 2) << 4))];
    case 0:
        return gridRes0[(col & 3) + (((row & 3) << 2) + (lookupGridCell(1, col >> 2, row >> 2) << 4))];
    }
}
