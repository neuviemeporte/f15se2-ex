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

struct NearestTerrain *findNearestTerrain(int32 worldX, int32 worldY) {
    int16 offsetY, dist, stepX, stepY, level, cellX, i, cellY, objNum, distY, terrainX, tileNum;
    uint32 fx;
    int16 offsetX, distX, terrainY;
    nearestTerrain.dist = 0x7fff;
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
                tileDataPtr = terrainTilePtrs[level].entries[tileNum];
                for (objNum = 0; terrainTileCounts[level].entries[tileNum] > objNum; objNum++) {
                    if (objectTypeTable[tileDataPtr->idx] != 0) {
                        distX = tileDataPtr->buf3 + offsetX;
                        distY = tileDataPtr->buf4 + offsetY;
                        dist = abs(distX) + abs(distY);
                        if (level == 1) {
                            dist >>= 2;
                        } else {
                            distX <<= 2;
                            distY <<= 2;
                        }
                        if (dist < nearestTerrain.dist) {
                            nearestTerrain.level = (int8)level;
                            nearestTerrain.cellIdx = (int8)objNum;
                            nearestTerrain.gridX = (int8)terrainX;
                            nearestTerrain.gridY = (int8)terrainY;
                            nearestTerrain.tilePtr = tileDataPtr;
                            nearestTerrain.objectType = nearestTerrain.tilePtr->idx;
                            nearestTerrain.dist = dist;
                            nearestTerrain.worldX = distX + worldX;
                            nearestTerrain.worldY = distY + worldY;
                        }
                    }
                    tileDataPtr++;
                }
            }
        }
    }
    if (nearestTerrain.dist != 0x7fff) {
        return &nearestTerrain;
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
        return gridBuf1[col + (row << 2)];
    case 3:
        return gridBuf2[col + (row << 4)];
    case 2:
        return gridBuf3[(col & 3) + (((row & 3) << 2) + (lookupGridCell(3, col >> 2, row >> 2) << 4))];
    case 1:
        return gridBuf4[(col & 3) + (((row & 3) << 2) + (lookupGridCell(2, col >> 2, row >> 2) << 4))];
    case 0:
        return gridBuf5[(col & 3) + (((row & 3) << 2) + (lookupGridCell(1, col >> 2, row >> 2) << 4))];
    }
}
