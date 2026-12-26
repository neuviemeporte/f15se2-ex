// START mission generator tests (LINK_CORE + headless).
//
// Builds a small world in memory (no game files needed), runs the real
// runGenerator() over many random seeds and checks the rules every generated
// mission has to follow. Expected values come from upstream/main's stgen.c and
// the mission tables, except where a case says it covers a port divergence.
#include "comm.h"
#include "const.h"
#include "headless.h"
#include "inttype.h"
#include "stdata.h"
#include "stgen.h"
#include "struct.h"

#include <cstdlib>
#include <cstring>
#include <iostream>

void runGenerator();
int16 itemDistance(int16 idx1, int16 idx2);
int16 calcBearing(int16 dx, int16 dy);
char *formatGridRef(int16 wx, int16 wy, int16 theater);

namespace {

const int SEEDS = 200;

const int THEATER = 1;

// Map units between terrain tile centres.
const int TILE_SIZE = 512;

const int SITES_PER_SIDE = 5;
const int FIRST_BASE = FIRST_REAL_ITEM + SITES_PER_SIDE * SITES_PER_SIDE;
const int BASE_COUNT = 3;
const int ITEM_COUNT = FIRST_BASE + BASE_COUNT;

// The generator never touches the last four flight units.
const int PATROL_COUNT = 6;
const int FLIGHT_COUNT = PATROL_COUNT + 4;

// worldObjects[].targetFlags
const int FLAG_HOSTS_PATROLS = 0x1;
const int FLAG_OPTIONAL_DEFENSE = 0x8;
const int FLAG_AIRBASE = 0x101;
const int FLAG_CARRIER = 0x601;

const int FLIGHT_PATROL = 0x80;

const int GRID_RADAR = 0x10;

const int EMPTY_TILE = 4;
const int TILE_KINDS = 4;
// objectTypeTable values for the four kinds of target, which repeat 2x2 over the
// map. Type 1 offers landings, which are only allowed as the secondary objective.
const int targetTypes[TILE_KINDS] = {1, 3, 0x16, 0x10};

// unitTypeRemapTable[4]
const int DEFENSE = 4;
const int DEFENSE_UPGRADED = 6;
const int DEFENSE_DOWNGRADED = 2;
const int DEFENSE_FIXED = 21;

struct Game game;
struct GameComm comm;
int currentSeed;

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << " (seed " << currentSeed << ")\n";
        std::exit(1);
    }
}

int tileCentre(int tile) { return tile * TILE_SIZE + TILE_SIZE / 2; }

void buildTerrain() {
    static struct TerrainTile tiles[TILE_KINDS];

    std::memset(terrainTileCounts, 0, 5 * sizeof(terrainTileCounts[0]));
    std::memset(gridBuf2, 0, 0x100);
    std::memset(gridBuf3, 0, 0x200);
    std::memset(gridBuf4, 0, 0x200);
    std::memset(gridBuf5, 0, 0x200);
    std::memset(terrainGrid, 0, sizeof(terrainGrid));
    std::memset(objectTypeTable, 0, BUF7SIZE);

    for (int kind = 0; kind < TILE_KINDS; kind++) {
        tiles[kind] = {};
        tiles[kind].idx = (uint8)(kind + 1);
        terrainTilePtrs[2].entries[kind] = &tiles[kind];
        terrainTileCounts[2].entries[kind] = 1;
        objectTypeTable[kind + 1] = (char)targetTypes[kind];
    }
    for (int row = 0; row < 4; row++) {
        for (int col = 0; col < 4; col++) {
            gridBuf3[col + row * 4] = (uint8)((col & 1) + (row & 1) * 2);
            gridBuf3[16 + col + row * 4] = EMPTY_TILE;
        }
    }
}

void buildWorld(int seed, int difficulty, bool campaign, bool basesInSouth) {
    static char siteName[] = "Depot";

    currentSeed = seed;
    game = {};
    comm = {};
    gameData = &game;
    commData = &comm;
    game.theater = THEATER;
    game.difficulty = (int16)difficulty;
    game.isCampaignMission = campaign;
    difficultySaved = difficulty;
    theaterSaved = THEATER;
    missionPick = -1;
    nightMissionFlag = -1;
    std::memset(targets, 0, 2 * sizeof(targets[0]));

    buildTerrain();
    for (int i = 0; i < BUF7SIZE; i++) {
        wldOffsets[i] = siteName;
    }

    readItemSize = ITEM_COUNT;
    worldObjectCount = FIRST_BASE;
    groundUnitCount = FIRST_BASE;
    std::memset(worldObjects, 0, ITEM_COUNT * WORLDOBJECT_SIZE);
    for (int i = FIRST_REAL_ITEM; i < FIRST_BASE; i++) {
        const int col = (i - FIRST_REAL_ITEM) % SITES_PER_SIDE;
        const int row = (i - FIRST_REAL_ITEM) / SITES_PER_SIDE;
        worldObjects[i].x_coord = (uint16)tileCentre(11 + col * 10);
        worldObjects[i].y_coord = (uint16)tileCentre(11 + row * 10);
        worldObjects[i].unitRef = (uint16)i;
        worldObjects[i].unitType = DEFENSE;
        worldObjects[i].targetFlags = FLAG_HOSTS_PATROLS;
        worldObjects[i].objectIdx = 1 + ((11 + col * 10) & 1) + ((11 + row * 10) & 1) * 2;
    }
    for (int i = FIRST_BASE; i < ITEM_COUNT; i++) {
        worldObjects[i].x_coord = (uint16)tileCentre(16 + (i - FIRST_BASE) * 15);
        worldObjects[i].y_coord = (uint16)tileCentre(basesInSouth ? 61 : 2);
        worldObjects[i].targetFlags = FLAG_AIRBASE;
    }

    flightUnitCount = FLIGHT_COUNT;
    std::memset(flightUnits, 0, FLIGHT_COUNT * FLIGHTUNIT_SIZE);
    for (int i = 0; i < PATROL_COUNT; i++) {
        flightUnits[i].planeType = 1;
        flightUnits[i].flags = FLIGHT_PATROL;
    }
    srand(seed);
}

void requireValidTargets() {
    for (int i = 0; i < 2; i++) {
        const struct Target &target = targets[i];
        require(target.targetIdx >= 1 && target.targetIdx < FIRST_BASE,
                "a target is one of the sites on the map");
        const struct WorldObject &site = worldObjects[target.targetIdx];
        const struct MissionTableEntry &mission = missionTable[target.missionNum];
        require(target.missionType == mission.theaterMask &&
                    objectTypeTable[site.objectIdx & 0x7f] == mission.tensionMask,
                "the mission is one that suits the kind of target");
        const int completion = mission.missionType + (mission.objectFlag > 0 ? mission.objectFlag << 8 : 0);
        require(target.missionCode == completion, "the completion code comes from the mission table");
    }
    require(targets[0].targetIdx != targets[1].targetIdx, "the two targets are different sites");
    require((itemDistance(targets[0].targetIdx, targets[1].targetIdx) >> 6) <= 200,
            "the two targets are within reach of each other");
}

bool usesAirbase(const struct Target &target) {
    return target.baseIdx >= FIRST_BASE && target.baseIdx < ITEM_COUNT;
}

void testTargets() {
    bool sawMapSite = false;
    bool sawPlacedSite = false;
    for (int seed = 0; seed < SEEDS; seed++) {
        buildWorld(seed, seed & 3, (seed & 4) != 0, (seed & 8) != 0);
        runGenerator();
        requireValidTargets();

        require(worldObjects[targets[0].targetIdx].objectIdx != worldObjects[targets[1].targetIdx].objectIdx,
                "the two targets are different kinds of site");
        require(usesAirbase(targets[0]) && usesAirbase(targets[1]), "the mission starts and ends at an airbase");
        require(targets[0].missionType != 4, "a landing is never the primary objective");
        for (int i = 0; i < 2; i++) {
            const struct WorldObject &site = worldObjects[targets[i].targetIdx];
            require(std::strcmp(targets[i].coord, formatGridRef(site.x_coord, site.y_coord, THEATER)) == 0,
                    "the briefing shows the target's grid reference");
            if (targets[i].targetIdx >= FIRST_REAL_ITEM) {
                sawMapSite = true;
                continue;
            }
            sawPlacedSite = true;
            int nearest = 0x7fff;
            for (int j = FIRST_REAL_ITEM; j < FIRST_BASE; j++) {
                const int dist = itemDistance((int16)j, targets[i].targetIdx);
                if (dist < nearest) nearest = dist;
            }
            require(site.unitRef >= FIRST_REAL_ITEM && site.unitRef < FIRST_BASE &&
                        itemDistance((int16)site.unitRef, targets[i].targetIdx) == nearest,
                    "an unnamed target is named after the nearest site");
        }

        const struct WorldObject &base = worldObjects[targets[0].baseIdx];
        require(baseXPrecise == (uint32)base.x_coord << WORLD_COORD_SHIFT &&
                    baseYPrecise == ((uint32)(0x8000 - base.y_coord) << WORLD_COORD_SHIFT) - 0x708,
                "the player starts at the end of the home runway");
    }
    require(sawMapSite && sawPlacedSite, "both named and unnamed sites are used as targets");
}

// Port divergence: upstream leaves the base unset when none is in range of a target,
// which puts it in the corner of the map.
void testBaseOutOfRange() {
    for (int seed = 0; seed < SEEDS; seed++) {
        buildWorld(seed, seed & 3, false, false);
        readItemSize = FIRST_BASE + 1;
        worldObjects[FIRST_BASE].x_coord = (uint16)tileCentre(2);
        worldObjects[FIRST_BASE].targetFlags = FLAG_CARRIER;
        runGenerator();
        requireValidTargets();
        require(targets[0].baseIdx == FIRST_BASE && targets[1].baseIdx == FIRST_BASE,
                "a target out of range of every base shares the other target's base");
    }
}

void testNightAndWeapons() {
    int night = 0;
    for (int seed = 0; seed < SEEDS; seed++) {
        buildWorld(seed, 1, false, false);
        runGenerator();

        bool expected = ((targets[0].missionNum + targets[1].missionNum) & 3) == 0;
        if (targets[0].missionType == 1 || targets[1].missionType == 1) expected = false;
        if (targets[0].missionType == 4 || targets[1].missionType == 4) expected = true;
        require(nightMissionFlag == (expected ? 1 : 0),
                "photo missions are flown by day and landings by night");
        night += nightMissionFlag;

        require(comm.weaponType[0] == 0 && comm.weaponType[1] == 1 && comm.weaponType[2] == 5,
                "the default load is Sidewinder, AMRAAM and Maverick");
        for (int i = 0; i < 3; i++) {
            require(comm.weaponCount[i] == weaponLoadouts[comm.weaponType[i]].qty,
                    "every weapon station is filled");
        }
    }
    require(night > 0 && night < SEEDS, "both day and night missions are generated");
}

int bearingToBase(const struct FlightUnit &patrol) {
    const struct WorldObject &base = worldObjects[targets[0].baseIdx];
    return calcBearing((int16)(base.x_coord - patrol.x), (int16)(patrol.y - base.y_coord));
}

struct PatrolCount {
    int sent;    // got a waypoint towards the player's base
    int crossed; // of those, waypoint and base are on opposite sides of due north/south
};

PatrolCount countPatrols(bool basesInSouth) {
    PatrolCount count = {};
    for (int seed = 0; seed < SEEDS; seed++) {
        buildWorld(seed, 1, false, basesInSouth);
        runGenerator();
        for (int i = 0; i < PATROL_COUNT; i++) {
            const struct FlightUnit &patrol = flightUnits[i];
            const struct WorldObject &waypoint = worldObjects[patrol.waypointIdx];
            require(patrol.waypointIdx >= 1 && patrol.waypointIdx <= worldObjectCount,
                    "a patrol flies to a site on the map");
            require(patrol.altitude == 12 && patrol.maxSpeed == planes[1].maxSpeed && patrol.fuel > 0,
                    "a patrol starts on the ground, fuelled");
            if (patrol.x == waypoint.x_coord + 9 && patrol.y == waypoint.y_coord - 12) {
                continue; // no waypoint, it stays over its own site
            }
            count.sent++;
            const int bearing = calcBearing((int16)(waypoint.x_coord - patrol.x),
                                            (int16)(patrol.y - waypoint.y_coord));
            const int baseBearing = bearingToBase(patrol);
            count.crossed += (bearing < 0) != (baseBearing < 0);
            require(abs((int16)(bearing - baseBearing)) < 0x3000,
                    "a patrol's waypoint lies in the direction of the player's base");
        }
    }
    return count;
}

void testPatrolWaypoints() {
    const PatrolCount north = countPatrols(false);
    const PatrolCount south = countPatrols(true);
    std::cout << "patrols sent towards the base (across the meridian): north " << north.sent << " ("
              << north.crossed << "), south " << south.sent << " (" << south.crossed << ")" << std::endl;
    require(north.sent > SEEDS * PATROL_COUNT / 2, "most patrols head towards the base");
    require(north.crossed > north.sent / 10, "a waypoint can be on either side of a base in the north");
    require(south.crossed > south.sent / 10, "a waypoint can be on either side of a base in the south");
}

struct DefenseCount {
    int same, upgraded, downgraded, removed;
};

DefenseCount countDefenses(int difficulty, bool campaign, int flags) {
    DefenseCount count = {};
    for (int seed = 0; seed < SEEDS; seed++) {
        buildWorld(seed, difficulty, campaign, false);
        for (int i = FIRST_REAL_ITEM; i < FIRST_BASE; i++) {
            worldObjects[i].targetFlags |= flags;
        }
        worldObjects[FIRST_REAL_ITEM].unitType = DEFENSE_FIXED;
        worldObjects[FIRST_REAL_ITEM].targetFlags = 0;
        worldObjects[FIRST_REAL_ITEM + 1].unitType = 0;
        runGenerator();
        require(worldObjects[FIRST_REAL_ITEM].unitType == DEFENSE_FIXED &&
                    worldObjects[FIRST_REAL_ITEM + 1].unitType == 0,
                "airbases and undefended sites are left alone");
        for (int i = FIRST_REAL_ITEM + 2; i < FIRST_BASE; i++) {
            switch (worldObjects[i].unitType) {
            case DEFENSE: count.same++; break;
            case DEFENSE_UPGRADED: count.upgraded++; break;
            case DEFENSE_DOWNGRADED: count.downgraded++; break;
            case 0: count.removed++; break;
            default: require(false, "a defense only moves one step");
            }
        }
    }
    return count;
}

void testDefensesFollowDifficulty() {
    const DefenseCount easy = countDefenses(0, false, 0);
    require(easy.downgraded > 0 && easy.same > 0 && easy.upgraded == 0 && easy.removed == 0,
            "the easiest missions only weaken defenses");
    const DefenseCount hard = countDefenses(3, true, 0);
    require(hard.upgraded > 0 && hard.same > 0 && hard.downgraded == 0 && hard.removed == 0,
            "the hardest campaign missions only strengthen defenses");
    const DefenseCount easyOptional = countDefenses(0, false, FLAG_OPTIONAL_DEFENSE);
    const DefenseCount hardOptional = countDefenses(3, true, FLAG_OPTIONAL_DEFENSE);
    require(hardOptional.removed > 0 && easyOptional.removed > hardOptional.removed,
            "more optional defenses are missing on easy missions");
}

int radarsLeft(int difficulty) {
    int left = 0;
    for (int seed = 0; seed < SEEDS; seed++) {
        buildWorld(seed, difficulty, false, false);
        for (int i = 0; i < 256; i++) {
            terrainGrid[i] = (char)(GRID_RADAR | 0x20);
        }
        runGenerator();
        for (int i = 0; i < 256; i++) {
            require((terrainGrid[i] & ~GRID_RADAR) == 0x20, "only the radar flag is changed");
            left += (terrainGrid[i] & GRID_RADAR) != 0;
        }
    }
    return left * 100 / (SEEDS * 256);
}

void testRadarCoverageFollowsDifficulty() {
    require(radarsLeft(0) == 0, "the easiest missions have no extra radar cover");
    const int hard = radarsLeft(3);
    require(hard >= 55 && hard <= 65, "the hardest missions keep three in five radars");
}

// Port divergence: the second preset site of historical mission 4 has no target in
// the terrain data. Upstream then reads the item before the start of the table.
void testHistoricalMissionWithMissingSite() {
    const int PICK = 4;
    const int MISSING_SITE = 1;
    const int siteX = targetCoordsXPtrs[PICK][MISSING_SITE];
    const int siteY = targetCoordsYPtrs[PICK][MISSING_SITE];

    for (int seed = 0; seed < SEEDS; seed++) {
        buildWorld(seed, 1, false, false);
        game.theater = THEATER_DESERT_STORM;
        missionPick = PICK;
        gridBuf2[(siteX >> 11) + ((0x8000 - siteY) >> 11) * 16] = 1;
        runGenerator();
        requireValidTargets();

        require(usesAirbase(targets[0]) && usesAirbase(targets[1]),
                "a historical mission starts and ends at an airbase");
        const struct WorldObject &site = worldObjects[targets[0].targetIdx];
        bool preset = false;
        for (int i = 0; i < targetCoordsCount[PICK]; i++) {
            if (i != MISSING_SITE && abs(site.x_coord - targetCoordsXPtrs[PICK][i]) <= TILE_SIZE &&
                abs(site.y_coord - targetCoordsYPtrs[PICK][i]) <= TILE_SIZE) {
                preset = true;
            }
        }
        require(preset, "a historical mission goes to one of its own sites");
        require(comm.weaponType[1] == 3 && comm.weaponType[2] == missionPickType[PICK],
                "a historical mission carries its own weapons");
    }
}

} // namespace

void testLongTargetLabel() {
    wldOffsets[1] = const_cast<char *>("Surface to Air Missile Battery");
    wldOffsets[2] = const_cast<char *>("Tripoli International Airport");
    worldObjects[FIRST_BASE].objectIdx = 1;
    worldObjects[FIRST_BASE].unitRef = 2;
    buildTargetLabel(FIRST_BASE);
    require(std::strcmp(todayMissStrBuf, "Surface to Air Missile Batter.") == 0,
            "long target labels are cut to 30 characters");
}

int main() {
    test_headless_init();
    testTargets();
    testBaseOutOfRange();
    testNightAndWeapons();
    testDefensesFollowDifficulty();
    testRadarCoverageFollowsDifficulty();
    testPatrolWaypoints();
    testHistoricalMissionWithMissingSite();
    testLongTargetLabel();
    std::cout << "mission_generator_behavior_tests passed\n";
    return 0;
}
