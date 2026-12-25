/* Mission generation */
// offsets based on F-15 SE2 v451.03 start.exe (unpacked) MD5: cf6e997ed4582cf82db6ec37d2b1a6fd
#include "struct.h"
#include "stcode.h"
#include "stdata.h"
#include "stgen.h"
#include "stparse.h"
#include "stterr.h"
#include "pointers.h"
#include "comm.h"
#include "log.h"
#include "const.h"
#include "shared/common.h"

#include <memory.h>
#include <dos.h>
#include <stdarg.h>
#include <time.h>
#include <string.h>
#include <stdio.h>

/* Private helpers for this translation unit. */
void runGenerator();
int16 findOrPlaceItem(int16, int16, int16);
int16 itemDistance(int16, int16);
void positionUnit(int16, int16);
int16 approxDistance(int16, int16);
void parseWorld(const char *);
int16 calcBearing(int16, int16);
int16 setupWorldBufPtr(const char *filename, const char *mode);
void writeToWorldBuf(const void *ptr, int16 itemsz, int16 count, FILE *unused);
void closeWorldBuf(FILE *);
char *formatGridRef(int16, int16, int16);
int16 clampValue(int16, int16, int16);

void missionGenerate() {
    difficultySaved = gameData->difficulty;
    theaterSaved = gameData->theater & 3;
    flag4Saved = gameData->isCampaignMission;
    Log(("missionGenerate(): parsing world %s", worldFiles[gameData->theater]));
    parseWorld(worldFiles[gameData->theater]);
    strcpy(regnPlhPtr, plhFiles[gameData->theater]);
    parseGridTerrain();
    runGenerator();
}

void runGenerator() {
    int16 randChoice, homeAngle, waypointIdx, unusedL, dayBits, legBearing, sumDistance, passCount, tmp, maxRange, minDist, randIdx, threatType, retryCount, curDist, subIdx, candCount, item, gridY, unusedK, baseDist[2];

    (void)unusedK;

    passCount = missionDistAccum = 0;
    minDist = 250;
restart_40a8:
    do {
        Log(("runGenerator(): outer, %d", passCount));
        passCount = passCount + 1;
        if (999 < passCount) goto counterMore1k;
        do {
            if (missionPick != -1) {
                randIdx = randMul(targetCoordsCount[missionPick]);
                targets[0].targetIdx = findOrPlaceItem(targetCoordsXPtrs[missionPick][randIdx],
                                                       targetCoordsYPtrs[missionPick][randIdx], 1);
            } else {
                do {
                    do {
                        randIdx = randMul(224) * 0x80 + 0x840;
                        gridY = randMul(224) * 0x80 + 0x840;
                    } while ((terrainGrid[(randIdx >> 0xb) + ((gridY >> 0xb) * 16)] & 3) != 0);
                } while ((uint16)(targets[0].targetIdx = findOrPlaceItem(randIdx, gridY, 1)) == 0xffffu);
            }
            if (missionPick == 7) {
                targets[1].targetIdx = findOrPlaceItem(targetCoordsXPtrs[missionPick][randIdx],
                                                       targetCoordsYPtrs[missionPick][randIdx] + 40, 2);
            } else if (missionPick == 2) {
                randIdx = randIdx * 2 + randMul(2);
                targets[1].targetIdx = findOrPlaceItem(targetCoordsX2Alt[randIdx], targetCoordsY2Alt[randIdx], 2);
            } else if (missionPick == 6) {
                randIdx = (randMul(6) + randIdx + 1) & 7;
                targets[1].targetIdx = findOrPlaceItem(targetCoordsX6[randIdx], targetCoordsY6[randIdx], 2);
            } else {
                do {
                    do {
                        randIdx = randMul(224) * 0x80 + 0x840;
                        gridY = randMul(224) * 0x80 + 0x840;
                    } while ((terrainGrid[(randIdx >> 0xb) + (gridY >> 0xb) * 16] & 3) != 0);
                    targets[1].targetIdx = findOrPlaceItem(randIdx, gridY, 2);
                } while ((targets[1].targetIdx == -1) || ((missionPick == 0 && (worldObjects[targets[1].targetIdx].unitType == 0))));
            }
        } while ((targets[0].targetIdx == targets[1].targetIdx) || (itemDistance(targets[0].targetIdx, targets[1].targetIdx) >> 6) > 200);
    } while ((gameData->theater != THEATER_DESERT_STORM) && (worldObjects[targets[0].targetIdx].objectIdx == worldObjects[targets[1].targetIdx].objectIdx));
    for (subIdx = 0; subIdx < 2; subIdx++) {
        baseDist[subIdx] = 0x7fff;
        for (item = worldObjectCount; item < readItemSize; item++) {
            if (((worldObjects[item].targetFlags & (TARGETF_NEUTRAL | TARGETF_FRIENDLY)) != 0) && ((worldObjects[item].targetFlags & (TARGETF_AIRFIELD | TARGETF_CARRIER)) != 0) && ((worldObjects[item].targetFlags & TARGETF_AIRSTRIP) == 0)) {
                curDist = clampValue(itemDistance(targets[subIdx].targetIdx, item) + ((worldObjects[item].targetFlags & TARGETF_NEUTRAL) != 0 ? randMul(100) * 0x40 + 0xc80 : 0), 0, 0x7fff);
                if ((curDist < 0x7000) && (randMul(0x500) + curDist < baseDist[subIdx])) {
                    targets[subIdx].baseIdx = item;
                    baseDist[subIdx] = curDist;
                }
            }
        }
    }
    if (gameData->theater != THEATER_DESERT_STORM) {
        sumDistance = (itemDistance(targets[0].targetIdx, targets[1].targetIdx) >> 6) + (baseDist[0] >> 6) + (baseDist[1] >> 6);
        if (((passCount + 740 < sumDistance) || (sumDistance < minDist)) && ((worldObjects[targets[0].baseIdx].targetFlags & TARGETF_CARRIER) == 0)) {
            minDist -= 5 - difficultySaved;
            goto restart_40a8;
        }
    } else {
        if (baseDist[0] == 0x7fff) {
            if (baseDist[1] == 0x7fff) goto restart_40a8;
            baseDist[0] = baseDist[1];
            targets[0].baseIdx = targets[1].baseIdx;
        }
    }
    for (item = 0; item < 2; item++) {
        targets[item].missionType = 0;
        for (retryCount = 0; retryCount < 2; retryCount++) {
            candCount = 0;
            for (subIdx = 0; subIdx < 56; subIdx++) {
                if (objectTypeTable[worldObjects[targets[item].targetIdx].objectIdx & 0x7f] == missionTable[subIdx].tensionMask && strcmp(wldOffsets[targets[item].targetIdx], "POW Camp") != 0) {
                    if ((retryCount != 0) && (candCount == randChoice)) {
                        targets[item].missionType = missionTable[subIdx].theaterMask;
                        targets[item].missionNum = subIdx;
                        targets[item].missionCode = missionTable[subIdx].missionType;
                        if (missionTable[subIdx].objectFlag > 0) {
                            targets[item].missionCode += (missionTable[subIdx].objectFlag << 8);
                        }
                    }
                    candCount++;
                }
            }
            randChoice = randMul(candCount);
        }
    }
    if ((targets[0].missionType == 0) || (targets[1].missionType == 0)) {
        goto restart_40a8;
    }
    if ((baseDist[0] < baseDist[1]) && (missionPick == -1)) {
        tmp = targets[0].targetIdx;
        targets[0].targetIdx = targets[1].targetIdx;
        targets[1].targetIdx = tmp;
        tmp = targets[0].missionType;
        targets[0].missionType = targets[1].missionType;
        targets[1].missionType = tmp;
        tmp = targets[0].baseIdx;
        targets[0].baseIdx = targets[1].baseIdx;
        targets[1].baseIdx = tmp;
        tmp = targets[0].missionNum;
        targets[0].missionNum = targets[1].missionNum;
        targets[1].missionNum = tmp;
        tmp = targets[0].missionCode;
        targets[0].missionCode = targets[1].missionCode;
        targets[1].missionCode = tmp;
        tmp = baseDist[0];
        baseDist[0] = baseDist[1];
        baseDist[1] = tmp;
    }
    if (targets[0].missionType == 4) {
        goto restart_40a8;
    }
    escortMissionFlag = 0xffff;
    if (missionTable[targets[0].missionNum].objectFlag < 0) { // 459e
        flightUnits[0].planeType = -missionTable[targets[0].missionNum].objectFlag;
    }
    if (escortMissionFlag == 0) {
        flightUnits[0].fuel = DEFAULT_FUEL;
    }
    for (item = 0; item < 2; item++) {
        strcpy(targets[item].coord, getItemCoordStr(targets[item].targetIdx));
        if (targets[item].targetIdx < FIRST_REAL_ITEM) {
            tmp = 0x7fff;
            for (subIdx = FIRST_REAL_ITEM; subIdx < readItemSize; subIdx++) {
                if ((worldObjects[subIdx].targetFlags & (TARGETF_NEUTRAL | TARGETF_FRIENDLY)) == 0 && itemDistance(subIdx, targets[item].targetIdx) < tmp && worldObjects[subIdx].unitRef != 0) {
                    tmp = itemDistance(subIdx, targets[item].targetIdx);
                    worldObjects[targets[item].targetIdx].unitRef = worldObjects[subIdx].unitRef;
                }
            }
        }
    }
    targets[0].distance = missionDistAccum >> 4;
counterMore1k:
    baseXPrecise = (uint32)(worldObjects[targets[0].baseIdx].x_coord) << WORLD_COORD_SHIFT;
    /* Flip y, scale it up, and subtract 1800 unless the base is a carrier.
     * Example: y_coord 17088 -> 32768 - 17088 = 15680 -> 15680 << 5 = 501760 -> 501760 - 1800 = 499960 */
    baseYPrecise = ((0x8000 - (int32)(worldObjects[targets[0].baseIdx].y_coord)) << WORLD_COORD_SHIFT) - (int32)((worldObjects[targets[0].baseIdx].targetFlags & TARGETF_CARRIER) ? 0 : 0x708);
    missionTargetX = worldObjects[targets[0].targetIdx].x_coord;
    missionTargetY = worldObjects[targets[0].targetIdx].y_coord;
    missionMidX = (worldObjects[targets[0].baseIdx].x_coord / 2) + (missionTargetX / 2);
    missionMidY = (worldObjects[targets[0].baseIdx].y_coord / 2) + (missionTargetY / 2);
    missionBase2X = worldObjects[targets[1].baseIdx].x_coord;
    missionBase2Y = worldObjects[targets[1].baseIdx].y_coord;
    missionTarget2X = worldObjects[targets[1].targetIdx].x_coord;
    missionTarget2Y = worldObjects[targets[1].targetIdx].y_coord;
    if (missionPick == 2) {
        missionTarget2X += (rand() & 0x1000) - 0x800;
        missionTarget2Y += (rand() & 0x1000) - 0x800;
    }
    if (targets[0].missionCode & 0x10) {
        missionTargetX = ((missionTargetX >> 0xa) << 0xa) + 0x200;
        missionTargetY = ((missionTargetY >> 0xa) << 0xa) + 0x200;
    }
    for (item = 0; item < flightUnitCount - 4; item++) {
        if ((flightUnits[item].flags & AIRCRAFTF_PATROL) != 0) {
            maxRange = (baseDist[0] / 4) * (4 - difficultySaved);
            if ((flightUnits[item].flags & AIRCRAFTF_AWACS) != 0) {
                maxRange = baseDist[0] << 1;
            }
            do {
                curDist = randMul(worldObjectCount - FIRST_REAL_ITEM) + FIRST_REAL_ITEM;
            } while ((worldObjects[curDist].targetFlags & TARGETF_NEUTRAL) || approxDistance(missionMidX - worldObjects[curDist].x_coord, missionMidY - worldObjects[curDist].y_coord) > (maxRange += 0x10));
            positionUnit(item, curDist);
            maxRange = 0x3000;
            homeAngle = calcBearing(worldObjects[targets[0].baseIdx].x_coord - flightUnits[item].x, flightUnits[item].y - worldObjects[targets[0].baseIdx].y_coord);
            for (subIdx = 0; subIdx < 8; subIdx++) {
                waypointIdx = randMul(worldObjectCount) + 1;
                if ((worldObjects[waypointIdx].targetFlags & TARGETF_FRIENDLY) == 0) {
                    legBearing = calcBearing(worldObjects[waypointIdx].x_coord - flightUnits[item].x, flightUnits[item].y - worldObjects[waypointIdx].y_coord);
                    if (abs(homeAngle - legBearing) < maxRange) {
                        maxRange = abs(homeAngle - legBearing);
                        flightUnits[item].waypointIdx = waypointIdx;
                        break;
                    }
                }
            }
        }
        if (((flightUnits[item].flags & AIRCRAFTF_ESCORT) != 0) && (escortMissionFlag != -1)) {
            positionUnit(item, playerStartLoc);
            flightUnits[item].fuel = DEFAULT_FUEL;
        }
        if (item != 0) {
            curDist = 0;
            do {
                waypointIdx = randMul(worldObjectCount - FIRST_REAL_ITEM) + FIRST_REAL_ITEM;
            } while ((((worldObjects[waypointIdx].targetFlags & (TARGETF_AIRFIELD | TARGETF_AIRSTRIP)) != TARGETF_AIRFIELD) || (worldObjects[waypointIdx].patrolCount != 0)) && curDist++ < 20);
            worldObjects[waypointIdx].occupantType = flightUnits[item].planeType;
            worldObjects[waypointIdx].patrolCount = randMul(theaterSaved + 1) + 1;
        }
    }
    for (item = 0; item < groundUnitCount; item++) {
        threatType = worldObjects[item].unitType;
        if ((threatType != 0) && (threatType != 21)) {
            switch ((gameData->isCampaignMission != 0) + randMul(5) + difficultySaved) {
            case 0:
            case 1:
            case 3:
                threatType = unitTypeRemapTable[threatType].downgrade;
            case 2:
            case 4:
            case 6:
                break;
            case 5:
            case 7:
            case 8:
                threatType = unitTypeRemapTable[threatType].upgrade;
                break;
            }
            worldObjects[item].unitType = threatType;
            if (((worldObjects[item].targetFlags & TARGETF_BOAT) != 0) && gameData->isCampaignMission + difficultySaved + 2 < randMul(10)) {
                worldObjects[item].unitType = 0;
            }
        }
    }
    for (randIdx = 0; randIdx < 16; randIdx++) {
        for (gridY = 0; gridY < 16; gridY++) {
            if (((terrainGrid[gridY + randIdx * 16] & 0x10) != 0) && randMul(5) >= difficultySaved) {
                terrainGrid[gridY + randIdx * 16] &= 0xef;
            }
        }
    }
    commData->weaponType[1] = 1;
    commData->weaponType[2] = 5;
    commData->weaponType[0] = 0;
    if (gameData->theater == THEATER_DESERT_STORM) {
        commData->weaponType[1] = 3;
        if (missionPick != -1) {
            commData->weaponType[2] = missionPickType[missionPick];
        }
    }
    unusedL = 0;
    for (item = 0; item < 3; item++) {
        commData->weaponCount[item] = weaponLoadouts[commData->weaponType[item]].qty;
    }
    dayBits = targets[0].missionNum + targets[1].missionNum;
    nightMissionFlag = ((uint8)dayBits & 3) == 0;
    dayBits = (dayBits & 0xf) << 8;
    if ((targets[0].missionType == 1) || (targets[1].missionType == 1)) {
        nightMissionFlag = 0;
    }
    if ((targets[0].missionType == 4) || (targets[1].missionType == 4)) {
        nightMissionFlag = 1;
    }
    missionDistAccum -= (dayBits + missionDistAccum) % 150;
}

int16 findOrPlaceItem(int16 wx, int16 wy, int16 slot) {
    int16 objIdx;
    if ((nearestTerrainResult = findNearestTerrain((int32)wx << WORLD_COORD_SHIFT, (0x8000 - (int32)wy) << WORLD_COORD_SHIFT)) != NULL) {
        wx = nearestTerrainResult->worldX >> WORLD_COORD_SHIFT;
        wy = -((nearestTerrainResult->worldY >> WORLD_COORD_SHIFT) - 0x8000);
        for (objIdx = FIRST_REAL_ITEM; objIdx < readItemSize; objIdx++) {
            if (wx == worldObjects[objIdx].x_coord && wy == worldObjects[objIdx].y_coord) return objIdx;
        }
        worldObjects[slot].x_coord = wx;
        worldObjects[slot].y_coord = wy;
        worldObjects[slot].objectIdx = nearestTerrainResult->objectType + 0x100;
        return slot;
    }
    return -1;
}

// debugcom: manhattan distance
int16 itemDistance(int16 idx1, int16 idx2) {
    return approxDistance(worldObjects[idx1].x_coord - worldObjects[idx2].x_coord,
                          worldObjects[idx1].y_coord - worldObjects[idx2].y_coord);
}

void positionUnit(int16 unit, int16 loc) {
    int16 planeType;
    planeType = flightUnits[unit].planeType;
    flightUnits[unit].x = worldObjects[loc].x_coord + 9;
    flightUnits[unit].y = worldObjects[loc].y_coord - 12;
    flightUnits[unit].xPrecise = (int32)flightUnits[unit].x << WORLD_COORD_SHIFT;
    flightUnits[unit].yPrecise = (int32)flightUnits[unit].y << WORLD_COORD_SHIFT;
    flightUnits[unit].altitude = worldObjects[loc].targetFlags & TARGETF_CARRIER ? 140 : 12;
    flightUnits[unit].maxSpeed = planes[planeType].maxSpeed;
    flightUnits[unit].heading = 0xfc00;
    flightUnits[unit].pitch = 0;
    flightUnits[unit].roll = 0;
    flightUnits[unit].flags |= AIRCRAFTF_IN_USE | AIRCRAFTF_PRESENT | AIRCRAFTF_TAKEOFF;
    flightUnits[unit].waypointIdx = loc;
    flightUnits[unit].fuel = ((int32)planes[planeType].range << 0xd) / flightUnits[unit].maxSpeed;
}

// debugcom: custom_manhattan_distance
int16 approxDistance(int16 dx, int16 dy) {
    int32 dist;
    dx = abs(dx);
    dy = abs(dy);
    dist = (dx > dy) ? (int32)(dy >> 1) + (int32)dx : (int32)(dx >> 1) + (int32)dy;
    if (dist > 0x7fff) {
        dist = 0x7fff;
    }
    return dist;
}

void parseWorld(const char *filename) {
    int16 nameIdx, scanPos;
    if ((fileHandle = fopen(filename, "rb")) == NULL) return;
    // fread(buffer, size, count, stream)
    fread(wldReadBuf1, 2, 1, fileHandle);
    fread(&readItemSize, 2, 1, fileHandle);
    fread(&groundUnitCount, 2, 1, fileHandle);
    fread(&worldObjectCount, 2, 1, fileHandle);
    fread(worldObjects, WORLDOBJECT_SIZE, readItemSize, fileHandle);
    fread(&flightUnitCount, 2, 1, fileHandle);
    fread(flightUnits, FLIGHTUNIT_SIZE, flightUnitCount, fileHandle);
    fread(wldReadBuf7, BUF7SIZE, 1, fileHandle);
    fread(wldReadBuf8, BUF7SIZE, 1, fileHandle);
    fread(objectTypeTable, BUF7SIZE, 1, fileHandle);
    fread(terrainGrid, 1, BUF10SIZE, fileHandle);
    fread(wldReadBuf11, 1, WORLD_BUFSZ, fileHandle);
    fclose(fileHandle);
    wldOffsets[0] = wldReadBuf11;
    nameIdx = 1;
    // iterate over the place name strings in the world data, find null bytes, build char pointer table
    for (scanPos = 0; scanPos < WORLD_BUFSZ; scanPos++) {
        if (wldReadBuf11[scanPos] == 0 && nameIdx < 100) {
            wldOffsets[nameIdx++] = wldReadBuf11 + scanPos + 1;
        }
    }
}

void exportWorldToComm(const char *filename) {
    int16 unused;
    if ((fileHandle = (FILE *)setupWorldBufPtr(filename, "wb")) == NULL) return;
    writeToWorldBuf(wldReadBuf1, 2, 1, fileHandle);
    writeToWorldBuf(&readItemSize, 2, 1, fileHandle);
    writeToWorldBuf(&groundUnitCount, 2, 1, fileHandle);
    writeToWorldBuf(&worldObjectCount, 2, 1, fileHandle);
    writeToWorldBuf(worldObjects, 16, readItemSize, fileHandle);
    writeToWorldBuf(&flightUnitCount, 2, 1, fileHandle);
    writeToWorldBuf(flightUnits, 36, flightUnitCount, fileHandle);
    writeToWorldBuf(wldReadBuf7, 100, 1, fileHandle);
    writeToWorldBuf(wldReadBuf8, 100, 1, fileHandle);
    writeToWorldBuf(wldReadBuf11, 1, WORLD_BUFSZ, fileHandle);
    writeToWorldBuf(terrainGrid, 1, 0x100, fileHandle);
    writeToWorldBuf(&missionDistAccum, 2, 1, fileHandle);
    writeToWorldBuf(&escortMissionFlag, 2, 1, fileHandle);
    writeToWorldBuf(&missionMidX, 4, 4, fileHandle);
    writeToWorldBuf(targets, 18, 2, fileHandle);
    closeWorldBuf(fileHandle);
}

/* Called with a message to show, but does nothing */
void doNothing2(const char *msg, int16 a, int16 b, int16 c) {
}

int16 calcBearing(int16 dx, int16 dy) {
    int16 angle, bearing;
    int32 scaled;
    int16 isSteep, larger, ratio;
    if (dx == 0) {
        return (dy > 0) ? 0 : BEARING_SOUTH;
    }
    if (dy == 0) {
        return (dx > 0) ? BEARING_EAST : BEARING_WEST;
    }
    if (abs(dx) > abs(dy)) {
        scaled = (int32)abs(dy) << 0xe;
        larger = abs(dx);
        isSteep = 1;
    } else {
        scaled = (int32)abs(dx) << 0xe;
        larger = abs(dy);
        isSteep = 0;
    }
    ratio = scaled / (int32)larger;
    angle = ((0x2800 - (((int32)abs((0x1333 - ratio)) * (int32)0xb00) >> 0xe)) * (int32)ratio) >> 0xe;
    if (dx > 0) {
        if (dy > 0) {
            bearing = isSteep != 0 ? BEARING_EAST - angle : angle;
        } else {
            bearing = (isSteep != 0) ? angle + BEARING_EAST : BEARING_SOUTH - angle;
        }
    } else {
        if (dy > 0) {
            bearing = (isSteep != 0) ? angle + BEARING_WEST : -angle;
        } else {
            bearing = (isSteep != 0) ? BEARING_WEST - angle : angle + BEARING_SOUTH;
        }
    }
    return bearing;
}

int16 setupWorldBufPtr(const char *filename, const char *mode) {
    worldBuf = (uint8 FAR *)(&commData->worldBuf);
    return 1;
}

#ifndef NO_ASM
/* not used, end.exe calls its own */
void readFromWorldBuf(void *ptr, int16 itemsz, int16 count, FILE *unused) {
    void FAR *farptr;
    farptr = ptr;
    movedata(FP_SEG(worldBuf), FP_OFF(worldBuf), FP_SEG(farptr), FP_OFF(farptr), itemsz * count);
    worldBuf += itemsz * count;
}
#endif

void writeToWorldBuf(const void *ptr, int16 itemsz, int16 count, FILE *unused) {
    const void FAR *farptr;
    farptr = ptr;
    movedata(FP_SEG(farptr), FP_OFF(farptr), FP_SEG(worldBuf), FP_OFF(worldBuf), itemsz * count);
    worldBuf += itemsz * count;
}

void closeWorldBuf(FILE *handle) {
}

char *getItemCoordStr(int16 idx) {
    return formatGridRef(worldObjects[idx].x_coord, worldObjects[idx].y_coord, gameData->theater);
}

char *formatGridRef(int16 wx, int16 wy, int16 theater) {
    int16 gridOffX, gridOffY;
    (void)theater;
    switch (gameData->theater) {
    case THEATER_LIBYA:
        strcpy(bufCoordStr, "TD00");
        gridOffX = 6;
        gridOffY = 4;
        break;
    case THEATER_PERSIAN_GULF:
        strcpy(bufCoordStr, "JZ00");
        gridOffX = 0;
        gridOffY = 0;
        break;
    case THEATER_VIETNAM:
        strcpy(bufCoordStr, "XV00");
        gridOffX = 0;
        gridOffY = 0;
        break;
    case THEATER_MIDDLE_EAST:
        strcpy(bufCoordStr, "ES00");
        gridOffX = 0;
        gridOffY = 0;
        break;
    case THEATER_NORTH_CAPE:
        strcpy(bufCoordStr, "WX00");
        gridOffX = 0;
        gridOffY = 0;
        break;
    case THEATER_CENTRAL_EUROPE:
        strcpy(bufCoordStr, "CC00");
        gridOffX = 3;
        gridOffY = 5;
        break;
    case THEATER_DESERT_STORM:
        strcpy(bufCoordStr, "HZ00");
        gridOffX = 0;
        gridOffY = 0;
        break;
    default:
        bufCoordStr[0] = 0;
        return bufCoordStr;
    }
    wx = (((wx >> WORLD_COORD_SHIFT) * 20) >> 0xa) + gridOffX;
    while (wx > 9) {
        wx -= 10;
        bufCoordStr[0]++;
    }
    bufCoordStr[2] += (int8)wx;
    wy = (((wy >> WORLD_COORD_SHIFT) * 20) >> 0xa) + gridOffY;
    while (wy > 9) {
        wy -= 10;
        bufCoordStr[1]--;
    }
    bufCoordStr[3] += 9 - (int8)wy;
    return bufCoordStr;
}

int16 clampValue(int16 val, int16 lo, int16 hi) {
    if (val > hi) return hi;
    if (val >= lo) return val;
    if (val > -16384) return lo;
    return hi;
}

void buildTargetLabel(int16 idx) {
    strcpy(todayMissStrBuf, wldOffsets[worldObjects[idx].objectIdx & 0x7f]);
    if (strlen(wldOffsets[worldObjects[idx].unitRef]) != 0) {
        if (strlen(wldOffsets[worldObjects[idx].objectIdx & 0x7f]) != 0) {
            strcat(todayMissStrBuf, " at ");
        }
        strcat(todayMissStrBuf, wldOffsets[worldObjects[idx].unitRef]);
    }
    if ((int16)strlen(todayMissStrBuf) > 30) {
        missionStrTrunc = 46;
        missionStrTruncEnd[0] = 0;
    }
}
