// World hand-off tests (LINK_CORE + headless).
//
// START, EGAME and END use one copy of the world. This goes START -> EGAME -> END
// twice, with a smaller theater the second time, and checks that every program
// sees what the one before left, and that nothing of the first mission is left in
// the second.
#include "comm.h"
#include "const.h"
#include "egdata.h"
#include "egframe.h"
#include "endata.h"
#include "enworld.h"
#include "headless.h"
#include "stdata.h"
#include "struct.h"

extern int16 theaterMapSaved;
extern int enemyTargetBombedTotal;

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

bool setGamePath(const char *path);
const char *loadWorldFile(const char *filename);
void generateMission();
void resetMissionRuntimeState();
unsigned int countFlightRecords();
long calcMissionScore(int lastRecord);

namespace {

using Bytes = std::vector<uint8>;

const int SITE_KIND = 1;
const int UNUSED_KIND = 50;
const int NAME_COUNT = 40;
const int BASE_COUNT = 2;
const int PLANE_COUNT = 6;
const int WRECK_ON_LAND = 0x12;
const int WRECK_AT_SEA = 0x34;

struct Game game;
struct GameComm comm;

struct World {
    struct MapTarget objects[MAX_WORLD_OBJECTS];
    struct Aircraft planes[20];
    struct Target targets[2];
    struct Waypoint route[4];
    uint8 cells[MAP_GRID_SIZE][MAP_GRID_SIZE];
    uint8 sides[OBJECT_KIND_COUNT];
    std::vector<std::string> names;
};

void require(bool condition, const std::string &message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(1);
    }
}

void word(Bytes &data, int value) {
    data.push_back((uint8)(value & 0xff));
    data.push_back((uint8)((value >> 8) & 0xff));
}

int tileCentre(int tile) { return tile * 512 + 256; }

// The first three objects are the ones START fills in.
Bytes worldFile(int sites, int names) {
    Bytes data;
    const int firstBase = FIRST_REAL_ITEM + sites;
    data.push_back(WRECK_ON_LAND);
    data.push_back(WRECK_AT_SEA);
    word(data, firstBase + BASE_COUNT);
    word(data, firstBase);
    word(data, firstBase);
    for (int i = 0; i < firstBase + BASE_COUNT; i++) {
        const bool site = i >= FIRST_REAL_ITEM && i < firstBase;
        const int n = i - FIRST_REAL_ITEM;
        word(data, site ? 2 + n % 4 : 0);
        word(data, site ? tileCentre(11 + n % 5 * 10) : i >= firstBase ? tileCentre(16 + (i - firstBase) * 15) : 0);
        word(data, site ? tileCentre(11 + n / 5 * 10) : i >= firstBase ? tileCentre(2) : 0);
        word(data, site ? 4 : 0);
        word(data, i >= firstBase ? TARGETF_AIRFIELD | TARGETF_NEUTRAL : site ? TARGETF_AIRFIELD : 0);
        word(data, 0);
        word(data, 0);
        word(data, site ? SITE_KIND + n % 2 : 0);
    }
    word(data, PLANE_COUNT);
    for (int i = 0; i < PLANE_COUNT; i++) {
        struct Aircraft plane = {};
        plane.spec = 1;
        plane.flags = i < PLANE_COUNT - LANDING_BASE_AIRCRAFT ? AIRCRAFTF_IN_USE | AIRCRAFTF_PATROL : AIRCRAFTF_IN_USE;
        const uint8 *bytes = (const uint8 *)&plane;
        data.insert(data.end(), bytes, bytes + sizeof(plane));
    }
    for (int i = 0; i < OBJECT_KIND_COUNT; i++) data.push_back(TARGETKIND_BUILDING); // unitSideTable
    data.insert(data.end(), OBJECT_KIND_COUNT, 0);                                  // worldUnitFlags
    for (int i = 0; i < OBJECT_KIND_COUNT; i++) data.push_back(i == SITE_KIND ? 3 : i == SITE_KIND + 1 ? 0x16 : 0);
    data.insert(data.end(), MAP_CELL_COUNT, 0);
    for (int i = 0; i < names; i++) {
        const std::string name = "n" + std::to_string(i);
        data.insert(data.end(), name.begin(), name.end());
        data.push_back(0);
    }
    return data;
}

// One kind of target in every other tile, which START looks for with findNearestTileObject().
void buildTerrain() {
    static struct TileSceneObject tiles[2];
    std::memset(stTileObjectCounts, 0, sizeof(stTileObjectCounts));
    std::memset(gridRes3, 0, sizeof(gridRes3));
    std::memset(gridRes2, 0, sizeof(gridRes2));
    std::memset(gridRes1, 0, sizeof(gridRes1));
    std::memset(gridRes0, 0, sizeof(gridRes0));
    for (int i = 0; i < 2; i++) {
        tiles[i].shape = (uint8)(SITE_KIND + i);
        terrainTileStarts[2][i] = &tiles[i];
        stTileObjectCounts[2][i] = 1;
    }
    for (int i = 0; i < 16; i++) gridRes2[i] = (uint8)(i & 1);
}

World snapshot() {
    World world;
    std::memcpy(world.objects, targetObjectTable, sizeof(world.objects));
    std::memcpy(world.planes, mapPlaneList, sizeof(world.planes));
    std::memcpy(world.targets, targetData, sizeof(world.targets));
    std::memcpy(world.route, waypoints, sizeof(world.route));
    std::memcpy(world.cells, mapCellSides, sizeof(world.cells));
    std::memcpy(world.sides, unitSideTable, sizeof(world.sides));
    for (char *name : placeNames) world.names.push_back(name);
    return world;
}

void requireSame(const World &a, const World &b, const char *when) {
    require(std::memcmp(a.objects, b.objects, sizeof(a.objects)) == 0, std::string("the sites are the same ") + when);
    require(std::memcmp(a.planes, b.planes, sizeof(a.planes)) == 0, std::string("the aircraft are the same ") + when);
    require(std::memcmp(a.targets, b.targets, sizeof(a.targets)) == 0, std::string("the targets are the same ") + when);
    require(std::memcmp(a.route, b.route, sizeof(a.route)) == 0, std::string("the waypoints are the same ") + when);
    require(std::memcmp(a.cells, b.cells, sizeof(a.cells)) == 0, std::string("the map cells are the same ") + when);
    require(std::memcmp(a.sides, b.sides, sizeof(a.sides)) == 0, std::string("the kinds of units are the same ") + when);
    require(a.names == b.names, std::string("the names are the same ") + when);
}

// What START does for a mission. Checks that nothing of the last one is left.
World start(const char *file, int sites, int names) {
    const int count = FIRST_REAL_ITEM + sites + BASE_COUNT;
    require(loadWorldFile(file) == nullptr, std::string(file) + " loads");
    require(mapObjTotal == count && firstBaseIndex == count - BASE_COUNT && threatObjCount == firstBaseIndex &&
                mapPlanesNumber == PLANE_COUNT,
            "START sets the counts");
    for (int i = 0; i < MAX_WORLD_OBJECTS; i++) {
        const struct MapTarget &site = targetObjectTable[i];
        require(site.alertLevel == 0 && site.timer == 0, "every radar starts calm");
        require((site.flags & (TARGETF_DESTROYED | TARGETF_TRACKING)) == 0, "every site starts intact");
        static const struct MapTarget empty = {};
        require(i < count || std::memcmp(&site, &empty, sizeof(empty)) == 0, "the entries behind the last site are empty");
    }
    for (int i = 0; i < PLACE_NAME_COUNT; i++) {
        require(placeNames[i] == (i < names ? "n" + std::to_string(i) : std::string()), "the names are those of the file");
    }
    for (uint8 kills : worldUnitFlags) require(kills == 0, "no kills are left from the last mission");

    buildTerrain();
    difficulty = game.difficulty;
    theaterMapSaved = (int16)game.theater;
    missionPick = -1;
    srand(1);
    generateMission();
    require(stEscortAircraftSlot == -1, "no escort leader");
    return snapshot();
}

void egameStart(const World &planned) {
    resetMissionRuntimeState();
    loadMissionWorld();
    requireSame(planned, snapshot(), "when the flight starts");
    require(groundWreckageObjectShape[0] == WRECK_ON_LAND && waterWreckShape[0] == WRECK_AT_SEA,
            "the first word of the file has the wreck shapes");
    require(escortAircraftSlot == -1, "EGAME has no escort leader");
    const struct MapTarget &base = targetObjectTable[targetData[0].baseIdx];
    require(jetCoarsePosX == (int16)base.mapX && jetCoarsePosY == (int16)base.mapY, "the player starts at the home base");
    require(eventCount == 0, "the flight log starts empty");
}

int nonTargetSite() {
    int site = FIRST_REAL_ITEM;
    while (site == targetData[0].targetIdx || site == targetData[1].targetIdx) site++;
    return site;
}

void end(const World &flown, unsigned int events) {
    loadWorld();
    requireSame(flown, snapshot(), "in the debriefing");
    require(countFlightRecords() == events - 1, "END sees the events of this mission only");
}

} // namespace

int main() {
    test_headless_init();
    commonInfo = &comm;
    gameVars = &game;
    game.theater = THEATER_PERSIAN_GULF;
    game.difficulty = DIFFICULTY_VETERAN;

    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "f15se2-ex-world-handoff-tests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto write = [&](const char *name, const Bytes &data) {
        std::ofstream out(dir / name, std::ios::binary);
        out.write((const char *)data.data(), (std::streamsize)data.size());
    };
    const Bytes large = worldFile(25, NAME_COUNT);
    write("large.wld", large);
    write("small.wld", worldFile(10, 8));
    write("short.wld", Bytes(large.begin(), large.begin() + 300));
    require(setGamePath(dir.string().c_str()), "use the temporary directory");

    // First mission. Destroy a site, alarm the rest, and add a name like installTargetPhotoModels() does.
    egameStart(start("large.wld", 25, NAME_COUNT));
    const int hit = nonTargetSite();
    for (int i = 0; i < mapObjTotal; i++) {
        targetObjectTable[i].alertLevel = 200;
        targetObjectTable[i].timer = 7;
        targetObjectTable[i].flags |= TARGETF_TRACKING;
    }
    targetObjectTable[hit].flags |= TARGETF_DESTROYED;
    worldUnitFlags[UNUSED_KIND]++;
    mapPlaneList[1].alt = 2100;
    waypoints[WAYPT_BASE].mapX++;
    std::strcpy(placeNames[NAME_COUNT], "Target");
    unitSideTable[NAME_COUNT] = TARGETKIND_BRIDGE;
    logMissionEvent(EVENT_MISSION_START_END, 0);
    logMissionEvent(EVENT_UNARMED_TARGET_DESTROYED, (int16)hit);
    for (int i = 0; i < 20; i++) logMissionEvent(EVENT_TIMESTAMP, 0);
    logMissionEvent(EVENT_MISSION_START_END, 0);
    World flown = snapshot();
    // The names behind the added one still point into it. END makes the list again.
    for (int i = NAME_COUNT + 1; i < PLACE_NAME_COUNT; i++) flown.names[i].clear();
    end(flown, 23);
    require(targetObjectTable[hit].flags & TARGETF_DESTROYED, "END sees the destroyed site");
    require(std::strcmp(placeNames[NAME_COUNT], "Target") == 0, "END has the name that EGAME added");
    require(worldUnitFlags[UNUSED_KIND] == 1, "END has the kills");
    calcMissionScore(SCORE_ALL_EVENTS);
    require(enemyTargetBombedTotal == 1, "END counts the destroyed site");

    // A damaged file in between sends the player back to the menus, and the next file still loads.
    require(loadWorldFile("short.wld") != nullptr, "a damaged world is refused");

    egameStart(start("small.wld", 10, 8));
    logMissionEvent(EVENT_MISSION_START_END, 0);
    logMissionEvent(EVENT_MISSION_START_END, 0);
    end(snapshot(), 2);
    calcMissionScore(SCORE_ALL_EVENTS);
    require(enemyTargetBombedTotal == 0, "the second mission has no kills");

    std::filesystem::remove_all(dir);
    std::cout << "world_handoff_behavior_tests passed\n";
    return 0;
}
