/* stgen.c - reading the .wld file and generating the mission */
#include "struct.h"
#include "stdata.h"
#include "stgen.h"
#include "stmissn.h"
#include "st3dload.h"
#include "stterr.h"
#include "sttypes.h"
#include "egmath.h"
#include "egthreat.h"
#include "comm.h"
#include "const.h"
#include "shared/common.h"

#include <string.h>

/* Private helpers for this translation unit. */
void generateMission();
int16 stFindOrPlaceTarget(int16, int16, int16);
int16 targetDistance(int16, int16);
void placePlaneAtObject(int16, int16);
const char *loadWorldFile(const char *);
char *formatGridRef(int16, int16);

/* The files of each theater. loadWorldAndGenerateMission copies one of theaterFiles to regionFileName,
 * and the parser replaces the extension. */
const char *worldFiles[] = {"Libya.wld", "gulf.wld", "vn.wld", "me.wld", "nc.wld", "ce.wld", "jp.wld", "na.wld"};

/* Targets of the historical missions, one is picked at random */
extern const int16 scudBustingX[2] = {15808, 9664};
extern const int16 scudBustingY[2] = {17344, 15296};
extern const int16 commandControlX[2] = {9920, 10048};
extern const int16 commandControlY[2] = {8512, 8640};
extern const int16 bridgesToNowhereX[8] = {18624, 4288, 16576, 17600, 9408, 3776, 4800, 20672};
extern const int16 bridgesToNowhereY[8] = {10560, 8512, 9536, 9536, 8512, 2880, 1856, 13632};
extern const int16 babyMilkFactoryX[4] = {12032, 6912, 15616, 5376};
extern const int16 babyMilkFactoryY[4] = {11008, 4864, 11520, 13568};
extern const int16 stopTheSpillX = 23232;
extern const int16 stopTheSpillY = 15040;
extern const int16 noNukesX[3] = {8448, 2304, 4352};
extern const int16 noNukesY[3] = {8960, 2304, 1280};
extern const int16 republicanGuardsX[3] = {19776, 19520, 19776};
extern const int16 republicanGuardsY[3] = {14656, 14784, 14784};
extern const int16 saddamsEyesX[3] = {17856, 15680, 3520};
extern const int16 saddamsEyesY[3] = {15552, 17216, 9408};
extern const int16 scudBustingSecondaryX[4] = {15552, 15424, 9408, 9280};
extern const int16 scudBustingSecondaryY[4] = {16960, 17088, 14912, 15040};
/* The third weapon to load for each missionPick, index into playerWeapons[] */
extern const uint8 historicalWeapon[8] = {
    PLAYERWEAPON_HARM, PLAYERWEAPON_PAVEWAY, PLAYERWEAPON_MAVERICK, PLAYERWEAPON_PAVEWAY,
    PLAYERWEAPON_PAVEWAY, PLAYERWEAPON_PAVEWAY, PLAYERWEAPON_PAVEWAY, PLAYERWEAPON_ROCKEYE_II};

/* The coordinates for each missionPick */
const int16 *targetCoordsXPtrs[8] = {
    saddamsEyesX, commandControlX, scudBustingX, noNukesX,
    babyMilkFactoryX, &stopTheSpillX, bridgesToNowhereX, republicanGuardsX};
const int16 *targetCoordsYPtrs[8] = {
    saddamsEyesY, commandControlY, scudBustingY, noNukesY,
    babyMilkFactoryY, &stopTheSpillY, bridgesToNowhereY, republicanGuardsY};
extern const int16 targetCoordsCount[9] = {3, 2, 2, 3, 4, 1, 8, 3, 0};

int16 theaterMapSaved; /* the last two bits of the theater; more means more planes at the bases */
/* "<column letter><row letter><column digit><row digit>" */
static char gridRefStr[5];

bool loadWorldAndGenerateMission() {
    const char *error;
    difficulty = gameVars->difficulty;
    theaterMapSaved = gameVars->theater & 3;
    error = loadWorldFile(worldFiles[gameVars->theater]);
    if (error == NULL) {
        strcpy(regionFileName, theaterFiles[gameVars->theater]);
        error = stLoad3DAll();
    }
    if (error != NULL) {
        showMissionError(error);
        return false;
    }
    generateMission();
    return true;
}

void generateMission() {
    int16 randChoice = 0, homeAngle, waypointIdx, dayBits, legBearing, sumDistance, passCount, tmp, maxRange, minDist, randIdx;
    int16 threatType, retryCount, curDist, subIdx, candCount, item, gridY, baseDist[2];

    passCount = routeDistOffset = 0;
    minDist = 250;
pickTargets:
    do {
        passCount++;
        if (passCount > 999) goto setWaypoints;
        do {
            /* Not every preset site has a target in the terrain data; draw again if it's missing. */
            if (missionPick != HISTORICAL_NONE) {
                randIdx = randomBelow(targetCoordsCount[missionPick]);
                targetData[0].targetIdx = stFindOrPlaceTarget(targetCoordsXPtrs[missionPick][randIdx],
                                                              targetCoordsYPtrs[missionPick][randIdx], 1);
            } else {
                do {
                    do {
                        randIdx = (int16)(randomBelow(224) * 0x80 + 0x840);
                        gridY = (int16)(randomBelow(224) * 0x80 + 0x840);
                    } while ((mapCellSides[gridY >> MAP_CELL_SHIFT][randIdx >> MAP_CELL_SHIFT] & MAPCELL_SIDE_MASK) != 0);
                } while ((targetData[0].targetIdx = stFindOrPlaceTarget(randIdx, gridY, 1)) == -1);
            }
            if (missionPick == HISTORICAL_REPUBLICAN_GUARDS) {
                targetData[1].targetIdx = stFindOrPlaceTarget(targetCoordsXPtrs[missionPick][randIdx],
                                                              targetCoordsYPtrs[missionPick][randIdx] + 40, 2);
            } else if (missionPick == HISTORICAL_SCUD_BUSTING) {
                randIdx = (int16)(randIdx * 2 + randomBelow(2));
                targetData[1].targetIdx = stFindOrPlaceTarget(scudBustingSecondaryX[randIdx], scudBustingSecondaryY[randIdx], 2);
            } else if (missionPick == HISTORICAL_BRIDGES_TO_NOWHERE) {
                randIdx = (randomBelow(6) + randIdx + 1) & 7;
                targetData[1].targetIdx = stFindOrPlaceTarget(bridgesToNowhereX[randIdx], bridgesToNowhereY[randIdx], 2);
            } else {
                do {
                    do {
                        randIdx = (int16)(randomBelow(224) * 0x80 + 0x840);
                        gridY = (int16)(randomBelow(224) * 0x80 + 0x840);
                    } while ((mapCellSides[gridY >> MAP_CELL_SHIFT][randIdx >> MAP_CELL_SHIFT] & MAPCELL_SIDE_MASK) != 0);
                    targetData[1].targetIdx = stFindOrPlaceTarget(randIdx, gridY, 2);
                } while ((targetData[1].targetIdx == -1) || ((missionPick == HISTORICAL_SADDAMS_EYES && (targetObjectTable[targetData[1].targetIdx].threatType == 0))));
            }
        } while (targetData[0].targetIdx == -1 || targetData[1].targetIdx == -1 ||
                 (targetData[0].targetIdx == targetData[1].targetIdx) || (targetDistance(targetData[0].targetIdx, targetData[1].targetIdx) >> 6) > 200);
    } while ((gameVars->theater != THEATER_DESERT_STORM) && (targetObjectTable[targetData[0].targetIdx].objectIdx == targetObjectTable[targetData[1].targetIdx].objectIdx));
    for (subIdx = 0; subIdx < 2; subIdx++) {
        baseDist[subIdx] = 0x7fff;
        targetData[subIdx].baseIdx = 0;
        for (item = firstBaseIndex; item < mapObjTotal; item++) {
            if (((targetObjectTable[item].flags & (TARGETF_NEUTRAL | TARGETF_FRIENDLY)) != 0) && ((targetObjectTable[item].flags & (TARGETF_AIRFIELD | TARGETF_CARRIER)) != 0) && ((targetObjectTable[item].flags & TARGETF_AIRSTRIP) == 0)) {
                curDist = clampRange((int16)(targetDistance(targetData[subIdx].targetIdx, item) + ((targetObjectTable[item].flags & TARGETF_NEUTRAL) != 0 ? randomBelow(100) * 0x40 + 0xc80 : 0)), 0, 0x7fff);
                if ((curDist < 0x7000) && (randomBelow(0x500) + curDist < baseDist[subIdx])) {
                    targetData[subIdx].baseIdx = item;
                    baseDist[subIdx] = curDist;
                }
            }
        }
    }
    if (gameVars->theater != THEATER_DESERT_STORM) {
        sumDistance = (int16)((targetDistance(targetData[0].targetIdx, targetData[1].targetIdx) >> 6) + (baseDist[0] >> 6) + (baseDist[1] >> 6));
        if (((passCount + 740 < sumDistance) || (sumDistance < minDist)) && ((targetObjectTable[targetData[0].baseIdx].flags & TARGETF_CARRIER) == 0)) {
            minDist = (int16)(minDist - (5 - difficulty));
            goto pickTargets;
        }
    }
    /* A target with no base in range shares the other target's base. */
    if (baseDist[0] == 0x7fff && baseDist[1] == 0x7fff) goto pickTargets;
    for (subIdx = 0; subIdx < 2; subIdx++) {
        if (baseDist[subIdx] == 0x7fff) {
            baseDist[subIdx] = baseDist[1 - subIdx];
            targetData[subIdx].baseIdx = targetData[1 - subIdx].baseIdx;
        }
    }
    for (item = 0; item < 2; item++) {
        targetData[item].missionType = MISSION_NONE;
        for (retryCount = 0; retryCount < 2; retryCount++) {
            candCount = 0;
            for (subIdx = 0; subIdx < 56; subIdx++) {
                // BUGFIX: placeNames goes by kind of object, not by target, so this never finds "POW Camp" and one can be
                // picked as a target to destroy or photograph. The index should be the same as for objTargetKind.
                if (objTargetKind[targetObjectTable[targetData[item].targetIdx].objectIdx & OBJECT_ID_MASK] == missionTable[subIdx].objectKind && strcmp(placeNames[targetData[item].targetIdx], "POW Camp") != 0) {
                    if ((retryCount != 0) && (candCount == randChoice)) {
                        targetData[item].missionType = missionTable[subIdx].missionType;
                        targetData[item].missionNum = subIdx;
                        targetData[item].missionCode = missionTable[subIdx].missionCode;
                        if (missionTable[subIdx].special > 0) {
                            targetData[item].missionCode = (int16)(targetData[item].missionCode + (missionTable[subIdx].special << 8));
                        }
                    }
                    candCount++;
                }
            }
            randChoice = randomBelow(candCount);
        }
    }
    if ((targetData[0].missionType == MISSION_NONE) || (targetData[1].missionType == MISSION_NONE)) {
        goto pickTargets;
    }
    if ((baseDist[0] < baseDist[1]) && (missionPick == HISTORICAL_NONE)) {
        tmp = targetData[0].targetIdx;
        targetData[0].targetIdx = targetData[1].targetIdx;
        targetData[1].targetIdx = tmp;
        tmp = targetData[0].missionType;
        targetData[0].missionType = targetData[1].missionType;
        targetData[1].missionType = tmp;
        tmp = targetData[0].baseIdx;
        targetData[0].baseIdx = targetData[1].baseIdx;
        targetData[1].baseIdx = tmp;
        tmp = targetData[0].missionNum;
        targetData[0].missionNum = targetData[1].missionNum;
        targetData[1].missionNum = tmp;
        tmp = targetData[0].missionCode;
        targetData[0].missionCode = targetData[1].missionCode;
        targetData[1].missionCode = tmp;
        tmp = baseDist[0];
        baseDist[0] = baseDist[1];
        baseDist[1] = tmp;
    }
    if (targetData[0].missionType == MISSION_LANDING) {
        goto pickTargets;
    }
    stEscortAircraftSlot = -1;
    if (missionTable[targetData[0].missionNum].special < 0) {
        mapPlaneList[0].spec = (int16)(-missionTable[targetData[0].missionNum].special);
    }
    if (stEscortAircraftSlot == 0) {
        mapPlaneList[0].fuel = DEFAULT_FUEL;
    }
    for (item = 0; item < 2; item++) {
        strcpy(targetData[item].coord, getTargetCoordStr(targetData[item].targetIdx));
        if (targetData[item].targetIdx < FIRST_REAL_ITEM) {
            tmp = 0x7fff;
            for (subIdx = FIRST_REAL_ITEM; subIdx < mapObjTotal; subIdx++) {
                if ((targetObjectTable[subIdx].flags & (TARGETF_NEUTRAL | TARGETF_FRIENDLY)) == 0 && targetDistance(subIdx, targetData[item].targetIdx) < tmp && targetObjectTable[subIdx].placeIdx != 0) {
                    tmp = targetDistance(subIdx, targetData[item].targetIdx);
                    targetObjectTable[targetData[item].targetIdx].placeIdx = targetObjectTable[subIdx].placeIdx;
                }
            }
        }
    }
    targetData[0].distance = routeDistOffset >> 4;
setWaypoints:
    playerJetFinePosX = (uint32)(targetObjectTable[targetData[0].baseIdx].mapX) << WORLD_COORD_SHIFT;
    /* Flip y, scale it up, and subtract 1800 unless the base is a carrier.
     * Example: mapY 17088 -> 32768 - 17088 = 15680 -> 15680 << 5 = 501760 -> 501760 - 1800 = 499960 */
    playerJetFinePosY = ((MAP_SIZE - (int32)(targetObjectTable[targetData[0].baseIdx].mapY)) << WORLD_COORD_SHIFT) - (int32)((targetObjectTable[targetData[0].baseIdx].flags & TARGETF_CARRIER) ? 0 : 1800);
    waypoints[WAYPT_PRIMARY].mapX = targetObjectTable[targetData[0].targetIdx].mapX;
    waypoints[WAYPT_PRIMARY].mapY = targetObjectTable[targetData[0].targetIdx].mapY;
    waypoints[WAYPT_START].mapX = (uint16)((targetObjectTable[targetData[0].baseIdx].mapX / 2) + (waypoints[WAYPT_PRIMARY].mapX / 2));
    waypoints[WAYPT_START].mapY = (uint16)((targetObjectTable[targetData[0].baseIdx].mapY / 2) + (waypoints[WAYPT_PRIMARY].mapY / 2));
    waypoints[WAYPT_BASE].mapX = targetObjectTable[targetData[1].baseIdx].mapX;
    waypoints[WAYPT_BASE].mapY = targetObjectTable[targetData[1].baseIdx].mapY;
    waypoints[WAYPT_SECONDARY].mapX = targetObjectTable[targetData[1].targetIdx].mapX;
    waypoints[WAYPT_SECONDARY].mapY = targetObjectTable[targetData[1].targetIdx].mapY;
    if (missionPick == HISTORICAL_SCUD_BUSTING) {
        waypoints[WAYPT_SECONDARY].mapX = (uint16)(waypoints[WAYPT_SECONDARY].mapX + (rand() & 0x1000) - 0x800);
        waypoints[WAYPT_SECONDARY].mapY = (uint16)(waypoints[WAYPT_SECONDARY].mapY + (rand() & 0x1000) - 0x800);
    }
    if (targetData[0].missionCode & 0x10) {
        waypoints[WAYPT_PRIMARY].mapX = (uint16)(((waypoints[WAYPT_PRIMARY].mapX >> 0xa) << 0xa) + 0x200);
        waypoints[WAYPT_PRIMARY].mapY = (uint16)(((waypoints[WAYPT_PRIMARY].mapY >> 0xa) << 0xa) + 0x200);
    }
    for (item = 0; item < mapPlanesNumber - LANDING_BASE_AIRCRAFT; item++) {
        if ((mapPlaneList[item].flags & AIRCRAFTF_PATROL) != 0) {
            maxRange = (int16)((baseDist[0] / 4) * (4 - difficulty));
            if ((mapPlaneList[item].flags & AIRCRAFTF_AWACS) != 0) {
                maxRange = (int16)(baseDist[0] << 1);
            }
            do {
                curDist = randomBelow((uint16)(firstBaseIndex - FIRST_REAL_ITEM)) + FIRST_REAL_ITEM;
            } while ((targetObjectTable[curDist].flags & TARGETF_NEUTRAL) || rangeApprox((int16)(waypoints[WAYPT_START].mapX - targetObjectTable[curDist].mapX), (int16)(waypoints[WAYPT_START].mapY - targetObjectTable[curDist].mapY)) > (maxRange += 0x10));
            placePlaneAtObject(item, curDist);
            maxRange = 0x3000;
            homeAngle = computeBearing((int16)(targetObjectTable[targetData[0].baseIdx].mapX - mapPlaneList[item].mapX), (int16)(mapPlaneList[item].mapY - targetObjectTable[targetData[0].baseIdx].mapY));
            for (subIdx = 0; subIdx < 8; subIdx++) {
                waypointIdx = randomBelow(firstBaseIndex) + 1;
                if ((targetObjectTable[waypointIdx].flags & TARGETF_FRIENDLY) == 0) {
                    legBearing = computeBearing((int16)(targetObjectTable[waypointIdx].mapX - mapPlaneList[item].mapX), (int16)(mapPlaneList[item].mapY - targetObjectTable[waypointIdx].mapY));
                    if (abs((int16)(homeAngle - legBearing)) < maxRange) {
                        maxRange = (int16)abs((int16)(homeAngle - legBearing));
                        mapPlaneList[item].destIdx = waypointIdx;
                        break;
                    }
                }
            }
        }
        if (((mapPlaneList[item].flags & AIRCRAFTF_ESCORT) != 0) && (stEscortAircraftSlot != -1)) {
            placePlaneAtObject(item, escortStartSiteIndex);
            mapPlaneList[item].fuel = DEFAULT_FUEL;
        }
        if (item != 0) {
            curDist = 0;
            do {
                waypointIdx = randomBelow((uint16)(firstBaseIndex - FIRST_REAL_ITEM)) + FIRST_REAL_ITEM;
            } while ((((targetObjectTable[waypointIdx].flags & (TARGETF_AIRFIELD | TARGETF_AIRSTRIP)) != TARGETF_AIRFIELD) || (targetObjectTable[waypointIdx].aircraftCount != 0)) && curDist++ < 20);
            targetObjectTable[waypointIdx].aircraftType = mapPlaneList[item].spec;
            targetObjectTable[waypointIdx].aircraftCount = randomBelow((uint16)(theaterMapSaved + 1)) + 1;
        }
    }
    for (item = 0; item < threatObjCount; item++) {
        threatType = targetObjectTable[item].threatType;
        if ((threatType != 0) && (threatType != THREATTYPE_OTH)) {
            switch ((gameVars->isCampaignMission != 0) + randomBelow(5) + difficulty) {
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
            targetObjectTable[item].threatType = threatType;
            if (((targetObjectTable[item].flags & TARGETF_BOAT) != 0) && gameVars->isCampaignMission + difficulty + 2 < randomBelow(10)) {
                targetObjectTable[item].threatType = 0;
            }
        }
    }
    for (randIdx = 0; randIdx < MAP_GRID_SIZE; randIdx++) {
        for (gridY = 0; gridY < MAP_GRID_SIZE; gridY++) {
            if (((mapCellSides[randIdx][gridY] & MAPCELL_UNUSED) != 0) && randomBelow(5) >= difficulty) {
                mapCellSides[randIdx][gridY] = (uint8)(mapCellSides[randIdx][gridY] & ~MAPCELL_UNUSED);
            }
        }
    }
    commonInfo->weaponType[1] = PLAYERWEAPON_AMRAAM;
    commonInfo->weaponType[2] = PLAYERWEAPON_MAVERICK;
    commonInfo->weaponType[0] = PLAYERWEAPON_SIDEWINDER;
    if (gameVars->theater == THEATER_DESERT_STORM) {
        commonInfo->weaponType[1] = PLAYERWEAPON_SPARROW;
        if (missionPick != HISTORICAL_NONE) {
            commonInfo->weaponType[2] = historicalWeapon[missionPick];
        }
    }
    for (item = 0; item < 3; item++) {
        commonInfo->weaponCount[item] = playerWeapons[commonInfo->weaponType[item]].quantity;
    }
    dayBits = targetData[0].missionNum + targetData[1].missionNum;
    stNightMode = ((uint8)dayBits & 3) == 0;
    dayBits = (int16)((dayBits & 0xf) << 8);
    if ((targetData[0].missionType == MISSION_PHOTOGRAPH) || (targetData[1].missionType == MISSION_PHOTOGRAPH)) {
        stNightMode = 0;
    }
    if ((targetData[0].missionType == MISSION_LANDING) || (targetData[1].missionType == MISSION_LANDING)) {
        stNightMode = 1;
    }
    routeDistOffset = (int16)(routeDistOffset - ((dayBits + routeDistOffset) % 150));
}

int16 stFindOrPlaceTarget(int16 wx, int16 wy, int16 slot) {
    int16 objIdx;
    if ((placedTileResult = stFindNearestTileObject((int32)wx << WORLD_COORD_SHIFT, (MAP_SIZE - (int32)wy) << WORLD_COORD_SHIFT)) != NULL) {
        wx = (int16)(placedTileResult->x >> WORLD_COORD_SHIFT);
        wy = (int16)(MAP_SIZE - (placedTileResult->y >> WORLD_COORD_SHIFT));
        for (objIdx = FIRST_REAL_ITEM; objIdx < mapObjTotal; objIdx++) {
            if (wx == targetObjectTable[objIdx].mapX && wy == targetObjectTable[objIdx].mapY) return objIdx;
        }
        targetObjectTable[slot].mapX = wx;
        targetObjectTable[slot].mapY = wy;
        targetObjectTable[slot].objectIdx = placedTileResult->id + SHAPEF_REGION;
        return slot;
    }
    return -1;
}

/* Approximate distance between two entries of targetObjectTable */
int16 targetDistance(int16 idx1, int16 idx2) {
    return (int16)rangeApprox((int16)(targetObjectTable[idx1].mapX - targetObjectTable[idx2].mapX),
                              (int16)(targetObjectTable[idx1].mapY - targetObjectTable[idx2].mapY));
}

void placePlaneAtObject(int16 unit, int16 loc) {
    int16 planeType;
    planeType = mapPlaneList[unit].spec;
    mapPlaneList[unit].mapX = targetObjectTable[loc].mapX + 9;
    mapPlaneList[unit].mapY = targetObjectTable[loc].mapY - 12;
    mapPlaneList[unit].worldX = (int32)mapPlaneList[unit].mapX << WORLD_COORD_SHIFT;
    mapPlaneList[unit].worldY = (int32)mapPlaneList[unit].mapY << WORLD_COORD_SHIFT;
    mapPlaneList[unit].alt = targetObjectTable[loc].flags & TARGETF_CARRIER ? CARRIER_DECK_ALTITUDE + 12 : 12;
    mapPlaneList[unit].speed = aircraftTypes[planeType].maxSpeed;
    mapPlaneList[unit].heading = (int16)0xfc00;
    mapPlaneList[unit].pitch = 0;
    mapPlaneList[unit].bank = 0;
    mapPlaneList[unit].flags |= AIRCRAFTF_IN_USE | AIRCRAFTF_PRESENT | AIRCRAFTF_TAKEOFF;
    mapPlaneList[unit].destIdx = loc;
    mapPlaneList[unit].fuel = (uint16)(((int32)aircraftTypes[planeType].range << 0xd) / mapPlaneList[unit].speed);
}

/* Site types that mission generation can look up and replace. */
static bool unitTypeValid(int type) {
    return type >= 0 && type < UNIT_REMAP_COUNT &&
           unitTypeRemapTable[type].upgrade < UNIT_REMAP_COUNT &&
           unitTypeRemapTable[type].downgrade < UNIT_REMAP_COUNT;
}

/* The numbers in the file that are used as an index. Returns NULL, or what is wrong. */
static const char *checkWorld() {
    if ((uint8)mapFormatNumber >= MAX_REGION_SHAPES || (uint8)((uint16)mapFormatNumber >> 8) >= MAX_REGION_SHAPES) {
        return "Bad wreck shape in world file.";
    }
    for (int i = 0; i < mapObjTotal; i++) {
        const struct MapTarget *obj = &targetObjectTable[i];
        if ((uint8)obj->objectIdx >= MAX_REGION_SHAPES) return "Bad object shape in world file.";
        if (obj->placeIdx >= PLACE_NAME_COUNT) return "Bad place name in world file.";
        if (!unitTypeValid(obj->threatType)) return "Bad site type in world file.";
    }
    for (int i = 0; i < mapPlanesNumber; i++) {
        const struct Aircraft *unit = &mapPlaneList[i];
        if (unit->spec < 0 || unit->spec >= PLANE_TYPE_COUNT) return "Bad aircraft type in world file.";
        if (unit->destIdx < 0 || unit->destIdx >= mapObjTotal) return "Bad aircraft base in world file.";
    }
    for (int i = 0; i < OBJECT_KIND_COUNT; i++) {
        if ((unitSideTable[i] & UNITSIDE_KIND_MASK) >= TARGETKIND_COUNT) return "Bad target category in world file.";
    }
    for (int i = 0, length = 0; i < WORLD_BUFSZ; i++) {
        length = worldStrBuf[i] == 0 ? 0 : length + 1;
        if (length > MAX_WORLD_NAME) return "A name in the world file is too long.";
    }
    return NULL;
}

/* Clears the whole table first: the radar state isn't in the file, and the last mission can have had more entries. */
static bool loadTargetObjects(int count) {
    memset(targetObjectTable, 0, sizeof(targetObjectTable));
    for (int i = 0; i < count; i++) {
        struct WorldObject record;
        struct MapTarget *obj = &targetObjectTable[i];
        if (fileRead(&record, WORLDOBJECT_SIZE, 1, diskFilePtr) != 1) return false;
        obj->placeIdx = record.placeIdx;
        obj->mapX = record.mapX;
        obj->mapY = record.mapY;
        obj->threatType = record.threatType;
        obj->flags = record.flags;
        obj->aircraftType = record.aircraftType;
        obj->aircraftCount = record.aircraftCount;
        obj->objectIdx = record.objectIdx;
    }
    return true;
}

/* Returns NULL, or what is wrong with the file. */
const char *loadWorldFile(const char *filename) {
    static const char truncated[] = "World file is too short.";
    int nameIdx, i;
    int16 itemCount, flightCount;
    if ((diskFilePtr = openFile(filename, 0)) == NULL) return "Open Error on *.WLD";
    if (fileRead(&mapFormatNumber, 2, 1, diskFilePtr) != 1 ||
        fileRead(&itemCount, 2, 1, diskFilePtr) != 1 ||
        fileRead(&threatObjCount, 2, 1, diskFilePtr) != 1 ||
        fileRead(&firstBaseIndex, 2, 1, diskFilePtr) != 1) {
        closeFile(diskFilePtr);
        return truncated;
    }
    if (itemCount < 0 || itemCount > MAX_WORLD_OBJECTS ||
        threatObjCount < 0 || threatObjCount > itemCount ||
        firstBaseIndex <= FIRST_REAL_ITEM || firstBaseIndex >= itemCount) {
        closeFile(diskFilePtr);
        return "Bad object count in world file.";
    }
    mapObjTotal = itemCount;
    if (!loadTargetObjects(itemCount) || fileRead(&flightCount, 2, 1, diskFilePtr) != 1) {
        closeFile(diskFilePtr);
        return truncated;
    }
    if (flightCount < 0 || flightCount > MAX_FLIGHT_UNITS) {
        closeFile(diskFilePtr);
        return "Bad aircraft count in world file.";
    }
    mapPlanesNumber = flightCount;
    if (fileRead(mapPlaneList, FLIGHTUNIT_SIZE, flightCount, diskFilePtr) != (size_t)flightCount ||
        fileRead(unitSideTable, OBJECT_KIND_COUNT, 1, diskFilePtr) != 1 ||
        fileRead(worldUnitFlags, OBJECT_KIND_COUNT, 1, diskFilePtr) != 1 ||
        fileRead(objTargetKind, OBJECT_KIND_COUNT, 1, diskFilePtr) != 1 ||
        fileRead(mapCellSides, 1, MAP_CELL_COUNT, diskFilePtr) != MAP_CELL_COUNT) {
        closeFile(diskFilePtr);
        return truncated;
    }
    /* The names run to the end of the file and never fill the buffer. */
    memset(worldStrBuf, 0, WORLD_BUFSZ);
    fileRead(worldStrBuf, 1, WORLD_BUFSZ - 1, diskFilePtr);
    closeFile(diskFilePtr);
    placeNames[0] = worldStrBuf;
    nameIdx = 1;
    // iterate over the place name strings in the world data, find null bytes, build char pointer table
    for (i = 0; i < WORLD_BUFSZ - 1; i++) {
        if (worldStrBuf[i] == 0 && nameIdx < PLACE_NAME_COUNT) {
            placeNames[nameIdx++] = worldStrBuf + i + 1;
        }
    }
    while (nameIdx < PLACE_NAME_COUNT) placeNames[nameIdx++] = worldStrBuf + WORLD_BUFSZ - 1;
    return checkWorld();
}

char *getTargetCoordStr(int16 idx) {
    return formatGridRef(targetObjectTable[idx].mapX, targetObjectTable[idx].mapY);
}

char *formatGridRef(int16 wx, int16 wy) {
    int16 gridOffX, gridOffY;
    switch (gameVars->theater) {
    case THEATER_LIBYA:
        strcpy(gridRefStr, "TD00");
        gridOffX = 6;
        gridOffY = 4;
        break;
    case THEATER_PERSIAN_GULF:
        strcpy(gridRefStr, "JZ00");
        gridOffX = 0;
        gridOffY = 0;
        break;
    case THEATER_VIETNAM:
        strcpy(gridRefStr, "XV00");
        gridOffX = 0;
        gridOffY = 0;
        break;
    case THEATER_MIDDLE_EAST:
        strcpy(gridRefStr, "ES00");
        gridOffX = 0;
        gridOffY = 0;
        break;
    case THEATER_NORTH_CAPE:
        strcpy(gridRefStr, "WX00");
        gridOffX = 0;
        gridOffY = 0;
        break;
    case THEATER_CENTRAL_EUROPE:
        strcpy(gridRefStr, "CC00");
        gridOffX = 3;
        gridOffY = 5;
        break;
    case THEATER_DESERT_STORM:
        strcpy(gridRefStr, "HZ00");
        gridOffX = 0;
        gridOffY = 0;
        break;
    default:
        gridRefStr[0] = 0;
        return gridRefStr;
    }
    wx = (int16)((((wx >> WORLD_COORD_SHIFT) * 20) >> 0xa) + gridOffX);
    while (wx > 9) {
        wx -= 10;
        gridRefStr[0]++;
    }
    gridRefStr[2] += (int8)wx;
    wy = (int16)((((wy >> WORLD_COORD_SHIFT) * 20) >> 0xa) + gridOffY);
    while (wy > 9) {
        wy -= 10;
        gridRefStr[1]--;
    }
    gridRefStr[3] = (char)(gridRefStr[3] + (9 - (int8)wy));
    return gridRefStr;
}

void stBuildTargetLabel(int16 idx) {
    strcpy(stStringBuffer, placeNames[targetObjectTable[idx].objectIdx & OBJECT_ID_MASK]);
    if (strlen(placeNames[targetObjectTable[idx].placeIdx]) != 0) {
        if (strlen(placeNames[targetObjectTable[idx].objectIdx & OBJECT_ID_MASK]) != 0) {
            strcat(stStringBuffer, " at ");
        }
        strcat(stStringBuffer, placeNames[targetObjectTable[idx].placeIdx]);
    }
    if (strlen(stStringBuffer) > 30) {
        stStringBuffer[29] = '.';
        stStringBuffer[30] = 0;
    }
}
