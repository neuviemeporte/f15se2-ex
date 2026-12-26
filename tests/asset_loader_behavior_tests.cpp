// Damaged asset tests (LINK_CORE + headless).
//
// Writes small theater files to a temporary directory, checks that the real
// loaders accept them, then damages them: cut off at every length, counts that
// do not fit the tables, and bad signatures. A damaged file must be refused with
// a message. The ASan job catches reads that land outside a table.
#include "comm.h"
#include "const.h"
#include "eg3dload.h"
#include "egdata.h"
#include "egmath.h"
#include "gfx_impl.h"
#include "headless.h"
#include "input.h"
#include "r3dmesh.h"
#include "stgen.h"
#include "stparse.h"
#include "struct.h"

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

bool load3D3(char *fileName);
bool load3DT(char *fileName);
bool load3DG();
bool setGamePath(const char *path);
const char *parseWorld(const char *filename);
const char *parseGrid();
const char *parseTerrain(char *filename);

// START globals; stdata.h can't be included together with egdata.h.
extern char *regnPlhPtr;
extern int readItemSize;
extern int flightUnitCount;
extern char *wldOffsets[];

namespace {

using Bytes = std::vector<uint8>;

struct Game game;
struct GameComm comm;
std::filesystem::path dir;

void require(bool condition, const std::string &message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(1);
    }
}

void word(Bytes &data, int value) {
    data.push_back((uint8)(value & 0xff));
    data.push_back((uint8)(value >> 8));
}

void setWord(Bytes &data, size_t offset, int value) {
    data[offset] = (uint8)(value & 0xff);
    data[offset + 1] = (uint8)(value >> 8);
}

void fill(Bytes &data, size_t count) { data.insert(data.end(), count, 0); }

void writeFile(const char *name, const Bytes &data) {
    std::ofstream out(dir / name, std::ios::binary | std::ios::trunc);
    out.write((const char *)data.data(), (std::streamsize)data.size());
    require(out.good(), std::string("write ") + name);
}

// printError() waits for a key, so have one ready.
bool withKey(const std::function<bool()> &load) {
    input_ringReset();
    SDL_Event event = {};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = SDL_SCANCODE_RETURN;
    event.key.key = SDLK_RETURN;
    SDL_PushEvent(&event);
    const bool loaded = load();
    input_pumpEvents();
    require(input_keyWaiting() == loaded, "a failed load shows its message, a good one does not");
    return loaded;
}

void refuseAllTruncations(const char *name, const Bytes &data, const std::function<bool()> &load) {
    for (size_t size = 0; size < data.size(); size++) {
        writeFile(name, Bytes(data.begin(), data.begin() + (std::ptrdiff_t)size));
        require(!load(), std::string(name) + " cut to " + std::to_string(size) + " bytes is refused");
    }
    writeFile(name, data);
    require(load(), std::string(name) + " loads when complete");
}

void refuseWord(const char *name, Bytes data, size_t offset, int value, const char *what,
                const std::function<bool()> &load) {
    const Bytes original = data;
    setWord(data, offset, value);
    fill(data, 0x10000); // so that the count is the only thing wrong
    writeFile(name, data);
    require(!load(), std::string(name) + ": " + what + " is refused");
    writeFile(name, original);
}

void refuseByte(const char *name, Bytes data, size_t offset, int value, const char *what,
                const std::function<bool()> &load) {
    const Bytes original = data;
    data[offset] = (uint8)value;
    fill(data, 0x1000);
    writeFile(name, data);
    require(!load(), std::string(name) + ": " + what + " is refused");
    writeFile(name, original);
}

Bytes gridFile() {
    Bytes data;
    word(data, SIGNATURE_3DG);
    fill(data, 16 + 0x100 + 3 * 0x200);
    return data;
}

Bytes tileFile(int objects) {
    Bytes data;
    word(data, SIGNATURE_3DT);
    word(data, 1);
    for (int i = 1; i < 5; i++) word(data, 0);
    word(data, objects);
    fill(data, (size_t)objects * 8);
    return data;
}

Bytes objectFile(int shapes, int dataSize, int refs, int xs, int ys, int zs) {
    Bytes data;
    word(data, SIGNATURE_3D3);
    word(data, shapes);
    fill(data, (size_t)shapes * 2);
    word(data, dataSize);
    fill(data, (size_t)dataSize);
    data.push_back((uint8)refs);
    if (refs != 0) {
        fill(data, (size_t)refs * 3);
        for (int count : {xs, ys, zs}) {
            data.push_back((uint8)count);
            fill(data, (size_t)count * 2);
        }
    }
    return data;
}

const int MODEL = 5;

// Two shapes of 5 bytes, the smallest model there is.
Bytes photoFile() {
    Bytes data;
    word(data, SIGNATURE_3D3);
    word(data, 2);
    word(data, 0);
    word(data, MODEL);
    word(data, 2 * MODEL);
    fill(data, 2 * MODEL);
    return data;
}

const size_t WORLD_HEADER = 8;
const int FIRST_BASE = 4;

Bytes worldFile(int items, int flights) {
    Bytes data;
    word(data, 0);
    word(data, items);
    word(data, 1);
    word(data, FIRST_BASE);
    fill(data, (size_t)items * WORLDOBJECT_SIZE);
    word(data, flights);
    fill(data, (size_t)flights * FLIGHTUNIT_SIZE);
    fill(data, 3 * BUF7SIZE + BUF10SIZE);
    return data;
}

// Ways to spoil one field of an otherwise good file.
void refuseEverywhere(const char *name, const Bytes &data, const std::vector<size_t> &offsets, int value,
                      const char *what, const std::function<bool()> &load) {
    for (size_t offset : offsets) {
        Bytes bad = data;
        bad[offset] = (uint8)value;
        writeFile(name, bad);
        require(!load(), std::string(name) + ": " + what + " at " + std::to_string(offset) + " is refused");
    }
    writeFile(name, data);
}

void testGrid() {
    const auto egame = [] { return withKey([] { return load3DG(); }); };
    const auto start = [] { return parseGrid() == nullptr; };
    refuseAllTruncations("ts.3dg", gridFile(), start);
    for (int size : {0, 1, 2, 17, 18, 273, 274, 1809}) {
        Bytes data = gridFile();
        data.resize((size_t)size);
        writeFile("ts.3dg", data);
        require(!egame(), "ts.3dg cut short is refused by EGAME");
    }
    writeFile("ts.3dg", gridFile());
    require(egame(), "ts.3dg loads in EGAME");
    refuseWord("ts.3dg", gridFile(), 0, 0x9999, "a bad signature", start);
    refuseWord("ts.3dg", gridFile(), 0, 0x9999, "a bad signature", egame);

    // The first and last tile number of each level.
    const std::vector<size_t> tiles = {18, 273, 274, 785, 786, 1297, 1298, 1809};
    refuseEverywhere("ts.3dg", gridFile(), tiles, MAX_TILES, "a 33rd tile number", start);
    refuseEverywhere("ts.3dg", gridFile(), tiles, MAX_TILES, "a 33rd tile number", egame);
    Bytes last = gridFile();
    std::memset(last.data() + 18, MAX_TILES - 1, last.size() - 18);
    writeFile("ts.3dg", last);
    require(start() && egame(), "ts.3dg may use every tile number");
}

void testTiles() {
    const auto egame = [] { return withKey([] { return load3DT(regnStr); }); };
    const auto start = [] { return parseTerrain(regnPlhPtr) == nullptr; };
    for (const auto &load : {std::function<bool()>(egame), std::function<bool()>(start)}) {
        refuseAllTruncations("ts.3dt", tileFile(3), load);
        refuseWord("ts.3dt", tileFile(3), 0, 0x9999, "a bad signature", load);
        refuseWord("ts.3dt", tileFile(3), 2, 33, "a 33rd tile", load);
        refuseWord("ts.3dt", tileFile(3), 10, 0xffff, "a huge tile count", load);
        refuseWord("ts.3dt", tileFile(3), 12, 0xffff, "a huge object count", load);
    }
    // EGAME checks the shapes in load3DAll(), when it knows how many there are.
    refuseWord("ts.3dt", tileFile(3), 14 + 2 * 8 + 6, MAX_REGION_SHAPES, "a 98th shape", start);
}

void testObjects() {
    const auto load = [] { return withKey([] { return load3D3(regnStr); }); };
    const char *name = "ts.3d3";
    const Bytes small = objectFile(2, 5, 3, 2, 2, 2);
    writeFile("photo.3d3", photoFile());
    refuseAllTruncations(name, small, load);
    refuseWord(name, small, 0, 0x9999, "a bad signature", load);
    refuseWord(name, small, 2, 98, "a 98th shape", load);
    refuseWord(name, small, 2, 0xffff, "a huge shape count", load);
    refuseWord(name, small, 8, AIRCRAFT_MODELS_OFFSET + 1, "too much model data", load);
    const size_t refs = 2 + 2 + 2 * 2 + 2 + 5;
    refuseByte(name, small, refs, 151, "a 151st vertex", load);
    refuseByte(name, small, refs + 10, 33, "a 33rd X coordinate", load);
    refuseByte(name, small, refs + 15, 33, "a 33rd Y coordinate", load);
    refuseByte(name, small, refs + 20, 9, "a 9th Z coordinate", load);

    refuseByte(name, small, refs + 1, 2, "a missing X coordinate", load);
    refuseByte(name, small, refs + 4, 2, "a missing Y coordinate", load);
    refuseByte(name, small, refs + 9, 2, "a missing Z coordinate", load);
    refuseWord(name, small, 6, 5, "a shape behind the model data", load);
    refuseWord(name, small, 6, 1, "a shape that runs out of the model data", load);

    writeFile(name, objectFile(97, AIRCRAFT_MODELS_OFFSET, 150, 32, 32, 8));
    require(load(), "ts.3d3 loads with every table full");
}

void testPhotoTargets() {
    const auto load = [] { return withKey([] { return load3D3(regnStr); }); };
    writeFile("ts.3d3", objectFile(2, 5, 0, 0, 0, 0));
    g_targetSlots[0].flags = 1 << 8;
    g_targetSlots[1].flags = 1 << 8;

    // Shorter than its header the file still opens, so every length is an error.
    refuseAllTruncations("photo.3d3", photoFile(), load);
    require(buf3d3[2] == 5 && buf3d3[3] == 10, "both target models go behind the region's");
    refuseWord("photo.3d3", photoFile(), 0, 0x9999, "a bad signature", load);
    refuseWord("photo.3d3", photoFile(), 2, 32, "a 32nd shape", load);
    refuseWord("photo.3d3", photoFile(), 2, 1, "a target that is not in the file", load);
    refuseWord("photo.3d3", photoFile(), 4, 6, "a descending offset", load);

    writeFile("ts.3d3", objectFile(2, AIRCRAFT_MODELS_OFFSET - 2 * MODEL, 0, 0, 0, 0));
    require(load(), "the target models may end where the aircraft models start");
    g_aircraftModels[0] = 0x55;
    writeFile("ts.3d3", objectFile(2, AIRCRAFT_MODELS_OFFSET - 2 * MODEL + 1, 0, 0, 0, 0));
    require(!load(), "target models that do not fit are refused");
    require(g_aircraftModels[0] == 0x55, "the aircraft models are left alone");

    // A target over 0x800 bytes: the first byte is as important as the last.
    const int large = 0x900;
    Bytes photo;
    word(photo, SIGNATURE_3D3);
    word(photo, 2);
    word(photo, 0);
    word(photo, MODEL);
    word(photo, MODEL + large);
    const size_t model = photo.size() + MODEL;
    fill(photo, MODEL + large);
    photo[model] = 3;
    photo[model + large - 1] = 0x77;
    writeFile("ts.3d3", objectFile(2, 5, 0, 0, 0, 0));
    writeFile("photo.3d3", photo);
    require(load(), "a large target loads");
    require(g_world3dData[MODEL] == 3 && g_world3dData[MODEL + large - 1] == 0x77, "a large target loads whole");
    require(g_world3dData[MODEL + large] == 3 && buf3d3[3] == MODEL + large, "the next target follows it");
    photo[model] = 8;
    writeFile("photo.3d3", photo);
    require(!load(), "a target with a bad render mode is refused");
    writeFile("photo.3d3", photoFile());

    g_targetSlots[0].flags = 0;
    g_targetSlots[1].flags = 0;
}

void testAircraft() {
    const auto load = [] { return withKey([] { return load15Flt3d3(); }); };
    const int room = WORLD3D_DATA_SIZE - AIRCRAFT_MODELS_OFFSET;
    Bytes data = objectFile(AIRCRAFT_MODEL_COUNT, MODEL, 0, 0, 0, 0);
    data.pop_back(); // this file has no vertex tables to read
    const size_t size = 4 + AIRCRAFT_MODEL_COUNT * 2;
    refuseAllTruncations("15flt.3d3", data, load);
    refuseWord("15flt.3d3", data, 2, 33, "a 33rd aircraft", load);
    refuseWord("15flt.3d3", data, size, room + 1, "too much model data", load);
    refuseWord("15flt.3d3", data, size, 0xffff, "a huge model size", load);
    refuseWord("15flt.3d3", data, size - 2, MODEL, "an aircraft behind the model data", load);
    writeFile("15flt.3d3", objectFile(AIRCRAFT_MODEL_COUNT - 1, MODEL, 0, 0, 0, 0));
    require(!load(), "15flt.3d3 with an aircraft missing is refused");
    writeFile("15flt.3d3", objectFile(32, room, 0, 0, 0, 0));
    require(load(), "15flt.3d3 loads with every table full");
}

// Everything a model may not contain, one fault at a time.
void testModels() {
    const int refs = 4;
    const auto good = [](const Bytes &m) { return r3dmesh_check(m.data(), (int)m.size(), 0, refs); };
    const auto refuse = [&](Bytes m, size_t offset, int value, const char *what) {
        m[offset] = (uint8)value;
        require(!good(m), std::string("a model with ") + what + " is refused");
    };

    // Mode, 1 normal, 3 vertices from the pool, 3 edges, a face and a line.
    Bytes face = {0, 1, 0, 0, 0, 0, 0, 0, 0, 0,
                  0x83, 0, 0, 0, 0, 0, 1, 0, 0, 3,
                  3, 0, 0, 0, 1, 0, 0, 1, 2, 0, 0, 2, 0,
                  2, 1, 3, 0, 1, 2, 7, 0, 0, 0, 2, 7};
    require(good(face), "a small model is accepted");
    for (size_t size = 0; size < face.size(); size++) {
        require(!r3dmesh_check(face.data(), (int)size, 0, refs), "a model that is cut off is refused");
    }
    require(!r3dmesh_check(face.data(), (int)face.size(), -1, refs), "a negative offset is refused");
    refuse(face, 0, 8, "render mode 8");
    refuse(face, 19, refs, "a vertex that is not in the pool");
    refuse(face, 28, 3, "an edge to a missing vertex");
    refuse(face, 35, 0, "a face without edges");
    refuse(face, 38, 3, "a face with a missing edge");
    refuse(face, 43, 3, "a line on a missing edge");

    Bytes wide = {0, 0, 0x81, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, R3DMESH_MAX_FACE_EDGES};
    fill(wide, R3DMESH_MAX_FACE_EDGES + 1);
    require(good(wide), "a face may have 32 edges");
    wide[13]++;
    wide.push_back(0);
    require(!good(wide), "a face with 33 edges is refused");

    const auto counts = [](int verts, int edges) {
        Bytes m = {0, 0, (uint8)verts};
        fill(m, (size_t)verts * 8);
        m.push_back((uint8)edges);
        fill(m, (size_t)edges * 4 + 1);
        return m;
    };
    require(good(counts(120, 160)), "a model may have 120 vertices and 160 edges");
    require(!good(counts(121, 160)), "a 121st vertex is refused");
    require(!good(counts(120, 161)), "a 161st edge is refused");

    // Two groups of one line each; the tree starts at 0, which has 1 on one side.
    Bytes groups = {0, 2};
    fill(groups, 16);
    groups.insert(groups.end(), {0x81, 0, 0, 0, 1, 0, 0, 0, 0, 0xff});
    const size_t root = groups.size();
    groups.insert(groups.end(), {0, 1, 0xff, 0xff, 0xff, 0, 0, 5, 0, 1, 1,
                                 0, 0, 0, 0, 7, 0, 0, 0, 0, 7});
    require(good(groups), "a model with grouped commands is accepted");
    refuse(groups, root, 2, "a missing first group");
    refuse(groups, root + 1, 2, "a missing group");
    refuse(groups, root + 1, 0, "a group below itself");
    refuse(groups, root + 3, 0, "a loop of groups");
    refuse(groups, root + 6, 0x80, "a group before the model");
    refuse(groups, root + 7, 6, "a group that is cut off");
    refuse(groups, root + 9, 0, "an empty group");
    require(good({0, 0, 0, 0, 0xff}), "a model without groups is accepted");

    // A LOD header, the near body and the far one behind it.
    const Bytes lods = {0, 0x81, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    require(good(lods), "a model with two levels of detail is accepted");
    refuse(lods, 2, 11, "a level behind the data");
    refuse(lods, 3, 0x80, "a level before the data");
    refuse(lods, 2, 0, "a level that leads back to itself");

    require(good({0, 0x3f, 7}), "a point is accepted");
    require(good({0, 0x3e, 0, 2, 0, 3}), "a row of points is accepted");
    require(!good({0, 0x3e, 0, 2, 0, 4}), "a row with a missing point is refused");
    require(!good({0, 0x3e, 0, 0}), "a row without points is refused");
}

void testWorld() {
    const auto load = [] { return parseWorld("ts.wld") == nullptr; };
    const Bytes small = worldFile(5, 1);
    refuseAllTruncations("ts.wld", small, load);
    refuseWord("ts.wld", small, 2, MAX_WORLD_OBJECTS + 1, "a 76th object", load);
    refuseWord("ts.wld", small, 2, 0xffff, "a negative object count", load);
    refuseWord("ts.wld", small, 4, 6, "more ground units than objects", load);
    refuseWord("ts.wld", small, 6, 5, "a first base behind the last object", load);
    refuseWord("ts.wld", small, 6, 3, "no targets before the first base", load);
    const size_t flights = WORLD_HEADER + 5 * WORLDOBJECT_SIZE;
    refuseWord("ts.wld", small, flights, MAX_FLIGHT_UNITS + 1, "a 20th aircraft", load);
    refuseWord("ts.wld", small, flights, 0xffff, "a negative aircraft count", load);

    refuseByte("ts.wld", small, 0, MAX_REGION_SHAPES, "a missing wreck shape on land", load);
    refuseByte("ts.wld", small, 1, 0xff, "a missing wreck shape at sea", load);
    const size_t object = WORLD_HEADER + 4 * WORLDOBJECT_SIZE; // the last one
    refuseWord("ts.wld", small, object + offsetof(struct WorldObject, unitRef), WORLD_NAME_COUNT,
               "a missing name", load);
    refuseWord("ts.wld", small, object + offsetof(struct WorldObject, unitType), UNIT_REMAP_COUNT,
               "a missing site type", load);
    refuseWord("ts.wld", small, object + offsetof(struct WorldObject, unitType), 0xffff,
               "a negative site type", load);
    refuseWord("ts.wld", small, object + offsetof(struct WorldObject, unitType), 16,
               "a site type that is replaced by a missing one", load);
    refuseWord("ts.wld", small, object + offsetof(struct WorldObject, objectIdx), MAX_REGION_SHAPES,
               "a missing shape", load);
    const size_t flight = flights + 2;
    refuseWord("ts.wld", small, flight + offsetof(struct FlightUnit, planeType), PLANE_TYPE_COUNT,
               "a missing aircraft type", load);
    refuseWord("ts.wld", small, flight + offsetof(struct FlightUnit, planeType), 0xffff,
               "a negative aircraft type", load);
    refuseWord("ts.wld", small, flight + offsetof(struct FlightUnit, waypointIdx), 5, "a missing base", load);
    refuseWord("ts.wld", small, flight + offsetof(struct FlightUnit, waypointIdx), 0xffff,
               "a negative base", load);
    refuseByte("ts.wld", small, flight + FLIGHTUNIT_SIZE, TARGET_CATEGORY_COUNT, "a missing target category",
               load);

    // The names fill whatever is left of the file, up to the size of the buffer.
    Bytes full = worldFile(MAX_WORLD_OBJECTS, MAX_FLIGHT_UNITS);
    const size_t names = full.size();
    for (int i = 0; i < 2 * WORLD_BUFSZ; i++) full.push_back(i % (MAX_WORLD_NAME + 1) == MAX_WORLD_NAME ? 0 : 'x');
    writeFile("ts.wld", full);
    require(load() && readItemSize == MAX_WORLD_OBJECTS && flightUnitCount == MAX_FLIGHT_UNITS,
            "ts.wld loads with every table full");
    require(std::strlen(wldOffsets[24]) == WORLD_BUFSZ - 1 - 24 * (MAX_WORLD_NAME + 1) && *wldOffsets[25] == 0,
            "names that do not fit are cut off and terminated");
    full[names + MAX_WORLD_NAME] = 'x';
    writeFile("ts.wld", full);
    require(!load(), "a name of over 30 characters is refused");

    Bytes named = small;
    for (char c : std::string("one\0two", 7)) named.push_back((uint8)c);
    writeFile("ts.wld", named);
    require(load() && std::strcmp(wldOffsets[1], "two") == 0, "names are found");
    for (int i = 2; i < WORLD_NAME_COUNT; i++) {
        require(*wldOffsets[i] == 0, "a short name table leaves nothing of the previous theater's names");
    }
}

// Numbers that one file of a theater uses to name something in another.
void testRegion() {
    const auto load = [] { return withKey(load3DAll); };
    const auto refuse = [&](const char *what) {
        require(!load(), std::string("a region with ") + what + " is refused");
    };
    writeFile("ts.3dg", gridFile());
    writeFile("ts.3dt", tileFile(3));
    writeFile("ts.3d3", objectFile(2, MODEL, 0, 0, 0, 0));
    writeFile("photo.3d3", photoFile());
    g_landTargetId[0] = g_waterTargetId[0] = 1;
    g_mapTargetCount = 2;
    g_mapTargets[1].nameIndex = 1;
    g_mapPlaneCount = 1;
    g_simObjects[0].weaponType = 0;
    require(load(), "a region that fits together loads");

    refuseWord("ts.3dt", tileFile(3), 14 + 2 * 8 + 6, 2, "a missing shape", load);
    g_landTargetId[0] = 2;
    refuse("a missing wreck shape on land");
    g_landTargetId[0] = 1;
    g_waterTargetId[0] = 2;
    refuse("a missing wreck shape at sea");
    g_waterTargetId[0] = 1;
    g_mapTargets[1].nameIndex = 2;
    refuse("a missing target shape");
    g_mapTargets[1].nameIndex = 1;
    for (int weapon : {-1, (int)(sizeof(sams) / sizeof(sams[0]))}) {
        g_simObjects[0].weaponType = (int16)weapon;
        refuse("a missing aircraft weapon");
    }
    g_simObjects[0].weaponType = 0;
    require(load(), "the region loads again");
}

} // namespace

int main() {
    test_headless_init();
    gameData = &game;
    commData = &comm;
    gfx_videoInit();
    gfx_initState();
    gfx_setMode13();

    dir = std::filesystem::temp_directory_path() / "f15se2-ex-asset-loader-tests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    require(setGamePath(dir.string().c_str()), "use the temporary directory");
    std::strcpy(regnStr, "ts.xxx");
    std::strcpy(regnPlhPtr, "ts.xxx");

    testGrid();
    testTiles();
    testObjects();
    testPhotoTargets();
    testAircraft();
    testModels();
    testWorld();
    testRegion();

    std::filesystem::remove_all(dir);
    std::cout << "asset_loader_behavior_tests passed\n";
    return 0;
}
