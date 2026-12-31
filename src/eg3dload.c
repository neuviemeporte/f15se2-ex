/* eg3dload.c - loading the 3D models, terrain tiles and map grids of a theater */
#include "eg3dload.h"
#include "egcode.h"
#include "egdata.h"
#include "egdraw.h"
#include "egtacmap.h"
#include "egtypes.h"
#include "log.h"
#include "gfx_impl.h"
#include "slot.h"
#include "const.h"
#include "comm.h"
#include "r3dmesh.h"

#include <SDL3/SDL_stdinc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The objects of the map tiles */
uint8 terrainObjBuf[MAX_TILE_DATA];
#define TILE_OBJECT_AT(byteOffset) ((struct TileSceneObject *)(terrainObjBuf + (byteOffset)))
int16 modelsSignatureFound;
/* How many offsets photoPartOffsets got from the last photo file */
size_t photoEntries;

size_t regionShapeCount = 1;

/* 3D-loader buffers/sizes. regionShapeOffsets: shape->offset table, fread up to regionShapeCount
 * words. tileCounts: per-LOD vertex counts (5 entries, each <=0x20). tileObjectCounts:
 * 5 LODs x 32 vertex words. */
uint16 regionShapeOffsets[100] = {0};
unsigned int shapeDataSize = 0;
int16 tileFileSignature = SIGNATURE_3DT;
uint16 tileCounts[5] = {32, 32, 32, 32, 32};
uint16 tileObjectCounts[5][32] = {{0}};
/* How far objects of each size class are from the centre of their tile, at each level
 * of detail; -1 if there are none. */
int16 tileObjectReach[5][8];
/* Where each part of the last photo file starts. The file gives photoEntries offsets,
   then photoPartOffsets[photoEntries] gets the terminating size; section sizes are the
   successive differences photoPartOffsets[i+1] - photoPartOffsets[i]. */
int16 photoPartOffsets[32] = {0};
size_t coordCountX = 0;
size_t coordCountY = 0;
size_t coordCountZ = 0;
size_t sharedVertexCount = 0;
int16 gridFileSignature = SIGNATURE_3DG;

/* The terrain of each theater, load3DG() copies one of them into gridResWorld */
extern const uint8 theaterGrids[8][64] = {
    {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
     0x10, 0x10, 0x00, 0x01, 0x02, 0x03, 0x10, 0x10, 0x10, 0x10, 0x04, 0x05, 0x06, 0x07, 0x10, 0x10,
     0x10, 0x10, 0x08, 0x09, 0x0A, 0x0B, 0x11, 0x11, 0x11, 0x11, 0x0C, 0x0D, 0x0E, 0x0F, 0x11, 0x11,
     0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x10, 0x10, 0x11, 0x10, 0x10, 0x11, 0x11, 0x10, 0x10, 0x10},
    {0x10, 0x10, 0x10, 0x10, 0x10, 0x11, 0x11, 0x11, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x11, 0x11,
     0x10, 0x10, 0x00, 0x01, 0x02, 0x03, 0x11, 0x11, 0x10, 0x10, 0x04, 0x05, 0x06, 0x07, 0x10, 0x10,
     0x10, 0x10, 0x08, 0x09, 0x0A, 0x0B, 0x10, 0x10, 0x10, 0x10, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x10,
     0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10},
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11,
     0x11, 0x11, 0x00, 0x01, 0x02, 0x03, 0x11, 0x11, 0x10, 0x11, 0x04, 0x05, 0x06, 0x07, 0x11, 0x10,
     0x10, 0x11, 0x08, 0x09, 0x0A, 0x0B, 0x11, 0x11, 0x10, 0x10, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x10,
     0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10},
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x11, 0x10, 0x11, 0x11, 0x11, 0x11, 0x10, 0x10, 0x10, 0x10,
     0x10, 0x11, 0x00, 0x01, 0x02, 0x03, 0x10, 0x10, 0x10, 0x11, 0x04, 0x05, 0x06, 0x07, 0x10, 0x10,
     0x10, 0x10, 0x08, 0x09, 0x0A, 0x0B, 0x10, 0x10, 0x10, 0x10, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x10,
     0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10},
    {0x11, 0x11, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x11, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
     0x10, 0x10, 0x00, 0x01, 0x02, 0x03, 0x10, 0x10, 0x10, 0x10, 0x04, 0x05, 0x06, 0x07, 0x10, 0x10,
     0x11, 0x10, 0x08, 0x09, 0x0A, 0x0B, 0x11, 0x11, 0x11, 0x11, 0x0C, 0x0D, 0x0E, 0x0F, 0x11, 0x11,
     0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11},
    {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
     0x10, 0x10, 0x00, 0x01, 0x02, 0x03, 0x10, 0x10, 0x10, 0x10, 0x04, 0x05, 0x06, 0x07, 0x10, 0x10,
     0x11, 0x11, 0x08, 0x09, 0x0A, 0x0B, 0x10, 0x10, 0x11, 0x11, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x10,
     0x10, 0x11, 0x11, 0x10, 0x11, 0x11, 0x11, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x11, 0x10, 0x10},
    {0x10, 0x11, 0x11, 0x11, 0x10, 0x10, 0x10, 0x10, 0x11, 0x11, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
     0x11, 0x10, 0x00, 0x01, 0x02, 0x03, 0x10, 0x10, 0x11, 0x10, 0x04, 0x05, 0x06, 0x07, 0x11, 0x11,
     0x10, 0x10, 0x08, 0x09, 0x0A, 0x0B, 0x10, 0x10, 0x10, 0x10, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x10,
     0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x11, 0x10, 0x10, 0x11, 0x11, 0x10, 0x10, 0x10},
    {0x11, 0x11, 0x11, 0x10, 0x10, 0x11, 0x11, 0x10, 0x11, 0x11, 0x11, 0x11, 0x10, 0x11, 0x11, 0x11,
     0x11, 0x11, 0x00, 0x01, 0x02, 0x03, 0x11, 0x11, 0x11, 0x11, 0x04, 0x05, 0x06, 0x07, 0x10, 0x10,
     0x11, 0x10, 0x08, 0x09, 0x0A, 0x0B, 0x10, 0x10, 0x11, 0x11, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x10,
     0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x10, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10}};

/* Private helpers for this translation unit. */
bool load3D3(char *);
bool load3DT(char *);
bool load3DG();

static bool readItems(void *dst, size_t size, size_t count) {
    return fileRead(dst, size, count, diskFilePtr) == count;
}

static bool loadFailed(const char *msg) {
    closeFile(diskFilePtr);
    showLoadError(msg);
    return false;
}

/* Take an object on a tile into account in tileObjectReach. */
void extendTileReach(int lod, const struct TileSceneObject *object, const char *model) {
    int16 *reach = &tileObjectReach[lod][*model & 7];
    float x = object->x, y = object->y, z = object->z;
    float distance = SDL_ceilf(SDL_sqrtf(x * x + y * y + z * z));
    if (distance > 0x7fff) distance = 0x7fff;
    if (distance > *reach) *reach = (int16)distance;
}

static void measureTiles() {
    memset(tileObjectReach, 0xff, sizeof(tileObjectReach));
    for (int lod = 0; lod < 5; lod++) {
        for (int tile = 0; tile < tileCounts[lod]; tile++) {
            const struct TileSceneObject *object = terrainTileStarts[lod][tile];
            for (int i = 0; i < tileObjectCounts[lod][tile]; i++, object++) {
                extendTileReach(lod, object, world3dData + regionShapeOffsets[object->shape & OBJECT_ID_MASK]);
            }
        }
    }
}

/* The tile, object and world files name each other's entries. */
static bool checkRegion() {
    for (int lod = 0; lod < 5; lod++) {
        for (int tile = 0; tile < tileCounts[lod]; tile++) {
            for (int obj = 0; obj < tileObjectCounts[lod][tile]; obj++) {
                if (terrainTileStarts[lod][tile][obj].shape >= regionShapeCount) {
                    showLoadError("Tile file names a missing object.");
                    return false;
                }
            }
        }
    }
    bool shapesFound = groundWreckageObjectShape < regionShapeCount && waterWreckShape < regionShapeCount;
    for (int i = 0; i < mapObjTotal; i++) {
        if ((size_t)(targetObjectTable[i].objectIdx & OBJECT_ID_MASK) >= regionShapeCount) shapesFound = false;
    }
    if (!shapesFound) {
        showLoadError("World file names a missing object.");
        return false;
    }
    for (int i = 0; i < mapPlanesNumber; i++) {
        const int weapon = mapPlaneList[i].weaponType;
        /* The flight time is the range divided by the speed. */
        if (weapon < 0 || weapon >= (int)(sizeof(weaponSpecs) / sizeof(weaponSpecs[0])) ||
            (weaponSpecs[weapon].lockRange != 0 && weaponSpecs[weapon].maxSpeed < 64)) {
            showLoadError("Bad aircraft weapon in world file.");
            return false;
        }
    }
    return true;
}

bool load3DAll() {
    if (!load3DG() || !load3DT(regionFileName) || !load3D3(regionFileName) || !checkRegion()) return false;
    measureTiles();
    return true;
}

bool load3D3(char *fileName) {
    static const char truncated[] = "Object file is too short.";
    static const char photoTruncated[] = "photo.3d3 is too short.";
    char FAR *objDataEnd;
    char FAR *writePos;
    int16 targetIdx, photoIdx, partIdx;
    int chunk, dataSize;
    replaceExtension(fileName, ".3D3");
    if ((diskFilePtr = openFile(fileName, 0)) == NULL) {
        showLoadError("Open Error on *.3D3");
        return false;
    }
    if (!readItems(&modelsSignatureFound, 2, 1)) return loadFailed(truncated);
    if (modelsSignatureFound != SIGNATURE_3D3) return loadFailed("Bad Obj file format.");
    if (!readItems(&regionShapeCount, 2, 1)) return loadFailed(truncated);
    if (regionShapeCount > MAX_REGION_SHAPES) return loadFailed("Too many objects.");
    if (!readItems(regionShapeOffsets, 2, regionShapeCount) || !readItems(&shapeDataSize, 2, 1)) return loadFailed(truncated);
    if (shapeDataSize > AIRCRAFT_MODELS_OFFSET) return loadFailed("Object data too big.");
    objDataEnd = world3dData + shapeDataSize;
    regionShapeOffsets[regionShapeCount] = (uint16)shapeDataSize;
    for (writePos = world3dData; shapeDataSize != 0; shapeDataSize -= chunk, writePos += 0x800) {
        chunk = (shapeDataSize >= 0x800) ? 0x800 : shapeDataSize;
        if (!readItems(writePos, 1, chunk)) return loadFailed(truncated);
    }
    if (!readItems(&sharedVertexCount, 1, 1)) return loadFailed(truncated);
    if (sharedVertexCount != 0) {
        if (sharedVertexCount > sizeof(objectPointXSlots)) return loadFailed("Too many object vertices.");
        if (!readItems(objectPointXSlots, 1, sharedVertexCount) ||
            !readItems(objectPointYSlots, 1, sharedVertexCount) ||
            !readItems(objectPointZSlots, 1, sharedVertexCount) ||
            !readItems(&coordCountX, 1, 1)) return loadFailed(truncated);
        if (coordCountX * 2 > sizeof(pointVertPoolOfX)) return loadFailed("Too many X coordinates.");
        if (!readItems(pointVertPoolOfX, 2, coordCountX) ||
            !readItems(&coordCountY, 1, 1)) return loadFailed(truncated);
        if (coordCountY * 2 > sizeof(pointVertPoolOfY)) return loadFailed("Too many Y coordinates.");
        if (!readItems(pointVertPoolOfY, 2, coordCountY) ||
            !readItems(&coordCountZ, 1, 1)) return loadFailed(truncated);
        if (coordCountZ * 2 > sizeof(pointVertPoolOfZ)) return loadFailed("Too many Z coordinates.");
        if (!readItems(pointVertPoolOfZ, 2, coordCountZ)) return loadFailed(truncated);
    }
    closeFile(diskFilePtr);
    for (size_t i = 0; i < sharedVertexCount; i++) {
        if (objectPointXSlots[i] >= coordCountX || objectPointYSlots[i] >= coordCountY || objectPointZSlots[i] >= coordCountZ) {
            showLoadError("Bad object vertex.");
            return false;
        }
    }
    dataSize = (int)(objDataEnd - world3dData);
    for (int i = 0; i < (int)regionShapeCount; i++) {
        if (!r3dmesh_check((const uint8 *)world3dData, dataSize, regionShapeOffsets[i], (int)sharedVertexCount)) {
            printBadModel(fileName, i);
            return false;
        }
    }
    while ((diskFilePtr = openFile("photo.3d3", 0)) == NULL) {
        setDrawColor(COLOR_BLACK);
        fillRectBoth(0, 40, SCREEN_MAXX, 45);
        drawStringBothPages("Please insert F15 Disk B", 108, 40, COLOR_WHITE);
        gfx_flipPage();
        misc_getKey();
    }
    closeFile(diskFilePtr); /* close the disk-B presence probe; reopened for each target below */
    gfx_waitRetrace();
    for (targetIdx = 0; targetIdx < 2; targetIdx++) {
        if ((photoIdx = targetData[targetIdx].missionCode >> 8) != 0) {
            diskFilePtr = openFile("photo.3d3", 0);
            if (!readItems(&modelsSignatureFound, 2, 1)) return loadFailed(photoTruncated);
            if (modelsSignatureFound != SIGNATURE_3D3) return loadFailed("Bad photo.3d3 file format.");
            if (!readItems(&photoEntries, 2, 1)) return loadFailed(photoTruncated);
            /* The end offset is stored behind the table. */
            if (photoEntries >= sizeof(photoPartOffsets) / sizeof(photoPartOffsets[0])) {
                return loadFailed("Too many objects in photo.3d3.");
            }
            if (photoIdx < 0 || (size_t)photoIdx >= photoEntries) return loadFailed("Target is missing in photo.3d3.");
            if (!readItems(photoPartOffsets, 2, photoEntries) ||
                !readItems(&shapeDataSize, 2, 1)) return loadFailed(photoTruncated);
            photoPartOffsets[photoEntries] = (int16)shapeDataSize;
            for (partIdx = 0; partIdx <= photoIdx; partIdx++) {
                chunk = (uint16)photoPartOffsets[partIdx + 1] - (uint16)photoPartOffsets[partIdx];
                if (chunk < 0) return loadFailed("Bad object offsets in photo.3d3.");
                /* The original keeps only the last part of a target over 0x800 bytes. */
                if (objDataEnd + chunk > world3dData + AIRCRAFT_MODELS_OFFSET) return loadFailed("ObjData overflow");
                if (!readItems(objDataEnd, 1, chunk)) return loadFailed(photoTruncated);
            }
            if (!r3dmesh_check((const uint8 *)objDataEnd, chunk, 0, 0)) {
                closeFile(diskFilePtr);
                printBadModel("photo.3d3", photoIdx);
                return false;
            }
            objDataEnd += chunk;
            if (targetIdx == 0) {
                regionShapeOffsets[regionShapeCount + 1] = (uint16)(regionShapeOffsets[regionShapeCount] + chunk);
            }
            closeFile(diskFilePtr);
        }
    }
    return true;
}

bool load3DT(char *fileName) {
    static const char truncated[] = "Tile file is too short.";
    int16 shape, cat, dataPos, tile, itemNum;
    replaceExtension(fileName, ".3dT");
    if ((diskFilePtr = openFile(fileName, 0)) == NULL) {
        showLoadError("Open Error on *.3DT");
        return false;
    }
    if (!readItems(&tileFileSignature, 2, 1)) return loadFailed(truncated);
    if (tileFileSignature != SIGNATURE_3DT) return loadFailed("Bad Tile file format.");
    memset(tileObjectCounts, 0, sizeof(tileObjectCounts)); /* a tile that is not in the file is empty */
    if (!readItems(tileCounts, 2, 5)) return loadFailed(truncated);
    for (cat = 0; cat < 5; cat++) {
        if (tileCounts[cat] > MAX_TILES) return loadFailed("Too many tiles.");
        if (!readItems(tileObjectCounts[cat], 2, tileCounts[cat])) return loadFailed(truncated);
    }
    dataPos = 0;
    for (cat = 0; cat < 5; cat++) {
        for (tile = 0; tile < tileCounts[cat]; tile++) {
            terrainTileStarts[cat][tile] = TILE_OBJECT_AT(dataPos);
            for (itemNum = 0; itemNum < tileObjectCounts[cat][tile]; itemNum++) {
                if (dataPos + sizeof(struct TileSceneObject) > MAX_TILE_DATA) return loadFailed("Too much tile data");
                if (!readItems(&TILE_OBJECT_AT(dataPos)->x, 2, 1) ||
                    !readItems(&TILE_OBJECT_AT(dataPos)->y, 2, 1) ||
                    !readItems(&TILE_OBJECT_AT(dataPos)->z, 2, 1) ||
                    !readItems(&shape, 2, 1)) return loadFailed(truncated);
                TILE_OBJECT_AT(dataPos)->shape = (uint8)shape;
                dataPos += sizeof(struct TileSceneObject);
            }
        }
    }
    closeFile(diskFilePtr);
    return true;
}

bool load3DG() {
    replaceExtension(regionFileName, ".3dG");
    while ((diskFilePtr = openFile(regionFileName, 0)) == NULL) {
        drawStringBothPages("Please insert scenario disk", 104, 40, COLOR_WHITE);
        drawStringBothPages("  Press a key when ready", 104, 50, COLOR_WHITE);
        gfx_flipPage();
        misc_getKey();
    }
    gfx_waitRetrace();
    if (!readItems(&gridFileSignature, 2, 1)) return loadFailed("Grid file is too short.");
    if (gridFileSignature != SIGNATURE_3DG) return loadFailed("Bad Grid file format.");
    if (!readItems(gridRes3, 1, 16) ||
        !readItems(gridRes3, 1, 0x100) ||
        !readItems(gridRes2, 1, 0x200) ||
        !readItems(gridRes1, 1, 0x200) ||
        !readItems(gridRes0, 1, 0x200)) return loadFailed("Grid file is too short.");
    closeFile(diskFilePtr);
    for (int i = 0; i < 0x200; i++) {
        if ((i < 0x100 && gridRes3[i] >= MAX_TILES) || gridRes2[i] >= MAX_TILES ||
            gridRes1[i] >= MAX_TILES || gridRes0[i] >= MAX_TILES) {
            showLoadError("Bad tile number in grid file.");
            return false;
        }
    }
    memcpy(gridResWorld, theaterGrids[gameVars->theater & 7], 64);
    return true;
}

void printBadModel(const char *fileName, int shape) {
    char msg[40];
    snprintf(msg, sizeof(msg), "Bad object %d in %s.", shape, fileName);
    showLoadError(msg);
}

void showLoadError(const char *msg) {
    LogError(("%s", msg));
    drawStringBothPages(msg, 0, 96, COLOR_WHITE);
    gfx_flipPage();
    misc_getKey();
}

void replaceExtension(char *path, const char *extension) {
    char ch;
    while ((ch = *path) != '.' && ch != 0) {
        path++;
    }
    strcpy(path, extension);
}
