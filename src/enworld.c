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
    worldDataReady = 1;
    readWorldData();
    worldStrings[0] = worldStringBuf;
    strCount = 1;
    pos = 0;
    while (pos < 750) {
        if (worldStringBuf[pos] == '\0' && strCount < 100) {
            worldStrings[strCount++] = &worldStringBuf[pos + 1];
        }
        pos++;
    }
}

void readWorldData(void) {
    loadWorldData(&worldWaypointCount, 2);
    loadWorldData(&worldObjectCount, 2);
    loadWorldData(worldRouteTable, 2);
    loadWorldData(&worldRouteCount, 2);
    loadWorldData(worldObjects, worldObjectCount << 4);
    loadWorldData(&worldSamCount, 2);
    loadWorldData(worldSamTable, 36 * worldSamCount);
    loadWorldData(unitTypeTable, 100);
    loadWorldData(worldUnitFlags, 100);
    loadWorldData(worldStringBuf, 750);
    loadWorldData(gridFlags, 0x100);
    loadWorldData(&worldGridSize, 2);
    loadWorldData(worldMiscHeader, 2);
    loadWorldData(&weaponDataBlock, 16);
    loadWorldData(&targetBlock, 36);
    loadWorldData(flightDataBuf, 0x600);
}

void loadWorldData(void *destOffset, int16 size) {
    if (worldDataReady != 0) {
        readFromWorldBuf(destOffset, size, 1, worldBufHandle);
    } else {
        writeToWorldBuf(destOffset, size, 1, worldBufHandle);
    }
}

int16 setupWorldBufPtr(void) {
    worldBuf = (uint8 FAR *)(&commData->worldBuf);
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
