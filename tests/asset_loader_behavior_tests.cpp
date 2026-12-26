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
#include "stgen.h"
#include "stparse.h"
#include "struct.h"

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

// Two shapes of 4 bytes.
Bytes photoFile() {
    Bytes data;
    word(data, SIGNATURE_3D3);
    word(data, 2);
    word(data, 0);
    word(data, 4);
    word(data, 8);
    fill(data, 8);
    return data;
}

const size_t WORLD_HEADER = 8;

Bytes worldFile(int items, int flights) {
    Bytes data;
    word(data, 0);
    word(data, items);
    word(data, 1);
    word(data, 2);
    fill(data, (size_t)items * WORLDOBJECT_SIZE);
    word(data, flights);
    fill(data, (size_t)flights * FLIGHTUNIT_SIZE);
    fill(data, 3 * BUF7SIZE + BUF10SIZE);
    return data;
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
    require(buf3d3[2] == 5 && buf3d3[3] == 9, "both target models go behind the region's");
    refuseWord("photo.3d3", photoFile(), 0, 0x9999, "a bad signature", load);
    refuseWord("photo.3d3", photoFile(), 2, 32, "a 32nd shape", load);
    refuseWord("photo.3d3", photoFile(), 2, 1, "a target that is not in the file", load);
    refuseWord("photo.3d3", photoFile(), 4, 6, "a descending offset", load);

    writeFile("ts.3d3", objectFile(2, AIRCRAFT_MODELS_OFFSET - 8, 0, 0, 0, 0));
    require(load(), "the target models may end where the aircraft models start");
    g_aircraftModels[0] = 0x55;
    writeFile("ts.3d3", objectFile(2, AIRCRAFT_MODELS_OFFSET - 7, 0, 0, 0, 0));
    require(!load(), "target models that do not fit are refused");
    require(g_aircraftModels[0] == 0x55, "the aircraft models are left alone");

    g_targetSlots[0].flags = 0;
    g_targetSlots[1].flags = 0;
}

void testAircraft() {
    const auto load = [] { return withKey([] { return load15Flt3d3(); }); };
    const int room = WORLD3D_DATA_SIZE - AIRCRAFT_MODELS_OFFSET;
    Bytes data = objectFile(2, 5, 0, 0, 0, 0);
    data.pop_back(); // this file has no vertex tables to read
    refuseAllTruncations("15flt.3d3", data, load);
    refuseWord("15flt.3d3", data, 2, 33, "a 33rd aircraft", load);
    refuseWord("15flt.3d3", data, 8, room + 1, "too much model data", load);
    refuseWord("15flt.3d3", data, 8, 0xffff, "a huge model size", load);
    writeFile("15flt.3d3", objectFile(32, room, 0, 0, 0, 0));
    require(load(), "15flt.3d3 loads with every table full");
}

void testWorld() {
    const auto load = [] { return parseWorld("ts.wld") == nullptr; };
    const Bytes small = worldFile(3, 1);
    refuseAllTruncations("ts.wld", small, load);
    refuseWord("ts.wld", small, 2, MAX_WORLD_OBJECTS + 1, "a 76th object", load);
    refuseWord("ts.wld", small, 2, 0xffff, "a negative object count", load);
    refuseWord("ts.wld", small, 4, 4, "more ground units than objects", load);
    refuseWord("ts.wld", small, 6, 4, "a first base behind the last object", load);
    const size_t flights = WORLD_HEADER + 3 * WORLDOBJECT_SIZE;
    refuseWord("ts.wld", small, flights, MAX_FLIGHT_UNITS + 1, "a 20th aircraft", load);
    refuseWord("ts.wld", small, flights, 0xffff, "a negative aircraft count", load);

    // The names fill whatever is left of the file, up to the size of the buffer.
    Bytes full = worldFile(MAX_WORLD_OBJECTS, MAX_FLIGHT_UNITS);
    full.insert(full.end(), 2 * WORLD_BUFSZ, 'x');
    writeFile("ts.wld", full);
    require(load() && readItemSize == MAX_WORLD_OBJECTS && flightUnitCount == MAX_FLIGHT_UNITS,
            "ts.wld loads with every table full");
    require(std::strlen(wldOffsets[0]) == WORLD_BUFSZ - 1, "overlong names are cut off and terminated");

    Bytes named = small;
    for (char c : std::string("one\0two", 7)) named.push_back((uint8)c);
    writeFile("ts.wld", named);
    require(load() && std::strcmp(wldOffsets[1], "two") == 0 && *wldOffsets[2] == 0,
            "a short name table leaves nothing of the previous theater's names");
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
    testWorld();

    std::filesystem::remove_all(dir);
    std::cout << "asset_loader_behavior_tests passed\n";
    return 0;
}
