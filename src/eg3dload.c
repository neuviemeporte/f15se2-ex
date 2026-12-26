#include "eg3dload.h"
#include "egcode.h"
#include "egdata.h"
#include "egtacmap.h"
#include "egtypes.h"
#include "offsets.h"
#include "log.h"
#include "gfx_impl.h"
#include "slot.h"
#include "const.h"
#include "comm.h"
#include "r3dmesh.h"

#include <dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Private helpers for this translation unit. */
bool load3D3(char *);
bool load3DT(char *);
bool load3DG();

static bool readItems(void *dst, size_t size, size_t count) {
    return fileRead(dst, size, count, fileHandle) == count;
}

static bool loadFailed(const char *msg) {
    fileClose(fileHandle);
    printError(msg);
    return false;
}

/* The tile, object and world files name each other's entries. */
static bool checkRegion() {
    for (int lod = 0; lod < 5; lod++) {
        for (int tile = 0; tile < sizes3dt[lod]; tile++) {
            for (int obj = 0; obj < matrix3dt[lod][tile]; obj++) {
                if (matrix3dt_2[lod][tile][obj].shape >= size3d3) {
                    printError("Tile file names a missing object.");
                    return false;
                }
            }
        }
    }
    bool shapesFound = g_landTargetId[0] < size3d3 && g_waterTargetId[0] < size3d3;
    for (int i = 0; i < g_mapTargetCount; i++) {
        if ((size_t)(g_mapTargets[i].nameIndex & 0x7f) >= size3d3) shapesFound = false;
    }
    if (!shapesFound) {
        printError("World file names a missing object.");
        return false;
    }
    for (int i = 0; i < g_mapPlaneCount; i++) {
        const int weapon = g_simObjects[i].weaponType;
        /* The flight time is the range divided by the speed. */
        if (weapon < 0 || weapon >= (int)(sizeof(sams) / sizeof(sams[0])) ||
            (sams[weapon].lockRange != 0 && sams[weapon].maxSpeed < 64)) {
            printError("Bad aircraft weapon in world file.");
            return false;
        }
    }
    return true;
}

bool load3DAll() {
    if (!load3DG() || !load3DT(regnStr) || !load3D3(regnStr) || !checkRegion()) return false;
    g_unusedLoadDoneFlag = 0;
    return true;
}

bool load3D3(char *fileName) {
    static const char truncated[] = "Object file is too short.";
    static const char photoTruncated[] = "photo.3d3 is too short.";
    char FAR *objDataEnd;
    char FAR *dstPtr;
    int16 slot, subCount, sub;
    int chunk, dataSize;
    strcpyFromDot(fileName, ".3D3");
    if ((fileHandle = openFile(fileName, 0)) == NULL) {
        printError("Open Error on *.3D3");
        return false;
    }
    if (!readItems(&sign3d3, 2, 1)) return loadFailed(truncated);
    if (sign3d3 != SIGNATURE_3D3) return loadFailed("Bad Obj file format.");
    if (!readItems(&size3d3, 2, 1)) return loadFailed(truncated);
    if (size3d3 > MAX_REGION_SHAPES) return loadFailed("Too many objects.");
    if (!readItems(buf3d3, 2, size3d3) || !readItems(&size3d3_2, 2, 1)) return loadFailed(truncated);
    if (size3d3_2 > AIRCRAFT_MODELS_OFFSET) return loadFailed("Object data too big.");
    objDataEnd = g_world3dData + size3d3_2;
    buf3d3[size3d3] = (uint16)size3d3_2;
    /* Original bounced each chunk through a near buffer + movedata into the far
     * object region; natively g_world3dData is a real buffer, read into it. */
    for (dstPtr = g_world3dData; size3d3_2 != 0; size3d3_2 -= chunk, dstPtr += 0x800) {
        chunk = (size3d3_2 >= 0x800) ? 0x800 : size3d3_2;
        if (!readItems(dstPtr, 1, chunk)) return loadFailed(truncated);
    }
    if (!readItems(&size3d3_3, 1, 1)) return loadFailed(truncated);
    if (size3d3_3 != 0) {
        if (size3d3_3 > sizeof(buf3d3_1)) return loadFailed("Too many object vertices.");
        if (!readItems(buf3d3_1, 1, size3d3_3) ||
            !readItems(buf3d3_2, 1, size3d3_3) ||
            !readItems(buf3d3_3, 1, size3d3_3) ||
            !readItems(&size3d3_4, 1, 1)) return loadFailed(truncated);
        if (size3d3_4 * 2 > sizeof(g_replayLog.vertexX)) return loadFailed("Too many X coordinates.");
        if (!readItems(g_replayLog.vertexX, 2, size3d3_4) ||
            !readItems(&size3d3_5, 1, 1)) return loadFailed(truncated);
        if (size3d3_5 * 2 > sizeof(g_modelVertY)) return loadFailed("Too many Y coordinates.");
        if (!readItems(g_modelVertY, 2, size3d3_5) ||
            !readItems(&size3d3_6, 1, 1)) return loadFailed(truncated);
        if (size3d3_6 * 2 > sizeof(g_modelVertZ)) return loadFailed("Too many Z coordinates.");
        if (!readItems(g_modelVertZ, 2, size3d3_6)) return loadFailed(truncated);
    }
    fileClose(fileHandle);
    for (size_t i = 0; i < size3d3_3; i++) {
        if (buf3d3_1[i] >= size3d3_4 || buf3d3_2[i] >= size3d3_5 || buf3d3_3[i] >= size3d3_6) {
            printError("Bad object vertex.");
            return false;
        }
    }
    dataSize = (int)(objDataEnd - g_world3dData);
    for (int i = 0; i < (int)size3d3; i++) {
        if (!r3dmesh_check((const uint8 *)g_world3dData, dataSize, buf3d3[i], (int)size3d3_3)) {
            printBadModel(fileName, i);
            return false;
        }
    }
    while ((fileHandle = openFile("photo.3d3", 0)) == NULL) {
        setDrawColor(COLOR_BLACK);
        fillRectBoth(0, 40, 319, 45);
        drawStringBothPages("Please insert F15 Disk B", 108, 40, 0x0f);
        gfx_flipPage();
        misc_getKey();
    }
    fileClose(fileHandle); /* close the disk-B presence probe; reopened per-slot below */
    gfx_waitRetrace();
    for (slot = 0; slot < 2; slot++) {
        if ((subCount = g_targetSlots[slot].flags >> 8) != 0) {
            fileHandle = openFile("photo.3d3", 0);
            if (!readItems(&sign3d3, 2, 1)) return loadFailed(photoTruncated);
            if (sign3d3 != SIGNATURE_3D3) return loadFailed("Bad photo.3d3 file format.");
            if (!readItems(&size3d3_7, 2, 1)) return loadFailed(photoTruncated);
            /* The end offset is stored behind the table. */
            if (size3d3_7 >= sizeof(g_modelOffsetTable) / sizeof(g_modelOffsetTable[0])) {
                return loadFailed("Too many objects in photo.3d3.");
            }
            if (subCount < 0 || (size_t)subCount >= size3d3_7) return loadFailed("Target is missing in photo.3d3.");
            if (!readItems(g_modelOffsetTable, 2, size3d3_7) ||
                !readItems(&size3d3_2, 2, 1)) return loadFailed(photoTruncated);
            g_modelOffsetTable[size3d3_7] = (int16)size3d3_2;
            for (sub = 0; sub <= subCount; sub++) {
                chunk = (uint16)g_modelOffsetTable[sub + 1] - (uint16)g_modelOffsetTable[sub];
                if (chunk < 0) return loadFailed("Bad object offsets in photo.3d3.");
                /* The original keeps only the last part of a target over 0x800 bytes. */
                if (objDataEnd + chunk > g_world3dData + AIRCRAFT_MODELS_OFFSET) return loadFailed("ObjData overflow");
                if (!readItems(objDataEnd, 1, chunk)) return loadFailed(photoTruncated);
            }
            if (!r3dmesh_check((const uint8 *)objDataEnd, chunk, 0, 0)) {
                fileClose(fileHandle);
                printBadModel("photo.3d3", subCount);
                return false;
            }
            objDataEnd += chunk;
            if (slot == 0) {
                buf3d3[size3d3 + 1] = (uint16)(buf3d3[size3d3] + chunk);
            }
            fileClose(fileHandle);
        }
    }
    return true;
}

bool load3DT(char *fileName) {
    static const char truncated[] = "Tile file is too short.";
    int16 shape, cat, byteOff, tile, obj;
    strcpyFromDot(fileName, ".3dT");
    if ((fileHandle = openFile(fileName, 0)) == NULL) {
        printError("Open Error on *.3DT");
        return false;
    }
    if (!readItems(&sign3dt, 2, 1)) return loadFailed(truncated);
    if (sign3dt != SIGNATURE_3DT) return loadFailed("Bad Tile file format.");
    memset(matrix3dt, 0, sizeof(matrix3dt)); /* a tile that is not in the file is empty */
    if (!readItems(sizes3dt, 2, 5)) return loadFailed(truncated);
    for (cat = 0; cat < 5; cat++) {
        if (sizes3dt[cat] > MAX_TILES) return loadFailed("Too many tiles.");
        if (!readItems(matrix3dt[cat], 2, sizes3dt[cat])) return loadFailed(truncated);
    }
    byteOff = 0;
#define GET_MATRIX(BYTE_OFFSET) ((struct TileSceneObject *)(buf_3dt + BYTE_OFFSET))
    for (cat = 0; cat < 5; cat++) {
        for (tile = 0; sizes3dt[cat] > tile; tile++) {
            matrix3dt_2[cat][tile] = GET_MATRIX(byteOff);
            for (obj = 0; matrix3dt[cat][tile] > obj; obj++) {
                if ((byteOff + sizeof(struct TileSceneObject)) > MAX_TILE_DATA) return loadFailed("Too much tile data");
                if (!readItems(&GET_MATRIX(byteOff)->x, 2, 1) ||
                    !readItems(&GET_MATRIX(byteOff)->y, 2, 1) ||
                    !readItems(&GET_MATRIX(byteOff)->z, 2, 1) ||
                    !readItems(&shape, 2, 1)) return loadFailed(truncated);
                GET_MATRIX(byteOff)->shape = (uint8)shape;
                byteOff += (int16)sizeof(struct TileSceneObject);
            }
        }
    }
    fileClose(fileHandle);
    return true;
}

bool load3DG() {
    strcpyFromDot(regnStr, ".3dG");
    while ((fileHandle = openFile(regnStr, 0)) == NULL) {
        drawStringBothPages("Please insert scenario disk", 104, 40, 0x0f);
        drawStringBothPages("  Press a key when ready", 104, 50, 0x0f);
        gfx_flipPage();
        misc_getKey();
    }
    gfx_waitRetrace();
    if (!readItems(&sign3dg, 2, 1)) return loadFailed("Grid file is too short.");
    if (sign3dg != SIGNATURE_3DG) return loadFailed("Bad Grid file format.");
    if (!readItems(buf1_3dg, 1, 16) ||
        !readItems(buf1_3dg, 1, 0x100) ||
        !readItems(buf2_3dg, 1, 0x200) ||
        !readItems(buf3_3dg, 1, 0x200) ||
        !readItems(buf4_3dg, 1, 0x200)) return loadFailed("Grid file is too short.");
    fileClose(fileHandle);
    for (int i = 0; i < 0x200; i++) {
        if ((i < 0x100 && buf1_3dg[i] >= MAX_TILES) || buf2_3dg[i] >= MAX_TILES ||
            buf3_3dg[i] >= MAX_TILES || buf4_3dg[i] >= MAX_TILES) {
            printError("Bad tile number in grid file.");
            return false;
        }
    }
    memcpy(g_topLodGrid, g_theaterGrids + ((gameData->theater & 7) * 64), 64);
    return true;
}

void printBadModel(const char *fileName, int shape) {
    char msg[40];
    snprintf(msg, sizeof(msg), "Bad object %d in %s.", shape, fileName);
    printError(msg);
}

void printError(const char *msg) {
    LogError(("%s", msg));
    drawStringBothPages(msg, 0, 96, 0xf);
    gfx_flipPage();
    misc_getKey();
}

void strcpyFromDot(char *dst, const char *src) {
    char ch;
    while ((ch = *dst) != '.' && ch != 0) {
        dst++;
    }
    strcpy(dst, src);
}
