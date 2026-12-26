#include "shared/common.h"
#include "stdata.h"

#include <dos.h>

#include <cstdlib>
#include <cstring>
#include <iostream>

const char *parseGrid(void);
const char *parseGridTerrain(void);
const char *parseTerrain(char *filename);
void replaceExtension(char *path, const char *source);

namespace {

// Behavior-sensitive constants are named here or explained at the use site.
// Remaining numeric literals are fixture data, indices, loop/math mechanics,
// or zero/null/sentinel resets.
enum StartParseOriginalConstant : int {
    kGridEntryCount = 16,
    kGridBuf2Size = 0x100,
    kGridBuf3Size = 0x200,
    kGridBuf4Size = 0x200,
    kGridBuf5Size = 0x200,
    kOpenModeRead = 0,
    kGridMagic = 0x3232,
    kTerrainMagic = 0x3131,
    kBadSignature = 0x1111,
    kTerrainLevelCount = 5,
    kTerrainTileLimit = 32,
    kTerrainOverflowTileCount = 600,
    kGoodGridBuf1Byte = 0x11,
    kGoodGridBuf2Byte = 0x12,
    kGoodGridBuf3Byte = 0x13,
    kGoodGridBuf4Byte = 0x14,
    kGoodGridBuf5Byte = 0x15,
    kGoodGridScriptBytes = 2 + kGridEntryCount + kGridBuf2Size +
                           kGridBuf3Size + kGridBuf4Size + kGridBuf5Size,
    kExpectedOneCall = 1,
    kDirtyByte = 0xA5,
    kTerrainClean = 0,
    kTestFailureExitCode = 1,
};

int g_openCalls = 0;
int g_closeCalls = 0;
const char *g_lastOpenName = nullptr;
int g_lastOpenMode = 0;
    const uint8 *g_scriptedFileData = nullptr;
    size_t g_scriptedFileSize = 0;
    size_t g_scriptedFileOffset = 0;
    SDL_IOStream *g_scriptedHandle = reinterpret_cast<SDL_IOStream *>(static_cast<uintptr_t>(1));

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(kTestFailureExitCode);
    }
}

void resetParseState() {
    g_openCalls = 0;
    g_closeCalls = 0;
    g_lastOpenName = nullptr;
    g_lastOpenMode = 0;
    g_scriptedFileData = nullptr;
    g_scriptedFileSize = 0;
    g_scriptedFileOffset = 0;
    terrainDirtyFlag = 1;
    std::memset(gridBuf1, kDirtyByte, kGridEntryCount);
    std::memset(gridBuf2, kDirtyByte, kGridBuf2Size);
    std::memset(gridBuf3, kDirtyByte, kGridBuf3Size);
    std::memset(gridBuf4, kDirtyByte, kGridBuf4Size);
    std::memset(gridBuf5, kDirtyByte, kGridBuf5Size);
}

bool failedWith(const char *error, const char *expected) {
    return error != nullptr && std::strcmp(error, expected) == 0 && g_closeCalls == kExpectedOneCall;
}

    void setScriptedFile(const uint8 *data, size_t size) {
        g_scriptedFileData = data;
        g_scriptedFileSize = size;
        g_scriptedFileOffset = 0;
    }

    void appendWord(uint8 *data, size_t &offset, uint16 value) {
        data[offset++] = static_cast<uint8>(value & 0xFF);
        data[offset++] = static_cast<uint8>(value >> 8);
    }

} // namespace

SDL_IOStream *openFile(const char *filename, int mode) {
    ++g_openCalls;
    g_lastOpenName = filename;
    g_lastOpenMode = mode;
    return g_scriptedFileData ? g_scriptedHandle : nullptr;
}

void fileClose(SDL_IOStream *) { ++g_closeCalls; }

size_t fileRead(void *ptr, size_t size, size_t count, SDL_IOStream *) {
    const size_t requested = size * count;
    size_t available = 0;
    if (g_scriptedFileOffset < g_scriptedFileSize) {
        available = g_scriptedFileSize - g_scriptedFileOffset;
    }
    const size_t copied = requested < available ? requested : available;
    if (copied != 0) {
        std::memcpy(ptr, g_scriptedFileData + g_scriptedFileOffset, copied);
    }
    if (copied < requested) {
        std::memset(static_cast<uint8 *>(ptr) + copied, 0, requested - copied);
    }
    g_scriptedFileOffset += copied;
    return size == 0 ? 0 : copied / size;
}

void mystrcpy(char *dest, const char *source) {
    std::strcpy(dest, source);
}

int main() {
    const char *error;
    char pathWithDot[] = "REGN.XYZ";
    char pathWithoutDot[12] = "REGN";

    replaceExtension(pathWithDot, ".3dG");
    require(std::strcmp(pathWithDot, "REGN.3dG") == 0,
            "replaceExtension overwrites the original extension at the first dot");

    replaceExtension(pathWithoutDot, ".3dT");
    require(std::strcmp(pathWithoutDot, "REGN.3dT") == 0,
            "replaceExtension appends the extension when no dot is present");

    resetParseState();
    std::strcpy(regnPlhPtr, "REGN.XYZ");
    error = parseGrid();
    require(g_openCalls == kExpectedOneCall &&
                std::strcmp(g_lastOpenName, "REGN.3dG") == 0 &&
                g_lastOpenMode == kOpenModeRead,
            "parseGrid opens the original .3dG filename in read mode");
    require(error != nullptr && std::strcmp(error, "Open Error on *.3DG") == 0 && g_closeCalls == 0,
            "parseGrid reports a missing file");

    resetParseState();
    std::strcpy(regnPlhPtr, "REGN.XYZ");
    error = parseTerrain(regnPlhPtr);
    require(g_openCalls == kExpectedOneCall &&
                std::strcmp(g_lastOpenName, "REGN.3dT") == 0 &&
                g_lastOpenMode == kOpenModeRead,
            "parseTerrain opens the original .3dT filename in read mode");
    require(error != nullptr && std::strcmp(error, "Open Error on *.3DT") == 0 && g_closeCalls == 0,
            "parseTerrain reports a missing file");

    resetParseState();
    {
        uint8 badGrid[] = {static_cast<uint8>(kBadSignature & 0xFF),
                           static_cast<uint8>(kBadSignature >> 8)};
        setScriptedFile(badGrid, sizeof(badGrid));
        std::strcpy(regnPlhPtr, "REGN.XYZ");
        error = parseGrid();
    }
    require(failedWith(error, "Bad Grid file format."),
            "parseGrid bad-signature path reports it and closes the file");

    resetParseState();
    {
        uint8 goodGrid[kGoodGridScriptBytes] = {};
        size_t offset = 0;
        appendWord(goodGrid, offset, kGridMagic);
        std::memset(goodGrid + offset, kGoodGridBuf1Byte, kGridEntryCount);
        offset += kGridEntryCount;
        std::memset(goodGrid + offset, kGoodGridBuf2Byte, kGridBuf2Size);
        offset += kGridBuf2Size;
        std::memset(goodGrid + offset, kGoodGridBuf3Byte, kGridBuf3Size);
        offset += kGridBuf3Size;
        std::memset(goodGrid + offset, kGoodGridBuf4Byte, kGridBuf4Size);
        offset += kGridBuf4Size;
        std::memset(goodGrid + offset, kGoodGridBuf5Byte, kGridBuf5Size);
        setScriptedFile(goodGrid, sizeof(goodGrid));
        std::strcpy(regnPlhPtr, "REGN.XYZ");
        error = parseGrid();
    }
    require(error == nullptr && g_closeCalls == kExpectedOneCall &&
                gridBuf1[0] == kGoodGridBuf1Byte &&
                gridBuf2[0] == kGoodGridBuf2Byte &&
                gridBuf3[0] == kGoodGridBuf3Byte &&
                gridBuf4[0] == kGoodGridBuf4Byte &&
                gridBuf5[0] == kGoodGridBuf5Byte,
            "parseGrid valid-file path reads the original five grid buffers");

    resetParseState();
    {
        uint8 badTerrain[] = {static_cast<uint8>(kBadSignature & 0xFF),
                              static_cast<uint8>(kBadSignature >> 8)};
        setScriptedFile(badTerrain, sizeof(badTerrain));
        std::strcpy(regnPlhPtr, "REGN.XYZ");
        error = parseTerrain(regnPlhPtr);
    }
    require(failedWith(error, "Bad Tile file format."),
            "parseTerrain bad-signature path reports it and closes the file");

    resetParseState();
    {
        uint8 tooManyTiles[2 + kTerrainLevelCount * 2] = {};
        size_t offset = 0;
        appendWord(tooManyTiles, offset, kTerrainMagic);
        appendWord(tooManyTiles, offset, kTerrainTileLimit + 1);
        for (int idx = 1; idx < kTerrainLevelCount; ++idx) {
            appendWord(tooManyTiles, offset, 0);
        }
        setScriptedFile(tooManyTiles, sizeof(tooManyTiles));
        std::strcpy(regnPlhPtr, "REGN.XYZ");
        error = parseTerrain(regnPlhPtr);
    }
    require(failedWith(error, "Too many tiles."),
            "parseTerrain reports too many tiles and closes the file");

    resetParseState();
    {
        static uint8 tooMuchData[2 + kTerrainLevelCount * 2 + 2 + kTerrainOverflowTileCount * 8] = {};
        size_t offset = 0;
        appendWord(tooMuchData, offset, kTerrainMagic);
        appendWord(tooMuchData, offset, 1);
        for (int idx = 1; idx < kTerrainLevelCount; ++idx) {
            appendWord(tooMuchData, offset, 0);
        }
        appendWord(tooMuchData, offset, kTerrainOverflowTileCount);
        setScriptedFile(tooMuchData, sizeof(tooMuchData));
        std::strcpy(regnPlhPtr, "REGN.XYZ");
        error = parseTerrain(regnPlhPtr);
    }
    require(failedWith(error, "Too much tile data"),
            "parseTerrain reports too much tile data and closes the file");

    /* 0x0105 has a valid low byte, so the whole word has to be checked. */
    for (int badShape : {MAX_REGION_SHAPES, 0x0105, 0xFF05}) {
        resetParseState();
        uint8 badTile[2 + kTerrainLevelCount * 2 + 2 + 8] = {};
        size_t offset = 0;
        appendWord(badTile, offset, kTerrainMagic);
        appendWord(badTile, offset, 1);
        for (int idx = 1; idx < kTerrainLevelCount; ++idx) {
            appendWord(badTile, offset, 0);
        }
        appendWord(badTile, offset, 1); /* objects in the tile */
        appendWord(badTile, offset, 0);
        appendWord(badTile, offset, 0);
        appendWord(badTile, offset, 0);
        appendWord(badTile, offset, badShape);
        setScriptedFile(badTile, sizeof(badTile));
        std::strcpy(regnPlhPtr, "REGN.XYZ");
        error = parseTerrain(regnPlhPtr);
        require(failedWith(error, "Bad shape in tile file."),
                "parseTerrain refuses a shape index outside the region's shapes");
    }

    resetParseState();
    std::strcpy(regnPlhPtr, "REGN.XYZ");
    error = parseGridTerrain();
    require(g_openCalls == kExpectedOneCall && error != nullptr &&
                std::strcmp(error, "Open Error on *.3DG") == 0,
            "parseGridTerrain stops when the grid is missing");
    require(terrainDirtyFlag == kTerrainClean,
            "parseGridTerrain clears the original terrain dirty flag after parsing");

    std::cout << "start_parse_behavior_tests passed\n";
    return 0;
}
