#include "shared/common.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#if !defined(_WIN32)
#include <sys/wait.h>
#include <unistd.h>
#endif

/* file_io helpers not surfaced through common.h. */
extern int fileReadRaw(SDL_IOStream *io, void *dst, int count);
extern void errorAndExit(const char *msg);

namespace {

// Behavior-sensitive constants are named here or explained at the use site.
// Remaining numeric literals are fixture data, indices, or sentinel resets.
enum FileIoOriginalConstant : int {
    kDosReadMode = 0,
    kReadWholeRemainingStream = -1,
    kNullStreamError = -1,
    kZeroSizedTransferResult = 0,
    kUpperDatItemSize = 2,
    kUpperDatItemCount = 2,
    kUpperDatBytesRead = 4,
    kUpperDatRemainingBytes = 2,
    kNullTransferItemSize = 0,
    kNullTransferItemCount = 5,
    kSingleByte = 1,
    kErrorExitStatus = 1,
    kScratchBufferBytes = 8,
};

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(1);
    }
}

std::string readWholeFile(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

} // namespace

int main() {
    const auto oldCwd = std::filesystem::current_path();
    const auto testDir = std::filesystem::temp_directory_path() / "f15se2-ex-file-io-tests";
    std::filesystem::remove_all(testDir);
    std::filesystem::create_directories(testDir);
    std::filesystem::current_path(testDir);

    {
        std::ofstream out("UPPER.DAT", std::ios::binary);
        out << "abcdef";
    }

    // openFile resolves DOS-style uppercase asset names case-insensitively.
    SDL_IOStream *input = openFile("upper.dat", kDosReadMode);
    require(input != nullptr, "openFile resolves DOS-style uppercase asset names");
    char buf[kScratchBufferBytes] = {};
    require(fileRead(buf, kUpperDatItemSize, kUpperDatItemCount, input) == kUpperDatItemCount,
            "fileRead returns whole item count");
    require(std::string(buf, kUpperDatBytesRead) == "abcd", "fileRead transfers requested bytes");
    require(fileReadRaw(input, buf, kReadWholeRemainingStream) == kUpperDatRemainingBytes,
            "fileReadRaw negative count reads remaining stream bytes");
    fileClose(input);

    // writeSaveFile replaces the whole file and leaves no temporary file behind.
    const auto saveDir = testDir / "saves";
    std::filesystem::create_directories(saveDir);
    setSavePath(saveDir.string().c_str());
    require(writeSaveFile("Save", "123456", 6), "writeSaveFile creates a file");
    require(writeSaveFile("Save", "XY", 2), "writeSaveFile replaces an existing file");
    require(readWholeFile(saveDir / "Save") == "XY", "writeSaveFile persisted exactly the new bytes");
    require(!std::filesystem::exists(saveDir / "Save.tmp"), "writeSaveFile removes its temporary file");
    require(readSaveFile("Save", buf, 2, false) && std::string(buf, 2) == "XY", "readSaveFile reads it back");
    require(!readSaveFile("Save", buf, 3, false), "readSaveFile rejects a short file");
    require(!readSaveFile("Save", buf, 2, true), "readSaveFile does not find it in the game directory");

    // Null/zero-size guards: the I/O helpers reject bad streams before dereferencing.
    require(fileReadRaw(nullptr, buf, kSingleByte) == kNullStreamError,
            "fileReadRaw reports null stream");
    require(fileRead(buf, kNullTransferItemSize, kNullTransferItemCount, nullptr) == kZeroSizedTransferResult,
            "fileRead handles null/zero-size reads");
    fileClose(nullptr);

    // errorAndExit prints its '$'-terminated message and exits with the fatal status.
    // fork/waitpid observe the child's exit code, so this subtest is POSIX-only.
#if !defined(_WIN32)
    {
        const pid_t pid = fork();
        require(pid >= 0, "test should be able to fork for errorAndExit behavior");
        if (pid == 0) {
            char fatalMessage[] = {'F', 'A', 'T', 'A', 'L', '$', 0};
            errorAndExit(fatalMessage);
            std::exit(0); /* must not be reached */
        }
        int status = 0;
        require(waitpid(pid, &status, 0) == pid,
                "test should be able to wait for errorAndExit child process");
        require(WIFEXITED(status) && WEXITSTATUS(status) == kErrorExitStatus,
                "errorAndExit preserves the original fatal exit status");
    }
#else
    std::cout << "file_io_behavior_tests: skipping errorAndExit fork check on Windows\n";
#endif

    std::filesystem::current_path(oldCwd);
    std::filesystem::remove_all(testDir);

    std::cout << "file_io_behavior_tests passed\n";
    return 0;
}
