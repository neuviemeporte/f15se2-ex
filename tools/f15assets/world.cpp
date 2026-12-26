#include "f15assets.h"

#include <algorithm>

namespace f15assets {

const std::vector<Field> kWorldObjectFields = {
    {"unitRef", FieldType::U16},
    {"x_coord", FieldType::U16},
    {"y_coord", FieldType::U16},
    {"unitType", FieldType::S16},
    {"targetFlags", FieldType::S16},
    {"occupantType", FieldType::S16},
    {"patrolCount", FieldType::S16},
    {"objectIdx", FieldType::S16},
};

const std::vector<Field> kFlightUnitFields = {
    {"waypointIdx", FieldType::S16},
    {"x", FieldType::U16},
    {"y", FieldType::U16},
    {"altitude", FieldType::U16},
    {"xPrecise", FieldType::S32},
    {"yPrecise", FieldType::S32},
    {"heading", FieldType::S16},
    {"pitch", FieldType::S16},
    {"roll", FieldType::S16},
    {"planeType", FieldType::S16},
    {"flags", FieldType::S16},
    {"maxSpeed", FieldType::S16},
    {"fuel", FieldType::U16},
    {"weaponType", FieldType::S16},
    {"terrainColor", FieldType::S16},
    {"damage", FieldType::S16},
};

const std::vector<Field> kTileObjectFields = {
    {"x", FieldType::S16},
    {"y", FieldType::S16},
    {"z", FieldType::S16},
    {"shape_word", FieldType::U16},
};

const std::vector<NamedSize> kWorldTables = {
    /* g_shapeTargetCategory: which weapons work against a shape */
    {"shape_target_category_table", 100},
    /* g_tileKillTally in flight, then worldUnitFlags in the debriefing. The name stays
     * careful until the meaning of all bits is known. */
    {"kill_tally_or_unit_flags", 100},
    /* mission generation matches these with missionTable[].tensionMask */
    {"mission_object_type_table", 100},
    {"terrain_grid", 256},
};

/* lookupGridCell() uses these as a hierarchy: a 4x4 top grid, a 16x16 grid, and then
 * three levels of 4x4 subgrids that are selected by the cell above. */
const std::vector<NamedSize> kGridLevels = {
    {"level4_top_grid", 16},
    {"level3_grid", 256},
    {"level2_subgrid", 512},
    {"level1_subgrid", 512},
    {"level0_subgrid", 512},
};

namespace {

const uint16_t kSignature3dt = 0x3131;
const uint16_t kSignature3dg = 0x3232;
const size_t kNameTableSize = 750;
const size_t kTileLevels = 5;

Json readRecord(const Bytes &data, size_t &offset, const std::vector<Field> &fields) {
    Json record = Json::object();
    for (const Field &field : fields) {
        switch (field.type) {
        case FieldType::U8:
            record.set(field.name, readU16(data, offset) & 0xFF);
            break;
        case FieldType::U16:
            record.set(field.name, readU16(data, offset));
            break;
        case FieldType::S16:
            record.set(field.name, readS16(data, offset));
            break;
        case FieldType::S32:
            record.set(field.name, static_cast<int32_t>(readU16(data, offset) | static_cast<uint32_t>(readU16(data, offset + 2)) << 16));
            break;
        }
        offset += field.type == FieldType::S32 ? 4 : field.type == FieldType::U8 ? 1
                                                                                 : 2;
    }
    return record;
}

void writeRecord(Bytes &out, const Json &record, const std::vector<Field> &fields) {
    for (const Field &field : fields) {
        const int64_t value = record.at(field.name).asInt();
        if (field.type == FieldType::U8) {
            out.push_back(static_cast<uint8_t>(value & 0xFF));
        } else {
            writeU16(out, value);
            if (field.type == FieldType::S32) writeU16(out, value >> 16);
        }
    }
}

std::string takeBase64(const Bytes &data, size_t &offset, size_t size, const char *name) {
    if (offset + size > data.size()) throw std::runtime_error(std::string("truncated ") + name);
    const std::string text = toBase64(slice(data, offset, size));
    offset += size;
    return text;
}

void requireFormat(const Json &payload, const char *format) {
    if (payload.at("format").asString() != format) throw std::runtime_error("invalid payload format");
}

void appendTrailing(Bytes &out, const Json &payload) {
    const Json *trailing = payload.find("trailing_bytes");
    if (trailing) append(out, fromBase64(trailing->asString()));
}

Json splitNames(const Bytes &table) {
    Json names = Json::array();
    Bytes name;
    for (const uint8_t ch : table) {
        if (ch != 0) {
            name.push_back(ch);
        } else {
            names.push(latin1ToUtf8(name));
            name.clear();
        }
    }
    if (!name.empty()) names.push(latin1ToUtf8(name));
    return names;
}

/* The bytes of the name table, with any edits made to name_strings. */
Bytes buildNameTable(const Json &world) {
    const Bytes table = fromBase64(world.at("name_table").asString());
    const Json *names = world.find("name_strings");
    if (!names || names->dump() == splitNames(table).dump()) return table;

    Bytes edited;
    size_t used = 0; /* without the empty names at the end, which are padding */
    for (const Json &item : names->items()) {
        Bytes name;
        if (!utf8ToLatin1(item.asString(), name)) throw std::runtime_error("a name has characters the game cannot store");
        append(edited, name);
        edited.push_back(0);
        if (!name.empty()) used = edited.size();
    }
    edited.resize(used);
    edited.resize(std::max(table.size(), used));
    return edited;
}

} // namespace

Json parseWld(const Bytes &data) {
    if (data.size() < 8) throw std::runtime_error(".WLD data too short");
    /* The first count is the number of objects in the file. The two after it divide them
     * into groups for the game. */
    const size_t objectCount = readU16(data, 2);
    size_t offset = 8;

    Json objects = Json::array();
    for (size_t i = 0; i < objectCount; i++) {
        if (offset + 16 > data.size()) throw std::runtime_error("truncated WorldObject table");
        objects.push(readRecord(data, offset, kWorldObjectFields));
    }

    if (offset + 2 > data.size()) throw std::runtime_error("truncated world file");
    const size_t unitCount = readU16(data, offset);
    offset += 2;
    Json units = Json::array();
    for (size_t i = 0; i < unitCount; i++) {
        if (offset + 36 > data.size()) throw std::runtime_error("truncated FlightUnit table");
        units.push(readRecord(data, offset, kFlightUnitFields));
    }

    Json world = Json::object();
    world.set("format", "WLD");
    world.set("version", 1);
    world.set("terrain_target_ids", Json::object().set("land", data[0]).set("water", data[1]));
    world.set("read_item_size", objectCount);
    world.set("ground_unit_count", readU16(data, 4));
    world.set("world_object_count", readU16(data, 6));
    world.set("world_objects", std::move(objects));
    world.set("flight_unit_count", unitCount);
    world.set("flight_units", std::move(units));
    for (const NamedSize &table : kWorldTables) world.set(table.name, takeBase64(data, offset, table.size, table.name));

    const Bytes names = slice(data, offset, kNameTableSize);
    offset += names.size();
    world.set("name_table", toBase64(names));
    world.set("name_strings", splitNames(names));
    world.set("trailing_bytes", toBase64(slice(data, offset, data.size())));
    return world;
}

Bytes buildWld(const Json &world) {
    requireFormat(world, "WLD");
    Bytes out;
    writeRecord(out, world.at("terrain_target_ids"), {{"land", FieldType::U8}, {"water", FieldType::U8}});
    writeRecord(out, world, {{"read_item_size", FieldType::U16}, {"ground_unit_count", FieldType::U16}, {"world_object_count", FieldType::U16}});
    for (const Json &object : world.at("world_objects").items()) writeRecord(out, object, kWorldObjectFields);
    writeU16(out, static_cast<int64_t>(world.at("flight_units").size()));
    for (const Json &unit : world.at("flight_units").items()) writeRecord(out, unit, kFlightUnitFields);
    for (const NamedSize &table : kWorldTables) {
        Bytes bytes = fromBase64(world.at(table.name).asString());
        bytes.resize(table.size);
        append(out, bytes);
    }
    append(out, buildNameTable(world));
    appendTrailing(out, world);
    return out;
}

Json parse3dt(const Bytes &data) {
    if (data.size() < 12) throw std::runtime_error(".3DT data too short");
    if (readU16(data, 0) != kSignature3dt) throw std::runtime_error("bad .3DT signature");
    size_t offset = 2;

    /* For each of the levels the number of tiles, then the number of objects of every
     * tile, and then all objects. */
    Json counts = Json::array();
    std::vector<std::vector<size_t>> tileSizes(kTileLevels);
    for (auto &tiles : tileSizes) {
        tiles.resize(readU16(data, offset));
        offset += 2;
        counts.push(tiles.size());
    }
    for (auto &tiles : tileSizes) {
        for (size_t &size : tiles) {
            size = readU16(data, offset);
            offset += 2;
        }
    }

    Json levels = Json::array();
    for (size_t level = 0; level < tileSizes.size(); level++) {
        Json tiles = Json::array();
        for (size_t tile = 0; tile < tileSizes[level].size(); tile++) {
            Json objects = Json::array();
            for (size_t i = 0; i < tileSizes[level][tile]; i++) {
                if (offset + 8 > data.size()) throw std::runtime_error("truncated .3DT tile object");
                objects.push(readRecord(data, offset, kTileObjectFields));
            }
            tiles.push(Json::object().set("tile_index", tile).set("objects", std::move(objects)));
        }
        levels.push(Json::object().set("level", level).set("objects", std::move(tiles)));
    }

    Json result = Json::object();
    result.set("format", "3DT");
    result.set("version", 1);
    result.set("signature", kSignature3dt);
    result.set("tile_counts", std::move(counts));
    result.set("levels", std::move(levels));
    result.set("trailing_bytes", toBase64(slice(data, offset, data.size())));
    return result;
}

Bytes build3dt(const Json &tiles) {
    requireFormat(tiles, "3DT");
    const std::vector<Json> &levels = tiles.at("levels").items();
    Bytes out;
    writeU16(out, kSignature3dt);
    for (const Json &level : levels) writeU16(out, static_cast<int64_t>(level.at("objects").size()));
    for (const Json &level : levels) {
        for (const Json &tile : level.at("objects").items()) writeU16(out, static_cast<int64_t>(tile.at("objects").size()));
    }
    for (const Json &level : levels) {
        for (const Json &tile : level.at("objects").items()) {
            for (const Json &object : tile.at("objects").items()) writeRecord(out, object, kTileObjectFields);
        }
    }
    appendTrailing(out, tiles);
    return out;
}

Json parse3dg(const Bytes &data) {
    if (data.size() < 1810) throw std::runtime_error("unexpected .3DG size: " + std::to_string(data.size()));
    if (readU16(data, 0) != kSignature3dg) throw std::runtime_error("bad .3DG signature");
    size_t offset = 2;
    Json grid = Json::object();
    grid.set("format", "3DG");
    grid.set("version", 1);
    grid.set("signature", kSignature3dg);
    for (const NamedSize &level : kGridLevels) {
        grid.set(level.name, Json::arrayOf(slice(data, offset, level.size)));
        offset += level.size;
    }
    grid.set("trailing_bytes", toBase64(slice(data, offset, data.size())));
    return grid;
}

Bytes build3dg(const Json &grid) {
    requireFormat(grid, "3DG");
    Bytes out;
    writeU16(out, kSignature3dg);
    for (const NamedSize &level : kGridLevels) {
        const std::vector<Json> &cells = grid.at(level.name).items();
        if (cells.size() != level.size) throw std::runtime_error(".3DG grid size mismatch");
        for (const Json &cell : cells) out.push_back(static_cast<uint8_t>(cell.asInt() & 0xFF));
    }
    appendTrailing(out, grid);
    return out;
}

} // namespace f15assets
