/* Mission generation */
// offsets based on F-15 SE2 v451.03 start.exe (unpacked) MD5: cf6e997ed4582cf82db6ec37d2b1a6fd
#include "struct.h"
#include "stcode.h"
#include "stdata.h"
#include "stgen.h"
#include "stmissn.h"
#include "stparse.h"
#include "strand.h"
#include "stterr.h"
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
const char *parseWorld(const char *);
int16 calcBearing(int16, int16);
char *formatGridRef(int16, int16);
int16 clampValue(int16, int16, int16);

bool missionGenerate() {
    const char *error;
    difficultySaved = gameData->difficulty;
    theaterSaved = gameData->theater & 3;
    flag4Saved = gameData->isCampaignMission;
    error = parseWorld(worldFiles[gameData->theater]);
    if (error == NULL) {
        mystrcpy(regnPlhPtr, plhFiles[gameData->theater]);
        error = parseGridTerrain();
    }
    if (error != NULL) {
        showMissionError(error);
        return false;
    }
    runGenerator();
    return true;
}

void runGenerator() {
    int16 attempt, totalDist, bearing, missionBits, waypointIdx, baseBearing, randChoice = 0;
    int16 swapTmp, maxRange, minDist, unitType, randIdx;
    int16 baseDist[4];
    int16 randY, idx, matchCount, slot, retryCount;

    attempt = missionDistAccum = 0;
    minDist = 250;
restart_40a8:
    do {
        attempt = attempt + 1;
        if (999 < attempt) goto counterMore1k;
        do {
            /* Not every preset site has a target in the terrain data; draw again if it's missing. */
            if (missionPick != -1) {
                randIdx = randMul(targetCoordsCount[missionPick]);
                targets[0].targetIdx = findOrPlaceItem(targetCoordsXPtrs[missionPick][randIdx],
                                                       targetCoordsYPtrs[missionPick][randIdx], 1);
            } else {
                do {
                    do {
                        randIdx = (int16)(randMul(224) * 0x80 + 0x840);
                        randY = (int16)(randMul(224) * 0x80 + 0x840);
                    } while ((terrainGrid[(randIdx >> 0xb) + ((randY >> 0xb) * 16)] & 3) != 0);
                } while ((targets[0].targetIdx = findOrPlaceItem(randIdx, randY, 1)) == -1);
            }
            if (missionPick == 7) {
                targets[1].targetIdx = findOrPlaceItem(targetCoordsXPtrs[missionPick][randIdx],
                                                       targetCoordsYPtrs[missionPick][randIdx] + 40, 2);
            } else if (missionPick == 2) {
                randIdx = (int16)(randIdx * 2 + randMul(2));
                targets[1].targetIdx = findOrPlaceItem(targetCoordsX2Alt[randIdx], targetCoordsY2Alt[randIdx], 2);
            } else if (missionPick == 6) {
                randIdx = (randMul(6) + randIdx + 1) & 7;
                targets[1].targetIdx = findOrPlaceItem(targetCoordsX6[randIdx], targetCoordsY6[randIdx], 2);
            } else {
                do {
                    do {
                        randIdx = (int16)(randMul(224) * 0x80 + 0x840);
                        randY = (int16)(randMul(224) * 0x80 + 0x840);
                    } while ((terrainGrid[(randIdx >> 0xb) + (randY >> 0xb) * 16] & 3) != 0);
                    targets[1].targetIdx = findOrPlaceItem(randIdx, randY, 2);
                } while ((targets[1].targetIdx == -1) || ((missionPick == 0 && (worldObjects[targets[1].targetIdx].unitType == 0))));
            }
        } while (targets[0].targetIdx == -1 || targets[1].targetIdx == -1 ||
                 (targets[0].targetIdx == targets[1].targetIdx) || (itemDistance(targets[0].targetIdx, targets[1].targetIdx) >> 6) > 200);
    } while ((gameData->theater != THEATER_DESERT_STORM) && (worldObjects[targets[0].targetIdx].objectIdx == worldObjects[targets[1].targetIdx].objectIdx));
    for (slot = 0; slot < 2; slot++) {
        baseDist[slot] = 0x7fff;
        targets[slot].baseIdx = 0;
        for (idx = worldObjectCount; idx < readItemSize; idx++) {
            if (((worldObjects[idx].targetFlags & (TARGETF_NEUTRAL | TARGETF_FRIENDLY)) != 0) && ((worldObjects[idx].targetFlags & (TARGETF_AIRFIELD | TARGETF_CARRIER)) != 0) && ((worldObjects[idx].targetFlags & TARGETF_AIRSTRIP) == 0)) {
                // placed in var_1C in IDA, but this looks like an array, sort out stack layout later
                baseDist[2] = clampValue((int16)(itemDistance(targets[slot].targetIdx, idx) + ((worldObjects[idx].targetFlags & TARGETF_NEUTRAL) != 0 ? randMul(100) * 0x40 + 0xc80 : 0)), 0, 0x7fff);
                if ((baseDist[2] < 0x7000) && (randMul(0x500) + baseDist[2] < baseDist[slot])) {
                    targets[slot].baseIdx = idx;
                    baseDist[slot] = baseDist[2];
                }
            }
        }
    }
    if (gameData->theater != THEATER_DESERT_STORM) {
        totalDist = (int16)((itemDistance(targets[0].targetIdx, targets[1].targetIdx) >> 6) + (baseDist[0] >> 6) + (baseDist[1] >> 6));
        if (((attempt + 740 < totalDist) || (totalDist < minDist)) && ((worldObjects[targets[0].baseIdx].targetFlags & TARGETF_CARRIER) == 0)) {
            minDist = (int16)(minDist - (5 - difficultySaved));
            goto restart_40a8;
        }
    }
    /* A target with no base in range shares the other target's base. */
    if (baseDist[0] == 0x7fff && baseDist[1] == 0x7fff) goto restart_40a8;
    for (slot = 0; slot < 2; slot++) {
        if (baseDist[slot] == 0x7fff) {
            baseDist[slot] = baseDist[1 - slot];
            targets[slot].baseIdx = targets[1 - slot].baseIdx;
        }
    }
    for (idx = 0; idx < 2; idx++) {
        targets[idx].missionType = 0;
        for (retryCount = 0; retryCount < 2; retryCount++) {
            matchCount = 0;
            for (slot = 0; slot < 56; slot++) {
                if (objectTypeTable[worldObjects[targets[idx].targetIdx].objectIdx & 0x7f] == missionTable[slot].tensionMask && strcmp(wldOffsets[targets[idx].targetIdx], "POW Camp") != 0) {
                    if ((retryCount != 0) && (matchCount == randChoice)) {
                        targets[idx].missionType = missionTable[slot].theaterMask;
                        targets[idx].missionNum = slot;
                        targets[idx].missionCode = missionTable[slot].missionType;
                        if (missionTable[slot].objectFlag > 0) {
                            targets[idx].missionCode = (int16)(targets[idx].missionCode + (missionTable[slot].objectFlag << 8));
                        }
                    }
                    matchCount++;
                }
            }
            randChoice = randMul(matchCount);
        }
    }
    if ((targets[0].missionType == 0) || (targets[1].missionType == 0)) {
        goto restart_40a8;
    }
    if ((baseDist[0] < baseDist[1]) && (missionPick == -1)) {
        swapTmp = targets[0].targetIdx;
        targets[0].targetIdx = targets[1].targetIdx;
        targets[1].targetIdx = swapTmp;
        swapTmp = targets[0].missionType;
        targets[0].missionType = targets[1].missionType;
        targets[1].missionType = swapTmp;
        swapTmp = targets[0].baseIdx;
        targets[0].baseIdx = targets[1].baseIdx;
        targets[1].baseIdx = swapTmp;
        swapTmp = targets[0].missionNum;
        targets[0].missionNum = targets[1].missionNum;
        targets[1].missionNum = swapTmp;
        swapTmp = targets[0].missionCode;
        targets[0].missionCode = targets[1].missionCode;
        targets[1].missionCode = swapTmp;
        swapTmp = baseDist[0];
        baseDist[0] = baseDist[1];
        baseDist[1] = swapTmp;
    }
    if (targets[0].missionType == 4) {
        goto restart_40a8;
    }
    escortMissionFlag = (int16)0xffff;
    if (missionTable[targets[0].missionNum].objectFlag < 0) { // 459e
        flightUnits[0].planeType = (int16)(-missionTable[targets[0].missionNum].objectFlag);
    }
    if (escortMissionFlag == 0) {
        flightUnits[0].fuel = DEFAULT_FUEL;
    }
    for (idx = 0; idx < 2; idx++) {
        mystrcpy(targets[idx].coord, getItemCoordStr(targets[idx].targetIdx));
        if (targets[idx].targetIdx < FIRST_REAL_ITEM) {
            swapTmp = 0x7fff;
            for (slot = FIRST_REAL_ITEM; slot < readItemSize; slot++) {
                if ((worldObjects[slot].targetFlags & (TARGETF_NEUTRAL | TARGETF_FRIENDLY)) == 0 && itemDistance(slot, targets[idx].targetIdx) < swapTmp && worldObjects[slot].unitRef != 0) {
                    swapTmp = itemDistance(slot, targets[idx].targetIdx);
                    worldObjects[targets[idx].targetIdx].unitRef = worldObjects[slot].unitRef;
                }
            }
        }
    }
    targets[0].distance = missionDistAccum >> 4;
counterMore1k:
    baseXPrecise = (uint32)(worldObjects[targets[0].baseIdx].x_coord) << WORLD_COORD_SHIFT;
    /*
    Assigns the following values to made-up stack variables:
    var_34 = (int32)((word_1C830 & 0x200) ? 0 : 0x708);
    var_30 = 0x8000 - (int32)word_1C82C;
    example step-through values:
    1) DX:AX = 0:0708 (1800)
       BX:CX = 0:42c0 (17088)
    2) BX:CX = 0:3d40 (15680 = 32768 - 17088)
    6) DX:AX = 7:a800 (501760 = 15680 << 5)
    7) DX:AX = 7:a0f8 (499960 = 501760 - 1800)
    */
    baseYPrecise = ((0x8000 - (int32)(worldObjects[targets[0].baseIdx].y_coord)) << WORLD_COORD_SHIFT) - (int32)((worldObjects[targets[0].baseIdx].targetFlags & TARGETF_CARRIER) ? 0 : 0x708);
    missionTargetX = worldObjects[targets[0].targetIdx].x_coord;
    missionTargetY = worldObjects[targets[0].targetIdx].y_coord;
    missionMidX = (int16)((worldObjects[targets[0].baseIdx].x_coord / 2) + (missionTargetX / 2));
    missionMidY = (int16)((worldObjects[targets[0].baseIdx].y_coord / 2) + (missionTargetY / 2));
    missionBase2X = worldObjects[targets[1].baseIdx].x_coord;
    missionBase2Y = worldObjects[targets[1].baseIdx].y_coord;
    missionTarget2X = worldObjects[targets[1].targetIdx].x_coord;
    missionTarget2Y = worldObjects[targets[1].targetIdx].y_coord;
    if (missionPick == 2) {
        missionTarget2X = (int16)(missionTarget2X + (rand() & 0x1000) - 0x800);
        missionTarget2Y = (int16)(missionTarget2Y + (rand() & 0x1000) - 0x800);
    }
    if (targets[0].missionCode & 0x10) {
        missionTargetX = ((missionTargetX >> 0xa) << 0xa) + 0x200;
        missionTargetY = ((missionTargetY >> 0xa) << 0xa) + 0x200;
    }
    for (idx = 0; idx < flightUnitCount - 4; idx++) {
        if ((flightUnits[idx].flags & AIRCRAFTF_PATROL) != 0) {
            maxRange = (int16)((baseDist[0] / 4) * (4 - difficultySaved));
            if ((flightUnits[idx].flags & AIRCRAFTF_AWACS) != 0) {
                maxRange = (int16)(baseDist[0] << 1);
            }
            do {
                baseDist[2] = randMul(worldObjectCount - FIRST_REAL_ITEM) + FIRST_REAL_ITEM;
            } while ((worldObjects[baseDist[2]].targetFlags & TARGETF_NEUTRAL) || approxDistance((int16)(missionMidX - worldObjects[baseDist[2]].x_coord), (int16)(missionMidY - worldObjects[baseDist[2]].y_coord)) > (maxRange += 0x10));
            positionUnit(idx, baseDist[2]);
            maxRange = 0x3000;
            baseBearing = calcBearing((int16)(worldObjects[targets[0].baseIdx].x_coord - flightUnits[idx].x), (int16)(flightUnits[idx].y - worldObjects[targets[0].baseIdx].y_coord));
            for (slot = 0; slot < 8; slot++) {
                waypointIdx = randMul(worldObjectCount) + 1;
                if ((worldObjects[waypointIdx].targetFlags & TARGETF_FRIENDLY) == 0) {
                    bearing = calcBearing((int16)(worldObjects[waypointIdx].x_coord - flightUnits[idx].x), (int16)(flightUnits[idx].y - worldObjects[waypointIdx].y_coord));
                    if (abs((int16)(baseBearing - bearing)) < maxRange) {
                        maxRange = (int16)abs((int16)(baseBearing - bearing));
                        flightUnits[idx].waypointIdx = waypointIdx;
                        break;
                    }
                }
            }
        }
        if (((flightUnits[idx].flags & AIRCRAFTF_ESCORT) != 0) && (escortMissionFlag != -1)) {
            positionUnit(idx, playerStartLoc);
            flightUnits[idx].fuel = DEFAULT_FUEL;
        }
        if (idx != 0) {
            baseDist[2] = 0;
            do {
                waypointIdx = randMul(worldObjectCount - FIRST_REAL_ITEM) + FIRST_REAL_ITEM;
            } while ((((worldObjects[waypointIdx].targetFlags & (TARGETF_AIRFIELD | TARGETF_AIRSTRIP)) != TARGETF_AIRFIELD) || (worldObjects[waypointIdx].patrolCount != 0)) && baseDist[2]++ < 20);
            worldObjects[waypointIdx].occupantType = flightUnits[idx].planeType;
            worldObjects[waypointIdx].patrolCount = randMul((uint16)(theaterSaved + 1)) + 1;
        }
    }
    for (idx = 0; idx < groundUnitCount; idx++) {
        unitType = worldObjects[idx].unitType;
        if ((unitType != 0) && (unitType != 21)) {
            switch ((gameData->isCampaignMission != 0) + randMul(5) + difficultySaved) {
            case 0:
            case 1:
            case 3:
                unitType = unitTypeRemapTable[unitType].downgrade;
            case 2:
            case 4:
            case 6:
                break;
            case 5:
            case 7:
            case 8:
                unitType = unitTypeRemapTable[unitType].upgrade;
                break;
            }
            worldObjects[idx].unitType = unitType;
            if (((worldObjects[idx].targetFlags & TARGETF_BOAT) != 0) && gameData->isCampaignMission + difficultySaved + 2 < randMul(10)) {
                worldObjects[idx].unitType = 0;
            }
        }
    }
    for (randIdx = 0; randIdx < 16; randIdx++) {
        for (randY = 0; randY < 16; randY++) {
            if (((terrainGrid[randY + randIdx * 16] & 0x10) != 0) && randMul(5) >= difficultySaved) {
                terrainGrid[randY + randIdx * 16] = (char)(terrainGrid[randY + randIdx * 16] & 0xef);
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
    for (idx = 0; idx < 3; idx++) {
        commData->weaponCount[idx] = weaponLoadouts[commData->weaponType[idx]].qty;
    }
    missionBits = targets[0].missionNum + targets[1].missionNum;
    nightMissionFlag = ((uint8)missionBits & 3) == 0;
    missionBits = (int16)((missionBits & 0xf) << 8);
    if ((targets[0].missionType == 1) || (targets[1].missionType == 1)) {
        nightMissionFlag = 0;
    }
    if ((targets[0].missionType == 4) || (targets[1].missionType == 4)) {
        nightMissionFlag = 1;
    }
    missionDistAccum = (int16)(missionDistAccum - ((missionBits + missionDistAccum) % 150));
}

int16 findOrPlaceItem(int16 wx, int16 wy, int16 slot) {
    int16 objIdx;
    if ((nearestTerrainResult = findNearestTerrain((int32)wx << WORLD_COORD_SHIFT, (0x8000 - (int32)wy) << WORLD_COORD_SHIFT)) != NULL) {
        wx = (int16)(nearestTerrainResult->worldX >> WORLD_COORD_SHIFT);
        wy = (int16)(-((nearestTerrainResult->worldY >> WORLD_COORD_SHIFT) - 0x8000));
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
    return approxDistance((int16)(worldObjects[idx1].x_coord - worldObjects[idx2].x_coord),
                          (int16)(worldObjects[idx1].y_coord - worldObjects[idx2].y_coord));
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
    flightUnits[unit].heading = (int16)0xfc00;
    flightUnits[unit].pitch = 0;
    flightUnits[unit].roll = 0;
    flightUnits[unit].flags |= AIRCRAFTF_IN_USE | AIRCRAFTF_PRESENT | AIRCRAFTF_TAKEOFF;
    flightUnits[unit].waypointIdx = loc;
    flightUnits[unit].fuel = (uint16)(((int32)planes[planeType].range << 0xd) / flightUnits[unit].maxSpeed);
}

// debugcom: custom_manhattan_distance
int16 approxDistance(int16 dx, int16 dy) {
    int32 dist;
    dx = (int16)abs16Compat(dx);
    dy = (int16)abs16Compat(dy);
    dist = (dx > dy) ? (int32)(dy >> 1) + (int32)dx : (int32)(dx >> 1) + (int32)dy;
    if (dist > 0x7fff) {
        dist = 0x7fff;
    }
    return (int16)dist;
}

/* Site types that mission generation can look up and replace. */
static bool unitTypeValid(int type) {
    return type >= 0 && type < UNIT_REMAP_COUNT &&
           unitTypeRemapTable[type].upgrade < UNIT_REMAP_COUNT &&
           unitTypeRemapTable[type].downgrade < UNIT_REMAP_COUNT;
}

/* The numbers in the file that are used as an index. Returns NULL, or what is wrong. */
static const char *checkWorld() {
    if (wldReadBuf1[0] >= MAX_REGION_SHAPES || wldReadBuf1[1] >= MAX_REGION_SHAPES) {
        return "Bad wreck shape in world file.";
    }
    for (int i = 0; i < readItemSize; i++) {
        const struct WorldObject *obj = &worldObjects[i];
        if ((uint8)obj->objectIdx >= MAX_REGION_SHAPES) return "Bad object shape in world file.";
        if (obj->unitRef >= WORLD_NAME_COUNT) return "Bad place name in world file.";
        if (!unitTypeValid(obj->unitType)) return "Bad site type in world file.";
    }
    for (int i = 0; i < flightUnitCount; i++) {
        const struct FlightUnit *unit = &flightUnits[i];
        if (unit->planeType < 0 || unit->planeType >= PLANE_TYPE_COUNT) return "Bad aircraft type in world file.";
        if (unit->waypointIdx < 0 || unit->waypointIdx >= readItemSize) return "Bad aircraft base in world file.";
    }
    for (int i = 0; i < BUF7SIZE; i++) {
        if ((wldReadBuf7[i] & 0xf) >= TARGET_CATEGORY_COUNT) return "Bad target category in world file.";
    }
    for (int i = 0, length = 0; i < WORLD_BUFSZ; i++) {
        length = wldReadBuf11[i] == 0 ? 0 : length + 1;
        if (length > MAX_WORLD_NAME) return "A name in the world file is too long.";
    }
    return NULL;
}

/* Returns NULL, or what is wrong with the file. */
const char *parseWorld(const char *filename) {
    static const char truncated[] = "World file is too short.";
    int nameIdx, scanPos;
    int16 itemCount, flightCount;
    if ((fileHandle = openFile(filename, 0)) == NULL) return "Open Error on *.WLD";
    // fileRead(buffer, size, count, stream)
    if (fileRead(wldReadBuf1, 2, 1, fileHandle) != 1 ||
        fileRead(&itemCount, 2, 1, fileHandle) != 1 ||
        fileRead(&groundUnitCount, 2, 1, fileHandle) != 1 ||
        fileRead(&worldObjectCount, 2, 1, fileHandle) != 1) {
        fileClose(fileHandle);
        return truncated;
    }
    if (itemCount < 0 || itemCount > MAX_WORLD_OBJECTS ||
        groundUnitCount < 0 || groundUnitCount > itemCount ||
        worldObjectCount <= FIRST_REAL_ITEM || worldObjectCount >= itemCount) {
        fileClose(fileHandle);
        return "Bad object count in world file.";
    }
    readItemSize = itemCount;
    if (fileRead(worldObjects, WORLDOBJECT_SIZE, itemCount, fileHandle) != (size_t)itemCount ||
        fileRead(&flightCount, 2, 1, fileHandle) != 1) {
        fileClose(fileHandle);
        return truncated;
    }
    if (flightCount < 0 || flightCount > MAX_FLIGHT_UNITS) {
        fileClose(fileHandle);
        return "Bad aircraft count in world file.";
    }
    flightUnitCount = flightCount;
    if (fileRead(flightUnits, FLIGHTUNIT_SIZE, flightCount, fileHandle) != (size_t)flightCount ||
        fileRead(wldReadBuf7, BUF7SIZE, 1, fileHandle) != 1 ||
        fileRead(wldReadBuf8, BUF7SIZE, 1, fileHandle) != 1 ||
        fileRead(objectTypeTable, BUF7SIZE, 1, fileHandle) != 1 ||
        fileRead(terrainGrid, 1, BUF10SIZE, fileHandle) != BUF10SIZE) {
        fileClose(fileHandle);
        return truncated;
    }
    /* The names run to the end of the file and never fill the buffer. */
    memset(wldReadBuf11, 0, WORLD_BUFSZ);
    fileRead(wldReadBuf11, 1, WORLD_BUFSZ - 1, fileHandle);
    fileClose(fileHandle);
    wldOffsets[0] = wldReadBuf11;
    nameIdx = 1;
    // iterate over the place name strings in the world data, find null bytes, build char pointer table
    for (scanPos = 0; scanPos < WORLD_BUFSZ - 1; scanPos++) {
        if (wldReadBuf11[scanPos] == 0 && nameIdx < WORLD_NAME_COUNT) {
            wldOffsets[nameIdx++] = wldReadBuf11 + scanPos + 1;
        }
    }
    while (nameIdx < WORLD_NAME_COUNT) wldOffsets[nameIdx++] = wldReadBuf11 + WORLD_BUFSZ - 1;
    return checkWorld();
}

int16 calcBearing(int16 dx, int16 dy) {
    int16 angle, result;
    int32 ratio;
    int16 divisor, swapped, quotient;
    if (dx == 0) {
        return (dy > 0) ? 0 : (int16)BEARING_SOUTH;
    }
    if (dy == 0) {
        return (dx > 0) ? BEARING_EAST : (int16)BEARING_WEST;
    }
    if (abs16Compat(dx) > abs16Compat(dy)) {
        ratio = (int32)abs16Compat(dy) << 0xe;
        divisor = (int16)abs16Compat(dx);
        swapped = 1;
    } else {
        ratio = (int32)abs16Compat(dx) << 0xe;
        divisor = (int16)abs16Compat(dy);
        swapped = 0;
    }
    quotient = (int16)(ratio / (int32)divisor);
    angle = (int16)(((0x2800 - (((int32)abs((0x1333 - quotient)) * (int32)0xb00) >> 0xe)) * (int32)quotient) >> 0xe);
    if (dx > 0) {
        if (dy > 0) {
            result = (int16)(swapped != 0 ? BEARING_EAST - angle : angle);
        } else {
            result = (int16)((swapped != 0) ? angle + BEARING_EAST : BEARING_SOUTH - angle);
        }
    } else {
        if (dy > 0) {
            result = (int16)((swapped != 0) ? angle + BEARING_WEST : -angle);
        } else {
            result = (int16)((swapped != 0) ? BEARING_WEST - angle : angle + BEARING_SOUTH);
        }
    }
    return result;
}

char *getItemCoordStr(int16 idx) {
    return formatGridRef(worldObjects[idx].x_coord, worldObjects[idx].y_coord);
}

char *formatGridRef(int16 wx, int16 wy) {
    int16 gridOffX, gridOffY;
    switch (gameData->theater) {
    case THEATER_LIBYA:
        mystrcpy(bufCoordStr, "TD00");
        gridOffX = 6;
        gridOffY = 4;
        break;
    case THEATER_PERSIAN_GULF:
        mystrcpy(bufCoordStr, "JZ00");
        gridOffX = 0;
        gridOffY = 0;
        break;
    case THEATER_VIETNAM:
        mystrcpy(bufCoordStr, "XV00");
        gridOffX = 0;
        gridOffY = 0;
        break;
    case THEATER_MIDDLE_EAST:
        mystrcpy(bufCoordStr, "ES00");
        gridOffX = 0;
        gridOffY = 0;
        break;
    case THEATER_NORTH_CAPE:
        mystrcpy(bufCoordStr, "WX00");
        gridOffX = 0;
        gridOffY = 0;
        break;
    case THEATER_CENTRAL_EUROPE:
        mystrcpy(bufCoordStr, "CC00");
        gridOffX = 3;
        gridOffY = 5;
        break;
    case THEATER_DESERT_STORM:
        mystrcpy(bufCoordStr, "HZ00");
        gridOffX = 0;
        gridOffY = 0;
        break;
    default:
        bufCoordStr[0] = 0;
        return bufCoordStr;
    }
    wx = (int16)((((wx >> WORLD_COORD_SHIFT) * 20) >> 0xa) + gridOffX);
    while (wx > 9) {
        wx -= 10;
        bufCoordStr[0]++;
    }
    bufCoordStr[2] += (int8)wx;
    wy = (int16)((((wy >> WORLD_COORD_SHIFT) * 20) >> 0xa) + gridOffY);
    while (wy > 9) {
        wy -= 10;
        bufCoordStr[1]--;
    }
    bufCoordStr[3] = (char)(bufCoordStr[3] + (9 - (int8)wy));
    return bufCoordStr;
}

int16 clampValue(int16 val, int16 lo, int16 hi) {
    if (val > hi) return hi;
    if (val >= lo) return val;
    if (val > -16384) return lo;
    return hi;
}

void buildTargetLabel(int16 idx) {
    mystrcpy(todayMissStrBuf, wldOffsets[worldObjects[idx].objectIdx & 0x7f]);
    if (mystrlen(wldOffsets[worldObjects[idx].unitRef]) != 0) {
        if (mystrlen(wldOffsets[worldObjects[idx].objectIdx & 0x7f]) != 0) {
            mystrcat(todayMissStrBuf, " at ");
        }
        mystrcat(todayMissStrBuf, wldOffsets[worldObjects[idx].unitRef]);
    }
    if (mystrlen(todayMissStrBuf) > 30) {
        todayMissStrBuf[29] = '.';
        todayMissStrBuf[30] = 0;
    }
}
