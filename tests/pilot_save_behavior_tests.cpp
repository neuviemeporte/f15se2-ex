// Pilot roster save file: loading, validation and failed saves.
#include "comm.h"
#include "const.h"
#include "shared/common.h"
#include "stdata.h"
#include "struct.h"
#include "sttypes.h"

extern int selectedPilotNo;
extern struct Pilot hallOfFame[];

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

bool setGamePath(const char *path);
void loadHallfame(void);
void saveHallfame();

namespace {

namespace fs = std::filesystem;

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(1);
    }
}

std::string readWholeFile(const fs::path &path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void writeWholeFile(const fs::path &path, const std::string &data) {
    std::ofstream out(path, std::ios::binary);
    out << data;
}

void setRoster(const char *firstName, int selected) {
    std::memset(hallOfFame, 0, HALLFAME_SLOTS * sizeof(struct Pilot));
    std::strcpy(hallOfFame[0].name, firstName);
    hallOfFame[0].totalScore = 0x12345678;
    hallOfFame[7].bestScore = 0xABCD;
    hallOfFame[7].difficulty = 3;
    selectedPilotNo = selected;
}

bool rosterIs(const char *firstName, int selected) {
    return std::strcmp(hallOfFame[0].name, firstName) == 0 && selectedPilotNo == selected;
}

// The roster in memory must survive a file that is not acceptable.
void requireRejected(const fs::path &file, const std::string &data, const char *message) {
    writeWholeFile(file, data);
    setRoster("Memory", 2);
    loadHallfame();
    require(rosterIs("Memory", 2), message);
}

} // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / "f15se2-ex-pilot-save-tests";
    fs::remove_all(root);
    const fs::path gameDir = root / "game", saveDir = root / "save";
    fs::create_directories(gameDir);
    fs::create_directories(saveDir);
    require(setGamePath(gameDir.string().c_str()), "use the temporary game directory");
    setSavePath(saveDir.string().c_str());
    const fs::path saveFile = saveDir / "HallFame";

    // Round trip, in the original layout: a 16-bit slot and eight 32-byte records.
    setRoster("Saved", 5);
    saveHallfame();
    const std::string saved = readWholeFile(saveFile);
    require(saved.size() == 258, "the file has the original size");
    require(saved[0] == 5 && saved[1] == 0, "the file starts with the selected slot");
    require(std::memcmp(&saved[2], "Saved", 6) == 0, "the first record follows the slot");
    require(std::memcmp(&saved[2 + 0x16], "\x78\x56\x34\x12", 4) == 0, "the score is at its original offset");
    setRoster("Other", 0);
    hallOfFame[7].bestScore = 0;
    loadHallfame();
    require(rosterIs("Saved", 5), "the roster is read back");
    require(hallOfFame[7].bestScore == 0xABCD && hallOfFame[7].difficulty == 3, "the last record is read back");

    // Damaged files.
    requireRejected(saveFile, "", "an empty file is rejected");
    requireRejected(saveFile, saved.substr(0, 257), "a truncated file is rejected");
    std::string bad = saved;
    bad[0] = 8;
    requireRejected(saveFile, bad, "a slot above 7 is rejected");
    bad[0] = bad[1] = '\xff';
    requireRejected(saveFile, bad, "a negative slot is rejected");
    bad = saved;
    std::memset(&bad[2], 'A', PILOT_NAME_SIZE);
    requireRejected(saveFile, bad, "an unterminated name is rejected");
    bad = saved;
    bad[2 + 0x1c] = 7;
    requireRejected(saveFile, bad, "an unknown rank is rejected");

    // The game directory is the fallback for a missing or damaged save, and is not
    // written to.
    std::string original = saved;
    std::memcpy(&original[2], "Origs", 5);
    writeWholeFile(gameDir / "HALLFAME", original);
    loadHallfame();
    require(rosterIs("Origs", 5), "a damaged save falls back to the game directory");
    fs::remove(saveFile);
    setRoster("Memory", 2);
    loadHallfame();
    require(rosterIs("Origs", 5), "a missing save falls back to the game directory");
    setRoster("Newer", 1);
    saveHallfame();
    require(readWholeFile(gameDir / "HALLFAME") == original, "saving leaves the game directory alone");
    setRoster("Memory", 2);
    loadHallfame();
    require(rosterIs("Newer", 1), "the save wins over the game directory");

    // A save that can't be written. A directory in place of the temporary file fails
    // for every user, unlike removed write permission.
    const std::string before = readWholeFile(saveFile);
    fs::create_directories(saveDir / "HallFame.tmp");
    setRoster("Unsaved", 3);
    saveHallfame();
    require(readWholeFile(saveFile) == before, "a failed save keeps the existing file");
    loadHallfame();
    require(rosterIs("Unsaved", 3), "the unsaved roster is not replaced by the older file");
    fs::remove_all(saveDir / "HallFame.tmp");
    saveHallfame();
    setRoster("Memory", 2);
    loadHallfame();
    require(rosterIs("Unsaved", 3), "the next save succeeds");

    // A missing directory fails too.
    setSavePath((root / "missing").string().c_str());
    saveHallfame();
    require(!fs::exists(root / "missing"), "saving to a missing directory fails");

#if !defined(_WIN32)
    // Renaming over a directory fails after the data was written.
    const fs::path blockedDir = root / "blocked";
    fs::create_directories(blockedDir / "HallFame");
    setSavePath(blockedDir.string().c_str());
    saveHallfame();
    require(!fs::exists(blockedDir / "HallFame.tmp"), "a failed rename removes the temporary file");

    const fs::path readOnlyDir = root / "readonly";
    fs::create_directories(readOnlyDir);
    fs::permissions(readOnlyDir, fs::perms::owner_read | fs::perms::owner_exec);
    setSavePath(readOnlyDir.string().c_str());
    saveHallfame();
    const bool wroteAnyway = fs::exists(readOnlyDir / "HallFame"); // root ignores permissions
    setRoster("Memory", 2);
    loadHallfame();
    if (!wroteAnyway) require(rosterIs("Memory", 2), "an unwritable directory leaves the roster unsaved");
    fs::permissions(readOnlyDir, fs::perms::owner_all);
#endif

    fs::remove_all(root);
    std::cout << "pilot_save_behavior_tests passed\n";
    return 0;
}
