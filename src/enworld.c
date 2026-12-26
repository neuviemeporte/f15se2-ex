/* enworld.c — world data reading, compiled with /Gs /Oas */
#include "pointers.h"
#include <dos.h>
#include <memory.h>
#include "endata.h"
#include "enworld.h"

/* Private helpers for this translation unit. */
void readWorldData(void);
int16 setupWorldBufPtr(void);
void loadWorldData(void *destOffset, int16 size);
void readFromWorldBuf(void *dest, int16 size, int16 count, FILE *bufHandle);
void writeToWorldBuf(void *dest, int16 size, int16 count, FILE *bufHandle);

static uint8 FAR *worldBuf; /* where to read or write next */

#ifndef NO_ASM
/* These replace the library's, which would split the command line and copy the environment */
void _setargv(void) {
}

void _setenvp(void) {
}
#endif

void loadWorldStrings(void) {
    int16 pos, strCount;
    setupWorldBufPtr();
    worldBufLoaded = 1;
    readWorldData();
    placeNames[0] = worldStrBuf;
    strCount = 1;
    pos = 0;
    while (pos < 750) {
        if (worldStrBuf[pos] == '\0' && strCount < 100) {
            placeNames[strCount++] = &worldStrBuf[pos + 1];
        }
        pos++;
    }
}

void readWorldData(void) {
    loadWorldData(&mapFormatNumber, 2);
    loadWorldData(&mapObjTotal, 2);
    loadWorldData(&threatObjCount, 2);
    loadWorldData(&firstBaseIndex, 2);
    loadWorldData(targetObjectTable, mapObjTotal << 4);
    loadWorldData(&mapPlanesNumber, 2);
    loadWorldData(mapPlaneInfo, 36 * mapPlanesNumber);
    loadWorldData(unitSideTable, 100);
    loadWorldData(worldUnitFlags, 100);
    loadWorldData(worldStrBuf, 750);
    loadWorldData(mapCellSides, 0x100);
    loadWorldData(&routeDistOffset, 2);
    loadWorldData(&escortAircraftSlot, 2);
    loadWorldData(&weaponDataBlock, 16);
    loadWorldData(&targetData, 36);
    loadWorldData(replayDataBuf, 0x600);
}

void loadWorldData(void *destOffset, int16 size) {
    if (worldBufLoaded != 0) {
        readFromWorldBuf(destOffset, size, 1, diskFilePtr);
    } else {
        writeToWorldBuf(destOffset, size, 1, diskFilePtr);
    }
}

int16 setupWorldBufPtr(void) {
    worldBuf = (uint8 FAR *)(&commonInfo->worldBuf);
    return 1;
}

void readFromWorldBuf(void *dest, int16 size, int16 count, FILE *bufHandle) {
    char FAR *farDest;
    farDest = (char FAR *)dest;
    movedata(FP_SEG(worldBuf), FP_OFF(worldBuf), FP_SEG(farDest), FP_OFF(farDest), size * count);
    worldBuf += size * count;
}

void writeToWorldBuf(void *dest, int16 size, int16 count, FILE *bufHandle) {
    char FAR *farDest;
    farDest = (char FAR *)dest;
    movedata(FP_SEG(farDest), FP_OFF(farDest), FP_SEG(worldBuf), FP_OFF(worldBuf), size * count);
    worldBuf += size * count;
}

#ifndef NO_ASM
/* not used, start.exe calls its own */
void closeWorldBuf(void) {
}
#endif
