#include "f15assets.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <utility>

namespace f15assets {

namespace {

const size_t kMaxWorldObjects = 75;
const size_t kMaxFlightUnits = 19;
const int64_t kMaxShapes = 97;
const size_t kMaxNames = 100;
const size_t kMaxNameLength = 30;
const size_t kMaxNameBytes = 749;
const size_t kMaxTiles = 32;
const size_t kMaxTileObjects = 501;
const size_t kFirstRealItem = 3; /* the ones before it are filled in by mission generation */
const int64_t kPlaneTypeCount = 19;
const int kTargetCategoryCount = 13;

const int64_t kTargetAirfield = 0x01;
const int64_t kTargetNeutral = 0x100;
const int64_t kTargetCarrier = 0x200;
const int64_t kTargetFriendly = 0x400;
const int64_t kTargetAirstrip = 0x800;
const int64_t kAircraftPatrol = 0x80;

/* unitTypeRemapTable has 25 entries; two of them lead to a type that is not in it. */
bool isUnitType(int64_t type) {
    return type >= 0 && type < 25 && type != 16 && type != 23;
}

/* Object types that missionTable has a mission for. */
bool isMissionObjectType(int type) {
    return type >= 0x01 && type < 0x18 && type != 0x08 && type != 0x0B;
}

std::string str(int64_t value) {
    return std::to_string(value);
}

std::string str(size_t value) {
    return std::to_string(value);
}

void add(Problems &problems, const Problems &more) {
    problems.insert(problems.end(), more.begin(), more.end());
}

bool isIntBetween(const Json *value, int64_t low, int64_t high) {
    return value && value->isInt() && value->asInt() >= low && value->asInt() <= high;
}

Problems badNumbers(const std::string &where, const Json &record, const std::vector<Field> &fields) {
    Problems problems;
    for (const Field &field : fields) {
        int64_t low = 0;
        int64_t high = 0;
        switch (field.type) {
        case FieldType::U8:
            high = 0xFF;
            break;
        case FieldType::U16:
            high = 0xFFFF;
            break;
        case FieldType::S16:
            low = -0x8000, high = 0x7FFF;
            break;
        case FieldType::S32:
            low = INT32_MIN, high = INT32_MAX;
            break;
        }
        const Json *value = record.find(field.name);
        if (!isIntBetween(value, low, high)) {
            problems.push_back(where + ": " + field.name + " must be a whole number from " + str(low) + " to " + str(high) +
                               ", not " + (value ? value->dump() : "missing"));
        }
    }
    return problems;
}

Problems checkNames(const Json &names) {
    Problems problems;
    size_t used = 0;
    size_t size = 0;
    size_t usedSize = 0;
    for (size_t i = 0; i < names.size(); i++) {
        const Json &name = names.items()[i];
        Bytes text;
        if (!name.isString() || !utf8ToLatin1(name.asString(), text) || std::count(text.begin(), text.end(), 0) > 0) {
            problems.push_back("name " + str(i) + " has characters the game cannot store: " + name.dump());
            continue;
        }
        if (text.size() > kMaxNameLength) {
            problems.push_back("name " + str(i) + " is longer than " + str(kMaxNameLength) + " characters: " + name.dump());
        }
        size += text.size() + 1;
        if (!text.empty()) {
            /* Empty names at the end are padding. */
            used = i + 1;
            usedSize = size;
        }
    }
    if (!problems.empty()) return problems;
    if (used > kMaxNames) problems.push_back(str(used) + " names, but the game only has room for " + str(kMaxNames));
    if (usedSize > kMaxNameBytes) {
        problems.push_back("the names take " + str(usedSize) + " bytes, but the game only has room for " + str(kMaxNameBytes));
    }
    return problems;
}

/* Terrain cells where generateMission() looks for targets. */
std::vector<std::pair<int, int>> freeCells(const Json &world) {
    const Bytes grid = fromBase64(world.at("terrain_grid").asString());
    std::vector<std::pair<int, int>> cells;
    for (int y = 1; y < 15; y++) {
        for (int x = 1; x < 15; x++) {
            if ((grid[static_cast<size_t>(x + y * 16)] & 3) == 0) cells.emplace_back(x, y);
        }
    }
    return cells;
}

int64_t number(const Json &record, const char *field) {
    return record.at(field).asInt();
}

struct Site {
    int x;
    int y;
    int shape;
};

/* stFindNearestTileObject() and the lookups it needs. */
class Terrain {
  public:
    Terrain(const Bytes &types, const Json &tiles, const Json &grid)
        : level3_(cells(grid, "level3_grid")), level2_(cells(grid, "level2_subgrid")), level1_(cells(grid, "level1_subgrid")) {
        for (size_t level = 1; level <= 2; level++) {
            for (const Json &tile : tiles.at("levels").items()[level].at("objects").items()) {
                std::vector<Site> stTargetData;
                for (const Json &object : tile.at("objects").items()) {
                    const int shape = static_cast<int>(number(object, "shape_word"));
                    if (types[static_cast<size_t>(shape)] != 0) {
                        stTargetData.push_back({static_cast<int>(number(object, "x")), static_cast<int>(number(object, "y")), shape});
                    }
                }
                targets_[level].push_back(stTargetData);
            }
        }
    }

    /* World position and shape of the target nearest to a world position. */
    bool nearest(int x, int y, Site &found) const {
        /* Same order as stNeighborX/stNeighborY: of two equally near objects the first one counts. */
        static const int neighbours[9][2] = {{-1, 1}, {1, 1}, {1, -1}, {-1, -1}, {0, 1}, {1, 0}, {0, -1}, {-1, 0}, {0, 0}};
        const int worldX = x << 5;
        const int worldY = (0x8000 - y) << 5;
        int best = 0x7FFF;
        bool any = false;
        for (int level = 1; level <= 2; level++) {
            const int down = level == 1 ? 0 : 2;
            const int col = (worldX >> down) >> 12;
            const int row = (worldY >> down) >> 12;
            const int inX = (worldX >> down) & 0xFFF;
            const int inY = (worldY >> down) & 0xFFF;
            for (const auto &step : neighbours) {
                for (const Site &target : cellTargets(level, col + step[0], row + step[1])) {
                    int dx = static_cast<int16_t>(target.x + step[0] * 0x1000 - inX + 0x800);
                    int dy = static_cast<int16_t>(target.y + step[1] * 0x1000 - inY + 0x800);
                    int dist = static_cast<int16_t>(std::abs(dx) + std::abs(dy));
                    if (level == 1) {
                        dist >>= 2;
                    } else {
                        dx = static_cast<int16_t>(dx * 4);
                        dy = static_cast<int16_t>(dy * 4);
                    }
                    if (dist < best) {
                        best = dist;
                        any = true;
                        found = {static_cast<int16_t>((worldX + dx) >> 5), static_cast<int16_t>(0x8000 - ((worldY + dy) >> 5)), target.shape};
                    }
                }
            }
        }
        return any;
    }

  private:
    static std::vector<int> cells(const Json &grid, const char *level) {
        std::vector<int> values;
        for (const Json &cell : grid.at(level).items()) values.push_back(static_cast<int>(cell.asInt()));
        return values;
    }

    static int subcell(const std::vector<int> &subgrid, int parent, int col, int row) {
        return subgrid[static_cast<size_t>((col & 3) + ((row & 3) << 2) + (parent << 4))];
    }

    const std::vector<Site> &cellTargets(int level, int col, int row) const {
        static const std::vector<Site> none;
        const int size = level == 1 ? 0x100 : 0x40;
        if (col < 0 || col >= size || row < 0 || row >= size) return none;
        const int shift = level == 1 ? 4 : 2;
        int cell = level3_[static_cast<size_t>((col >> shift) + ((row >> shift) << 4))];
        if (level == 1) {
            cell = subcell(level2_, cell, col >> 2, row >> 2);
            cell = subcell(level1_, cell, col, row);
        } else {
            cell = subcell(level2_, cell, col, row);
        }
        const auto &tiles = targets_[level];
        return static_cast<size_t>(cell) < tiles.size() ? tiles[static_cast<size_t>(cell)] : none;
    }

    std::vector<int> level3_;
    std::vector<int> level2_;
    std::vector<int> level1_;
    std::vector<std::vector<Site>> targets_[3]; /* by level and tile; level 0 is not used */
};

int distanceBetween(const std::pair<int, int> &a, const std::pair<int, int> &b) {
    const int dx = std::abs(static_cast<int16_t>(a.first - b.first));
    const int dy = std::abs(static_cast<int16_t>(a.second - b.second));
    return std::min(std::max(dx, dy) + (std::min(dx, dy) >> 1), 0x7FFF);
}

} // namespace

Problems checkWld(const Json &world) {
    const std::vector<Json> &objects = world.at("world_objects").items();
    const std::vector<Json> &units = world.at("flight_units").items();
    const size_t count = objects.size();
    const Json &targetIds = world.at("terrain_target_ids");

    Problems problems = badNumbers("terrain_target_ids", targetIds, {{"land", FieldType::U8}, {"water", FieldType::U8}});
    add(problems, badNumbers("world", world, {{"read_item_size", FieldType::U16}, {"ground_unit_count", FieldType::U16}, {"world_object_count", FieldType::U16}}));
    for (size_t i = 0; i < count; i++) add(problems, badNumbers("world object " + str(i), objects[i], kWorldObjectFields));
    for (size_t i = 0; i < units.size(); i++) add(problems, badNumbers("flight unit " + str(i), units[i], kFlightUnitFields));
    for (const NamedSize &table : kWorldTables) {
        const size_t length = fromBase64(world.at(table.name).asString()).size();
        if (length != table.size) problems.push_back(std::string(table.name) + " must be " + str(table.size) + " bytes, not " + str(length));
    }
    if (const Json *names = world.find("name_strings")) add(problems, checkNames(*names));
    if (!problems.empty()) return problems;

    const size_t readCount = static_cast<size_t>(number(world, "read_item_size"));
    const size_t groundCount = static_cast<size_t>(number(world, "ground_unit_count"));
    const size_t baseStart = static_cast<size_t>(number(world, "world_object_count"));
    if (readCount != count) problems.push_back("read_item_size is " + str(readCount) + ", but there are " + str(count) + " world objects");
    if (count > kMaxWorldObjects) problems.push_back(str(count) + " world objects, but the game only has room for " + str(kMaxWorldObjects));
    if (groundCount > count) problems.push_back("ground_unit_count is " + str(groundCount) + ", but there are " + str(count) + " world objects");
    if (baseStart <= kFirstRealItem || baseStart >= count) {
        problems.push_back("world_object_count is " + str(baseStart) + ", but must be more than " + str(kFirstRealItem) +
                           " and less than the number of world objects (" + str(count) + ")");
    }
    if (units.size() > kMaxFlightUnits) problems.push_back(str(units.size()) + " flight units, but the game only has room for " + str(kMaxFlightUnits));

    for (const char *key : {"land", "water"}) {
        if (number(targetIds, key) >= kMaxShapes) {
            problems.push_back(std::string("terrain_target_ids: ") + key + " is not a shape: " + str(number(targetIds, key)));
        }
    }
    for (size_t i = 0; i < count; i++) {
        const std::string where = "world object " + str(i) + ": ";
        const int64_t shape = number(objects[i], "objectIdx");
        const int64_t name = number(objects[i], "unitRef");
        const int64_t type = number(objects[i], "unitType");
        if ((shape & 0xFF) >= kMaxShapes) problems.push_back(where + "objectIdx is not a shape: " + str(shape));
        if (name >= static_cast<int64_t>(kMaxNames)) problems.push_back(where + "unitRef is not a name: " + str(name));
        if (!isUnitType(type)) problems.push_back(where + "unitType is not a site type: " + str(type));
    }
    for (size_t i = 0; i < units.size(); i++) {
        const std::string where = "flight unit " + str(i) + ": ";
        const int64_t plane = number(units[i], "planeType");
        const int64_t waypoint = number(units[i], "waypointIdx");
        if (plane < 0 || plane >= kPlaneTypeCount) problems.push_back(where + "planeType is not an aircraft: " + str(plane));
        if (waypoint < 0 || waypoint >= static_cast<int64_t>(count)) problems.push_back(where + "waypointIdx is not a world object: " + str(waypoint));
    }
    const Bytes categories = fromBase64(world.at("shape_target_category_table").asString());
    for (size_t i = 0; i < categories.size(); i++) {
        const int category = categories[i] & 0xF;
        if (category >= kTargetCategoryCount) {
            problems.push_back("shape_target_category_table: shape " + str(i) + " has a bad category: " + std::to_string(category));
        }
    }
    if (!problems.empty()) return problems;

    if (freeCells(world).empty()) {
        problems.push_back("terrain_grid has no free cell (low two bits 0) for a target, not counting the outer ones");
    }
    const auto at = [](const std::vector<Json> &list, size_t index) { return list.begin() + static_cast<std::ptrdiff_t>(index); };
    if (std::none_of(at(objects, baseStart), objects.end(), [](const Json &object) {
            const int64_t flags = number(object, "targetFlags");
            return (flags & (kTargetNeutral | kTargetFriendly)) && (flags & (kTargetAirfield | kTargetCarrier)) && !(flags & kTargetAirstrip);
        })) {
        problems.push_back("no base to start from among the world objects from " + str(baseStart) + " on");
    }
    /* The last four flight units do not get a place to start. */
    const size_t placedUnits = units.size() > 4 ? units.size() - 4 : 0;
    if (std::any_of(units.begin(), at(units, placedUnits), [](const Json &unit) { return (number(unit, "flags") & kAircraftPatrol) != 0; }) &&
        std::all_of(at(objects, kFirstRealItem), at(objects, baseStart), [](const Json &object) { return (number(object, "targetFlags") & kTargetNeutral) != 0; })) {
        problems.push_back("no place for patrols: world objects " + str(kFirstRealItem) + " to " + str(baseStart - 1) + " are all neutral");
    }
    return problems;
}

Problems check3dt(const Json &tiles) {
    const std::vector<Json> &levels = tiles.at("levels").items();
    if (levels.size() != 5) return {"there must be 5 levels, not " + str(levels.size())};
    Problems problems;
    size_t total = 0;
    for (size_t level = 0; level < levels.size(); level++) {
        const std::vector<Json> &levelTiles = levels[level].at("objects").items();
        if (levelTiles.size() > kMaxTiles) problems.push_back("level " + str(level) + " has more than " + str(kMaxTiles) + " tiles");
        for (size_t index = 0; index < levelTiles.size(); index++) {
            const std::string where = "level " + str(level) + " tile " + str(index);
            /* The grid refers to tiles by their position in the file. */
            const Json *stated = levelTiles[index].find("tile_index");
            if (stated && !isIntBetween(stated, static_cast<int64_t>(index), static_cast<int64_t>(index))) {
                problems.push_back(where + ": tile_index is " + stated->dump() + "; tiles cannot be moved or left out");
            }
            const std::vector<Json> &objects = levelTiles[index].at("objects").items();
            for (size_t i = 0; i < objects.size(); i++) {
                const std::string object = where + " object " + str(i);
                const Problems bad = badNumbers(object, objects[i], kTileObjectFields);
                add(problems, bad);
                if (bad.empty() && number(objects[i], "shape_word") >= kMaxShapes) {
                    problems.push_back(object + ": shape_word is not a shape: " + str(number(objects[i], "shape_word")));
                }
            }
            total += objects.size();
        }
    }
    if (total > kMaxTileObjects) problems.push_back(str(total) + " objects, but the game only has room for " + str(kMaxTileObjects));
    return problems;
}

Problems check3dg(const Json &grid) {
    Problems problems;
    for (const NamedSize &level : kGridLevels) {
        const std::string name = level.name;
        /* The cells of the top grid are not tiles. */
        const int64_t limit = name == "level4_top_grid" ? 256 : static_cast<int64_t>(kMaxTiles);
        const std::vector<Json> &cells = grid.at(name).items();
        if (cells.size() != level.size) problems.push_back(name + " must have " + str(level.size) + " cells, not " + str(cells.size()));
        for (size_t i = 0; i < cells.size(); i++) {
            if (!isIntBetween(&cells[i], 0, limit - 1)) {
                problems.push_back(name + " cell " + str(i) + " must be a whole number from 0 to " + str(limit - 1) + ", not " + cells[i].dump());
            }
        }
    }
    return problems;
}

Problems checkTheater(const Json &world, const Json &tiles, const Json &grid, bool desertStorm) {
    const Bytes types = fromBase64(world.at("mission_object_type_table").asString());
    const Terrain terrain(types, tiles, grid);
    using Position = std::pair<int, int>;

    std::map<Position, int> placed; /* the first object at a position counts */
    const std::vector<Json> &objects = world.at("world_objects").items();
    for (size_t i = kFirstRealItem; i < objects.size(); i++) {
        const Position position(static_cast<int16_t>(number(objects[i], "x_coord")), static_cast<int16_t>(number(objects[i], "y_coord")));
        placed.emplace(position, static_cast<int>(number(objects[i], "objectIdx")));
    }

    std::map<Position, int> sites;
    const auto cells = freeCells(world);
    /* One position per cell at a time, so that two suitable targets turn up early. */
    for (int offset = 0; offset < 256; offset++) {
        for (const auto &cell : cells) {
            const int x = cell.first * 0x800 + (offset & 15) * 0x80;
            const int y = cell.second * 0x800 + (offset >> 4) * 0x80;
            Site found;
            /* The game draws from 0x840 up, in steps of 0x80. */
            if (!terrain.nearest(x + 0x40, y + 0x40, found)) continue;
            const Position site(found.x, found.y);
            if (sites.count(site)) continue;
            const auto object = placed.find(site);
            const int shape = object != placed.end() ? object->second : found.shape + 0x100;
            const size_t typeIndex = static_cast<size_t>(shape & 0x7F);
            if (typeIndex >= types.size() || !isMissionObjectType(types[typeIndex])) continue;
            for (const auto &other : sites) {
                if ((desertStorm || shape != other.second) && distanceBetween(site, other.first) >> 6 <= 200) return {};
            }
            sites[site] = shape;
        }
    }
    if (sites.empty()) return {"none of the shapes that missions can have as a target are near a free terrain cell"};
    return {"missions need two targets of different shapes that are not too far apart"};
}

} // namespace f15assets
