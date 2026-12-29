// Utility behavior tests (LINK_CORE — exercises the real game code).
//
// Scope: deterministic, side-effect-free helper logic — terrain LOD scaling,
// DOS 15-bit rand scaling, integer formatting, debrief map/scoring math.
// (rangeApprox/computeBearing/clampRange are covered by start_behavior_tests.)

#include "endata.h"    /* pulls struct.h, comm.h, endtypes.h */

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <tuple>

extern uint16 cursorTipPosX, cursorTipPosY;
extern int enemyPlanesDowned, ownPlanesDowned, enemyStructuresLost, ownStructuresLost;
extern int primaryHits, secondaryGoalBombed, enemyTargetBombedTotal, ownTargetBombedTotal;
extern int16 randomBelow(uint16 limit);
extern uint32 stScaleCoordToLod(int16 level, uint32 coord);
extern void seedRandom();
extern int getTimeOfDay(void);
extern void formatLong(int32 value, char *buf);
extern void formatInt(int16 value, char *buf);
extern void replaceExtension(char *dst, const char *src);
extern char *formatFlightTime(int timeValue, char *buffer);
extern int cellXToScreen(unsigned char mapCell);
extern int cellYToScreen(unsigned char mapCell);
extern void findEndTerritory(void);
extern int isCursorOnItem(const MenuItem *p);
extern long calcMissionScore(int lastRecord);
extern void recordMissionResult(int32 score);

namespace {

enum UtilityConstant : int {
    kRandomScaleShift = 15,
    kOneGameHourTicks = 1800,
    kOneGameMinuteTicks = 30,
    // calcMissionScore weights (byte-identical to the debrief scorer).
    kMaxScoredWeaponCount = 15,
    kScoreAirFactor = 25,
    kScoreSamFactor = 50,
    kScoreGroundFactor = 20,
    kScorePrimaryFactor = 200,
    kScoreSecondaryFactor = 100,
    kScoreEjectNum = 3,
    kScoreEjectDen = 4,
    kGroundClearX = 0x20,
    kGroundClearY = 0x30,
    kGroundBlockedX = 0x40,
    kGroundBlockedY = 0x40,
    // findEndTerritory world-grid lookup.
    kWorldGridShift = 11,
    kMissionResultMask = 3,
    kMissionGridX = 5,
    kMissionGridY = 6,
    kMissionGridFlags = 0x86,
};

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(1);
    }
}

/* Zero the debrief globals calcMissionScore / findEndTerritory read. */
void resetDebriefState(struct GameComm &comm, struct Game &game) {
    std::memset(&comm, 0, sizeof(comm));
    std::memset(&game, 0, sizeof(game));
    std::memset(missionTrackRecords, 0, sizeof(missionTrackRecords));
    std::memset(unitSideTable, 0, sizeof(unitSideTable));
    std::memset(targetObjectTable, 0, sizeof(targetObjectTable));
    std::memset(mapCellSides, 0, sizeof(mapCellSides));
    aircraftTypes[6].radarType = 0;
    commonInfo = &comm;
    gameVars = &game;
    endSide = 0;
    cursorTipPosX = 0;
    cursorTipPosY = 0;
}

} // namespace

int main() {
    // --- terrain LOD coordinate scaling -------------------------------------
    for (auto [level, coord, expected] : {std::tuple{4, 0x10000u, 0x400u},
                                          std::tuple{3, 0x10000u, 0x1000u},
                                          std::tuple{2, 0x10000u, 0x4000u},
                                          std::tuple{1, 0x10000u, 0x10000u},
                                          std::tuple{0, 0x10000u, 0x20000u},
                                          std::tuple{-1, 0x1234u, 0x2468u}}) {
        require(stScaleCoordToLod(level, coord) == expected,
                "scaleCoordByLevel matches original terrain LOD shifts");
    }

    // --- DOS 15-bit rand scaling --------------------------------------------
    for (int maxVal : {100, 2000, 1}) {
        std::srand(1234);
        const int hostRand = std::rand() & 0x7fff;
        std::srand(1234);
        const int scaled = randomBelow(static_cast<uint16>(maxVal));
        require(scaled == static_cast<int>((static_cast<long>(hostRand) * maxVal) >> kRandomScaleShift),
                "randMul scales the DOS 15-bit rand output");
        require(scaled >= 0 && scaled <= maxVal, "randMul result stays in range");
    }

    // seedRandom seeds libc rand from getTimeOfDay (wall-clock, 1s resolution).
    {
        const int before = getTimeOfDay();
        seedRandom();
        const int viaHelper = std::rand();
        if (before == getTimeOfDay()) { /* no 1s tick crossed mid-check */
            std::srand(before);
            require(viaHelper == std::rand(),
                    "seedRandom seeds libc rand from the getTimeOfDay source");
        }
    }

    // --- integer formatting --------------------------------------------------
    char buf[32];
    formatInt(0, buf);
    require(std::strcmp(buf, "0") == 0, "my_itoa formats zero");
    formatInt(123, buf);
    require(std::strcmp(buf, "123") == 0, "my_itoa formats small positive values");
    formatInt(1234, buf);
    require(std::strcmp(buf, "1,234") == 0, "my_itoa inserts thousands comma");
    formatInt(-1234, buf);
    require(std::strcmp(buf, "-1,234") == 0, "my_itoa preserves negative sign");

    formatLong(99999, buf);
    require(std::strcmp(buf, "99,999") == 0, "my_ltoa formats five digits with comma");
    formatLong(-42, buf);
    require(std::strcmp(buf, "-42") == 0, "my_ltoa formats negative values");

    // --- file extensions ------------------------------------------------------
    char filenameWithDot[] = "IRAN.XXX";
    replaceExtension(filenameWithDot, ".3D3");
    require(std::strcmp(filenameWithDot, "IRAN.3D3") == 0,
            "replaceExtension replaces from the first dot");
    char filenameWithoutDot[12] = "DESERT";
    replaceExtension(filenameWithoutDot, ".3dG");
    require(std::strcmp(filenameWithoutDot, "DESERT.3dG") == 0,
            "replaceExtension appends when no dot is present");
    char filenameStartingDot[] = ".OLD";
    replaceExtension(filenameStartingDot, ".3dT");
    require(std::strcmp(filenameStartingDot, ".3dT") == 0,
            "egReplaceExtension handles filenames that start at the extension");

    // --- debrief flight-time clock (night/day inference from target block) ---
    char timeBuf[16];
    std::memset(&targetData, 0, sizeof(targetData));
    require(formatFlightTime(0, timeBuf) == timeBuf, "formatFlightTime returns its caller buffer");
    require(std::strcmp(timeBuf, "20:00:00") == 0,
            "formatFlightTime infers night clock when low target misc bits are zero");

    std::memset(&targetData, 0, sizeof(targetData));
    targetData[0].missionType = 1;
    formatFlightTime(kOneGameHourTicks + kOneGameMinuteTicks, timeBuf);
    require(std::strcmp(timeBuf, "11:01:00") == 0,
            "formatFlightTime forces day clock for target type 1");

    std::memset(&targetData, 0, sizeof(targetData));
    targetData[1].missionType = 4;
    formatFlightTime(2, timeBuf);
    require(std::strcmp(timeBuf, "20:00:04") == 0,
            "formatFlightTime forces night clock for target type 4");

    std::memset(&targetData, 0, sizeof(targetData));
    targetData[0].missionNum = 3;
    targetData[1].missionNum = 2;
    formatFlightTime(0, timeBuf);
    require(std::strcmp(timeBuf, "10:42:40") == 0,
            "formatFlightTime adds the low-nibble target time offset");

    // --- map coordinate scaling ---------------------------------------------
    for (unsigned char coord : {static_cast<unsigned char>(0), static_cast<unsigned char>(1),
                                static_cast<unsigned char>(127), static_cast<unsigned char>(255)}) {
        require(cellXToScreen(coord) == ((static_cast<unsigned int>(coord) << 7) / MAP_SCALE_X),
                "mapToScreenX preserves original integer scaling");
        require(cellYToScreen(coord) == ((static_cast<unsigned int>(coord) << 7) / MAP_SCALE_Y),
                "mapToScreenY preserves original integer scaling");
    }

    struct GameComm comm;
    struct Game game;

    // --- findEndTerritory: 16-column world-grid lookup + low-bit mask ----
    resetDebriefState(comm, game);
    comm.mapX = kMissionGridX << kWorldGridShift;
    comm.mapY = kMissionGridY << kWorldGridShift;
    mapCellSides[kMissionGridY][kMissionGridX] = kMissionGridFlags;
    findEndTerritory();
    require(endSide == (kMissionGridFlags & kMissionResultMask),
            "computeMissionResult preserves the world-grid lookup and low-bit mask");

    // --- isCursorOnItem: inclusive hit rectangle ------------------------------
    resetDebriefState(comm, game);
    MenuItem hitItem = {};
    hitItem.hitX1 = 30;
    hitItem.hitX2 = 50;
    hitItem.hitY1 = 20;
    hitItem.hitY2 = 40;
    cursorTipPosX = 42;
    cursorTipPosY = 27;
    require(isCursorOnItem(&hitItem) == 1, "isPointInRect includes points inside the rectangle");
    cursorTipPosX = 75;
    require(isCursorOnItem(&hitItem) == 0, "isPointInRect rejects points outside the rectangle");

    // --- calcMissionScore: counters, weapon cap, waypoint scale, eject penalty
    resetDebriefState(comm, game);
    comm.weaponCount[0] = 20;
    comm.landingType = LANDING_EJECTED;
    game.difficulty = 2;
    missionTrackRecords[0].type = EVENT_RESUPPLIED;
    missionTrackRecords[1].type = EVENT_TARGET_DESTROYED | STATUS_PRIMARY_HIT;
    missionTrackRecords[2].type = EVENT_TARGET_DESTROYED;
    missionTrackRecords[2].arg = 4;
    missionTrackRecords[3].type = EVENT_UNARMED_TARGET_DESTROYED;
    missionTrackRecords[3].arg = 5;
    targetObjectTable[5].objectIdx = 9;
    unitSideTable[9] = 0x40;
    missionTrackRecords[4].type = EVENT_AIRCRAFT_SHOT_DOWN;
    missionTrackRecords[4].arg = 6;
    aircraftTypes[6].radarType = -1;
    missionTrackRecords[5].type = EVENT_AIRCRAFT_SHOT_DOWN | STATUS_SECONDARY_HIT;
    missionTrackRecords[6].type = EVENT_OBJECT_DESTROYED;
    missionTrackRecords[6].mapCellX = static_cast<uint8>(kGroundClearX);
    missionTrackRecords[6].mapCellY = static_cast<uint8>(kGroundClearY);
    missionTrackRecords[7].type = EVENT_OBJECT_DESTROYED;
    missionTrackRecords[7].mapCellX = static_cast<uint8>(kGroundBlockedX);
    missionTrackRecords[7].mapCellY = static_cast<uint8>(kGroundBlockedY);
    mapCellSides[kGroundBlockedY >> 4][kGroundBlockedX >> 4] = 1;
    missionTrackRecords[8].type = EVENT_MISSION_START_END;
    const long rawScore =
        ((2 - 1 * 2) * kMaxScoredWeaponCount * kScoreAirFactor) +
        ((1 - 1 * 2) * (game.difficulty + 1) * kScoreSamFactor) +
        ((1 - 1 * 2) * kMaxScoredWeaponCount * kScoreGroundFactor) +
        (kMaxScoredWeaponCount * kScorePrimaryFactor) +
        (kMaxScoredWeaponCount * kScoreSecondaryFactor);
    const long waypointScaled = rawScore * 2 / 3;
    require(calcMissionScore(8) == waypointScaled * kScoreEjectNum / kScoreEjectDen,
            "calcMissionScore preserves counters, weapon cap, waypoint scale, and eject penalty");
    require(primaryHits == 1 && secondaryGoalBombed == 1 && enemyTargetBombedTotal == 2 && ownTargetBombedTotal == 1 &&
                enemyPlanesDowned == 1 && ownPlanesDowned == 1 && enemyStructuresLost == 1 && ownStructuresLost == 1,
            "calcMissionScore updates the debrief hit/miss counters");

    resetDebriefState(comm, game);
    comm.weaponCount[0] = 1;
    comm.landingType = LANDING_CRASHED;
    missionTrackRecords[0].type = EVENT_TARGET_DESTROYED;
    missionTrackRecords[0].arg = 3;
    targetObjectTable[3].objectIdx = 9;
    unitSideTable[9] = 0x40;
    missionTrackRecords[1].type = EVENT_MISSION_START_END;
    require(calcMissionScore(1) == 0, "calcMissionScore floors negative ejected scores before crash penalty");

    resetDebriefState(comm, game);
    comm.weaponCount[0] = 2;
    game.difficulty = 0;
    missionTrackRecords[0].type = EVENT_TARGET_DESTROYED | STATUS_SECONDARY_HIT;
    missionTrackRecords[1].type = EVENT_TARGET_DESTROYED;
    missionTrackRecords[1].arg = 1;
    targetObjectTable[1].flags = TARGETF_FRIENDLY;
    missionTrackRecords[2].type = EVENT_AIRCRAFT_SHOT_DOWN;
    missionTrackRecords[2].arg = 2;
    aircraftTypes[2].radarType = 0;
    missionTrackRecords[3].type = EVENT_OBJECT_DESTROYED | STATUS_SECONDARY_HIT;
    missionTrackRecords[4].type = EVENT_OBJECT_DESTROYED;
    missionTrackRecords[4].arg = 4;
    unitSideTable[4] = 0x40;
    calcMissionScore(4);
    require(secondaryGoalBombed == 1 && enemyTargetBombedTotal == 1 && ownTargetBombedTotal == 1 && enemyPlanesDowned == 1 &&
                enemyStructuresLost == 1 && ownStructuresLost == 1,
            "calcMissionScore preserves secondary/slot-miss/normal-SAM/ground-miss classifications");

    // --- recordMissionResult: pilot record and end of career -------------------
    resetDebriefState(comm, game);
    comm.landingType = LANDING_SAFE;
    game.bestScore = 500;
    game.totalScore = 1000;
    recordMissionResult(300);
    require(game.bestScore == 500 && game.totalScore == 1300 && game.missionScore == 300,
            "a lower score adds to the total but keeps the best score");
    recordMissionResult(800);
    require(game.bestScore == 800 && game.totalScore == 2100, "a higher score becomes the best score");
    recordMissionResult(-200);
    require(game.bestScore == 800, "a negative score does not replace the best score");
    require(game.totalScore == 1900, "a negative score is taken off the total");
    require(game.careerState == 0 && game.timesEjected == 0, "a safe landing continues the career");

    resetDebriefState(comm, game);
    comm.trainingFlag = 1;
    comm.landingType = LANDING_CRASHED;
    game.bestScore = 500;
    game.totalScore = 1000;
    game.missionScore = 7;
    recordMissionResult(800);
    require(game.bestScore == 500 && game.totalScore == 1000 && game.missionScore == 0 &&
                game.careerState == 0,
            "a training mission leaves the pilot's record alone");

    resetDebriefState(comm, game);
    comm.landingType = LANDING_CRASHED;
    recordMissionResult(100);
    require(game.careerState == 2, "a crash ends the career");

    resetDebriefState(comm, game);
    comm.landingType = LANDING_EJECTED;
    comm.missionOutcome = 1;
    recordMissionResult(100);
    require(game.timesEjected == 0 && game.careerState == 0, "a bailout with missionOutcome set is not counted");
    comm.missionOutcome = 0;
    recordMissionResult(100);
    recordMissionResult(100);
    require(game.timesEjected == 2 && game.careerState == 0, "two counted bailouts continue the career");
    recordMissionResult(100);
    require(game.timesEjected == 3 && game.careerState == 1, "the third counted bailout ends the career");

    std::cout << "utility_behavior_tests passed\n";
    return 0;
}
