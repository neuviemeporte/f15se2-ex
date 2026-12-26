/* Grid/terrain parsing entry point */
#include "stcode.h"
#include "stdata.h"
#include "stparse.h"
#include "shared/common.h"
#include "log.h"
#include "slot.h"

#include <stdio.h>
#include <dos.h>
#include <string.h>

/* Private helpers for this translation unit. */
const char *parseTerrain(char *dest);
const char *parseGrid();
void replaceExtension(char *dest, const char *source);

const char *parseGridTerrain(void) {
    const char *error = parseGrid();
    if (error == NULL) error = parseTerrain(regnPlhPtr);
    terrainDirtyFlag = 0;
    return error;
}

static const char *parseFailed(const char *error) {
    fileClose(fileHandle);
    return error;
}

const char *parseTerrain(char *filename) {
    static const char truncated[] = "Tile file is too short.";
    int16 tileIdx, level, tileOffset, entry;
    uint16 tileNum;
    struct TerrainTile *tile;
    replaceExtension(filename, ".3dT");
    if ((fileHandle = openFile(filename, 0)) == 0) return "Open Error on *.3DT";
    if (fileRead(&terrainSignature, 2, 1, fileHandle) != 1) return parseFailed(truncated);
    if (terrainSignature != TERRAIN_MAGIC) return parseFailed("Bad Tile file format.");
    memset(terrainTileCounts, 0, 5 * sizeof(terrainTileCounts[0])); /* a tile that is not in the file is empty */
    if (fileRead(terrainBuf1, 2, 5, fileHandle) != 5) return parseFailed(truncated);
    for (level = 0; level < 5; level++) {
        if (terrainBuf1[level] > MAX_TILES) return parseFailed("Too many tiles.");
        if (fileRead(&terrainTileCounts[level], 2, terrainBuf1[level], fileHandle) != terrainBuf1[level]) {
            return parseFailed(truncated);
        }
    }
    tileOffset = 0;
    for (level = 0; level < 5; level = level + 1) {
        for (entry = 0; terrainBuf1[level] > entry; entry++) {
            terrainTilePtrs[level].entries[entry] = (struct TerrainTile *)((uint8 *)terrainTileBlock + tileOffset);
            for (tileNum = 0; tileNum < terrainTileCounts[level].entries[entry]; tileNum++) {
                if (tileOffset > 3500) return parseFailed("Too much tile data");
                tile = (struct TerrainTile *)((uint8 *)terrainTileBlock + tileOffset);
                if (fileRead(&tile->buf3, 2, 1, fileHandle) != 1 ||
                    fileRead(&tile->buf4, 2, 1, fileHandle) != 1 ||
                    fileRead(&tile->buf5, 2, 1, fileHandle) != 1 ||
                    fileRead(&tileIdx, 2, 1, fileHandle) != 1) return parseFailed(truncated);
                if (tileIdx < 0 || tileIdx >= MAX_REGION_SHAPES) return parseFailed("Bad shape in tile file.");
                tile->idx = (uint8)tileIdx;
                tileOffset += (int16)sizeof(struct TerrainTile);
            }
        }
    }
    fileClose(fileHandle);
    return NULL;
}

/* ---- merged from stgrid.c ---- */
const char *parseGrid() {
    replaceExtension(regnPlhPtr, ".3dG");
    if ((fileHandle = openFile(regnPlhPtr, 0)) == 0) return "Open Error on *.3DG";
    if (fileRead(&gridSignature, 2, 1, fileHandle) != 1) return parseFailed("Grid file is too short.");
    if (gridSignature != GRID_MAGIC) return parseFailed("Bad Grid file format.");
    if (fileRead(gridBuf1, 1, 16, fileHandle) != 16 ||
        fileRead(gridBuf2, 1, 0x100, fileHandle) != 0x100 ||
        fileRead(gridBuf3, 1, 0x200, fileHandle) != 0x200 ||
        fileRead(gridBuf4, 1, 0x200, fileHandle) != 0x200 ||
        fileRead(gridBuf5, 1, 0x200, fileHandle) != 0x200) return parseFailed("Grid file is too short.");
    fileClose(fileHandle);
    for (int i = 0; i < 0x200; i++) {
        if ((i < 0x100 && gridBuf2[i] >= MAX_TILES) || gridBuf3[i] >= MAX_TILES ||
            gridBuf4[i] >= MAX_TILES || gridBuf5[i] >= MAX_TILES) return "Bad tile number in grid file.";
    }
    return NULL;
}

void replaceExtension(char *path, const char *source) {
    int8 ch;
    for (; (ch = *path) != '.';) {
        if (ch == 0) break;
        path++;
    }
    mystrcpy(path, source);
}
