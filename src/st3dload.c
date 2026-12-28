/* st3dload.c - loading the terrain tiles and map grids of a theater */
#include "stdata.h"
#include "st3dload.h"
#include "sttypes.h"
#include "shared/common.h"

#include <string.h>

/* The objects of the map tiles */
struct TileSceneObject stTerrainObjBuf[MAX_TILE_DATA_START / sizeof(struct TileSceneObject) + 1];
#define TILE_OBJECT_AT(byteOffset) ((struct TileSceneObject *)((uint8 *)stTerrainObjBuf + (byteOffset)))

/* Private helpers for this translation unit. */
const char *stLoad3DT(char *filename);
const char *stLoad3DG();
void replaceExtension(char *dest, const char *extension);

int16 stTileFileSignature = SIGNATURE_3DT;
/* How many tiles there are at each scale, and how many objects each object has */
uint16 stTileCounts[5] = {32, 32, 32, 32, 32};
uint16 stTileObjectCounts[5][32] = {{0}};
int16 stGridFileSignature = SIGNATURE_3DG;

const char *stLoad3DAll(void) {
    const char *error = stLoad3DG();
    if (error == NULL) error = stLoad3DT(regionFileName);
    return error;
}

static const char *parseFailed(const char *error) {
    closeFile(diskFilePtr);
    return error;
}

const char *stLoad3DT(char *filename) {
    static const char truncated[] = "Tile file is too short.";
    int16 tileIdx, level, dataPos, tile;
    uint16 tileNum;
    struct TileSceneObject *object;
    replaceExtension(filename, ".3dT");
    if ((diskFilePtr = openFile(filename, 0)) == 0) return "Open Error on *.3DT";
    if (fileRead(&stTileFileSignature, 2, 1, diskFilePtr) != 1) return parseFailed(truncated);
    if (stTileFileSignature != SIGNATURE_3DT) return parseFailed("Bad Tile file format.");
    memset(stTileObjectCounts, 0, sizeof(stTileObjectCounts)); /* a object that is not in the file is empty */
    if (fileRead(stTileCounts, 2, 5, diskFilePtr) != 5) return parseFailed(truncated);
    for (level = 0; level < 5; level++) {
        if (stTileCounts[level] > MAX_TILES) return parseFailed("Too many tiles.");
        if (fileRead(stTileObjectCounts[level], 2, stTileCounts[level], diskFilePtr) != stTileCounts[level]) {
            return parseFailed(truncated);
        }
    }
    dataPos = 0;
    for (level = 0; level < 5; level++) {
        for (tile = 0; tile < stTileCounts[level]; tile++) {
            terrainTileStarts[level][tile] = TILE_OBJECT_AT(dataPos);
            for (tileNum = 0; tileNum < stTileObjectCounts[level][tile]; tileNum++) {
                if (dataPos > MAX_TILE_DATA_START) return parseFailed("Too much tile data");
                object = TILE_OBJECT_AT(dataPos);
                if (fileRead(&object->x, 2, 1, diskFilePtr) != 1 ||
                    fileRead(&object->y, 2, 1, diskFilePtr) != 1 ||
                    fileRead(&object->z, 2, 1, diskFilePtr) != 1 ||
                    fileRead(&tileIdx, 2, 1, diskFilePtr) != 1) return parseFailed(truncated);
                if (tileIdx < 0 || tileIdx >= MAX_REGION_SHAPES) return parseFailed("Bad shape in tile file.");
                object->shape = (uint8)tileIdx;
                dataPos += (int16)sizeof(struct TileSceneObject);
            }
        }
    }
    closeFile(diskFilePtr);
    return NULL;
}

const char *stLoad3DG() {
    replaceExtension(regionFileName, ".3dG");
    if ((diskFilePtr = openFile(regionFileName, 0)) == 0) return "Open Error on *.3DG";
    if (fileRead(&stGridFileSignature, 2, 1, diskFilePtr) != 1) return parseFailed("Grid file is too short.");
    if (stGridFileSignature != SIGNATURE_3DG) return parseFailed("Bad Grid file format.");
    if (fileRead(stGridResWorld, 1, 16, diskFilePtr) != 16 ||
        fileRead(gridRes3, 1, 0x100, diskFilePtr) != 0x100 ||
        fileRead(gridRes2, 1, 0x200, diskFilePtr) != 0x200 ||
        fileRead(gridRes1, 1, 0x200, diskFilePtr) != 0x200 ||
        fileRead(gridRes0, 1, 0x200, diskFilePtr) != 0x200) return parseFailed("Grid file is too short.");
    closeFile(diskFilePtr);
    for (int i = 0; i < 0x200; i++) {
        if ((i < 0x100 && gridRes3[i] >= MAX_TILES) || gridRes2[i] >= MAX_TILES ||
            gridRes1[i] >= MAX_TILES || gridRes0[i] >= MAX_TILES) return "Bad tile number in grid file.";
    }
    return NULL;
}
