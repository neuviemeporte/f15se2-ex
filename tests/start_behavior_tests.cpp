// Mission-generation behaviour, de-generated to the deterministic core.
//
// The original auto-generated test was a 2600-line all-spy harness that pinned
// the exact DOS I/O / gfx / pilot-roster call sequence of the whole START
// mission generator. That machinery is gone or rewritten and
// the file/input paths block or need on-disk assets, so they can't run headless.
//
// What is still worth guarding is the pure math the generator relies on:
// distance approximation, bearing computation, value clamping, and the grid-
// reference formatting shown in the briefing. Those are deterministic (no RNG
// sensitivity, no I/O), so they link the real code and assert exact results.
#include "stmain.h"
#include "comm.h"
#include "const.h"
#include "inttype.h"
#include "sttypes.h"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

int rangeApprox(int dx, int dy);
int16 computeBearing(int16 dx, int16 dy);
int16 clampRange(int16 val, int16 lo, int16 hi);
char *formatGridRef(int16 wx, int16 wy);
void advanceCampaign(int16 missionFlown);

namespace {

enum StartOriginalConstant : int {
    kLibyaTheater = 0,
    kNorthCapeTheater = 5,
    kBearingMask = 0xFFFF,
    // 45-degree diagonals: byte-exact outputs of the original bearing polynomial.
    kBearingNortheast = 0x204D,
    kBearingSoutheast = 0x5FB3,
    kBearingSouthwest = 0xA04D,
    kBearingNorthwest = 0xDFB3,
    kDistanceCap = 0x7FFF,
    kTestFailureExitCode = 1,
};

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(kTestFailureExitCode);
    }
}

int bearing16(int dx, int dy) { return computeBearing(dx, dy) & kBearingMask; }

// Reference reimplementation of formatGridRef (reads gameVars->theater), used to
// cross-check the real function without pinning a hand-computed string.
std::string expectedGridRef(int16 wx, int16 wy, int theater) {
    char buf[5] = {};
    int gridOffX = 0, gridOffY = 0;
    switch (theater) {
    case 0: std::strcpy(buf, "TD00"); gridOffX = 6; gridOffY = 4; break;
    case 1: std::strcpy(buf, "JZ00"); break;
    case 2: std::strcpy(buf, "XV00"); break;
    case 3: std::strcpy(buf, "ES00"); break;
    case 4: std::strcpy(buf, "WX00"); break;
    case 5: std::strcpy(buf, "CC00"); gridOffX = 3; gridOffY = 5; break;
    case 6: std::strcpy(buf, "HZ00"); break;
    default: return "";
    }
    int gx = (((wx >> WORLD_COORD_SHIFT) * 20) >> 10) + gridOffX;
    while (gx > 9) { gx -= 10; buf[0]++; }
    buf[2] += static_cast<char>(gx);
    int gy = (((wy >> WORLD_COORD_SHIFT) * 20) >> 10) + gridOffY;
    while (gy > 9) { gy -= 10; buf[1]--; }
    buf[3] += static_cast<char>(9 - gy);
    return buf;
}

std::string gridRef(int16 wx, int16 wy, int theater, struct Game &game) {
    game.theater = static_cast<int16>(theater);
    gameVars = &game;
    return std::string(formatGridRef(wx, wy));
}

void testCampaign() {
    struct GameComm comm = {};
    struct Game game = {};
    commonInfo = &comm;
    gameVars = &game;

    game.theater = THEATER_LIBYA;
    game.difficulty = DIFFICULTY_PILOT;
    advanceCampaign(1);
    require(game.theater == THEATER_PERSIAN_GULF && game.difficulty == DIFFICULTY_PILOT,
            "a flown mission moves on to the next theater");

    game.theater = THEATER_MIDDLE_EAST;
    advanceCampaign(1);
    require(game.theater == THEATER_LIBYA && game.difficulty == DIFFICULTY_VETERAN,
            "the tour starts over at a higher difficulty");

    game.theater = THEATER_MIDDLE_EAST;
    game.difficulty = MAX_DIFFICULTY;
    advanceCampaign(1);
    require(game.theater == THEATER_LIBYA && game.difficulty == MAX_DIFFICULTY,
            "the difficulty stops at the highest level");

    game.theater = THEATER_DESERT_STORM;
    game.difficulty = DIFFICULTY_PILOT;
    advanceCampaign(1);
    require(game.theater == THEATER_DESERT_STORM && game.difficulty == DIFFICULTY_PILOT,
            "scenario disk theaters are not part of the tour");

    game.theater = THEATER_VIETNAM;
    advanceCampaign(0);
    require(game.theater == THEATER_VIETNAM, "nothing changes when no mission was flown");
    comm.trainingFlag = 1;
    advanceCampaign(1);
    require(game.theater == THEATER_VIETNAM, "a training mission does not advance the tour");
    comm.trainingFlag = 0;
    game.careerState = 1;
    advanceCampaign(1);
    require(game.theater == THEATER_VIETNAM, "the tour stops when the career has ended");
}

} // namespace

int main() {
    std::srand(0x12345);
    const int unseeded = std::rand();
    std::srand(0x12345);
    initGraphics();
    require(std::rand() != unseeded, "initGraphics seeds the RNG");

    testCampaign();

    // rangeApprox: half the shorter axis plus the longer, capped at 0x7fff.
    require(rangeApprox(30, 40) == 55 && rangeApprox(40, 30) == 55,
            "approxDistance is symmetric in its axes");
    require(rangeApprox(-30, -40) == 55,
            "approxDistance ignores sign");
    require(rangeApprox(30000, 30000) == kDistanceCap,
            "approxDistance saturates at the original 0x7fff ceiling");

    // computeBearing: cardinal directions land on the exact 16-bit compass points.
    require(bearing16(0, 1) == BEARING_NORTH, "calcBearing north");
    require(bearing16(1, 0) == BEARING_EAST, "calcBearing east");
    require(bearing16(0, -1) == BEARING_SOUTH, "calcBearing south");
    require(bearing16(-1, 0) == BEARING_WEST, "calcBearing west");
    // 45-degree diagonals reproduce the original bearing polynomial per quadrant.
    require(bearing16(100, 100) == kBearingNortheast, "calcBearing northeast diagonal");
    require(bearing16(100, -100) == kBearingSoutheast, "calcBearing southeast diagonal");
    require(bearing16(-100, -100) == kBearingSouthwest, "calcBearing southwest diagonal");
    require(bearing16(-100, 100) == kBearingNorthwest, "calcBearing northwest diagonal");

    // clampRange: hi cap, pass-through, lo floor, and the original underflow wrap.
    require(clampRange(20, -10, 10) == 10, "clampValue caps above hi");
    require(clampRange(5, -10, 10) == 5, "clampValue passes in-range values");
    require(clampRange(-20, -10, 10) == -10, "clampValue floors above the -16384 wrap");
    require(clampRange(-16384, -10, 10) == 10,
            "clampValue wraps to hi at/below the original -0x4000 threshold");

    // formatGridRef: briefing grid label, cross-checked against the reference.
    struct Game game = {};
    require(gridRef(0x2000, 0x3000, kLibyaTheater, game) ==
                expectedGridRef(0x2000, 0x3000, kLibyaTheater),
            "formatGridRef matches the Libya grid layout");
    require(gridRef(0, 0, kLibyaTheater, game) ==
                expectedGridRef(0, 0, kLibyaTheater),
            "formatGridRef handles the Libya origin cell");
    require(gridRef(0x2000, 0x3000, kNorthCapeTheater, game) ==
                expectedGridRef(0x2000, 0x3000, kNorthCapeTheater),
            "formatGridRef matches the North Cape grid layout");

    std::cout << "start_behavior_tests passed\n";
    return 0;
}
