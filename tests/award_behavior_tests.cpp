#include "comm.h"
#include "endata.h"
#include "endtypes.h"
#include "gfx.h"
#include "inttype.h"
#include "struct.h"

#include <SDL3/SDL_iostream.h>

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

extern void showPostMissionAwards(void);
extern struct PageDesc awardPageDesc;
extern const char *rankNames[];
extern const long promoThresholds[];
extern const char *medalNames[];
extern const long medalThresholds[];

namespace {

// Behavior-sensitive constants are named here or explained at the use site.
// Remaining numeric literals are fixture data, indices, loop/math mechanics,
// or zero/null/sentinel resets.
enum AwardOriginalConstant : int {
    kCampaignNone = 0,
    kCampaignDeadDesk = 1,
    kCampaignDeath = 2,
    kTrainingMission = 1,
    kRankSecondLieutenant = 0,
    kRankFirstLieutenant = 1,
    kRankGeneral = 6,
    kPromotionFadeSteps = 6,
    kDeskFadeSteps = 3,
    kDeathFadeSteps = 2,
    kMedalFadeSteps = 10,
    kMedalHighestIndex = 4,
    kMedalSilverStarIndex = 2,
    kMedalBitBase = 1,
    kDefaultAwardColor = 7,
    kDefaultAwardFont = 1,
    kUnsetRecorderValue = -1,
    kAwardPageClearX1 = 0,
    kAwardPageClearY1 = 0,
    kAwardPageClearX2 = 319,
    kAwardPageClearY2 = 199,
    kPicBufferBytes = 8,
    kExpectedOneCall = 1,
};

struct TextCall {
    std::string text;
    int startX;
    int y;
    int endX;
};

std::vector<std::string> g_pics;
std::vector<TextCall> g_textCalls;
std::vector<int> g_fadeSteps;
int g_commitCalls = 0;
int g_flipCalls = 0;
int g_waitKeyCalls = 0;
int g_waitRetraceCalls = 0;
int g_clearCalls = 0;
int g_lastClearX1 = -1;
int g_lastClearY1 = -1;
int g_lastClearX2 = -1;
int g_lastClearY2 = -1;
std::string g_lastOpenName;
unsigned char g_picBuffer[kPicBufferBytes] = {};

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(1);
    }
}

void resetAwardState(struct GameComm &comm, struct Game &game) {
    std::memset(&comm, 0, sizeof(comm));
    std::memset(&game, 0, sizeof(game));
    commonInfo = &comm;
    gameVars = &game;
    totalPoints = 0;
    awardPageDesc.color = kDefaultAwardColor;
    awardPageDesc.font = kDefaultAwardFont;
    enStringBuffer[0] = '\0';
    g_pics.clear();
    g_textCalls.clear();
    g_fadeSteps.clear();
    g_commitCalls = 0;
    g_flipCalls = 0;
    g_waitKeyCalls = 0;
    g_waitRetraceCalls = 0;
    g_clearCalls = 0;
    g_lastClearX1 = g_lastClearY1 = g_lastClearX2 = g_lastClearY2 = kUnsetRecorderValue;
    g_lastOpenName.clear();
}

bool sawText(const char *needle) {
    for (const TextCall &call : g_textCalls) {
        if (call.text.find(needle) != std::string::npos) return true;
    }
    return false;
}

} // namespace


void FAR CDECL gfx_setFadeSteps(int steps) { g_fadeSteps.push_back(steps); }
void FAR CDECL gfx_commitPage(void) { ++g_commitCalls; }
void FAR CDECL gfx_flipPage(void) { ++g_flipCalls; }
void FAR CDECL gfx_waitRetrace(void) { ++g_waitRetraceCalls; }


SDL_IOStream *openFileWrapper(const char *filename, int) {
    g_lastOpenName = filename;
    return SDL_IOFromMem(g_picBuffer, sizeof(g_picBuffer));
}

void showPicFile(SDL_IOStream *, int) { g_pics.emplace_back(g_lastOpenName); }

void closeFileWrapper(SDL_IOStream *handle) {
    if (handle) SDL_CloseIO(handle);
}

void decodePic(SDL_IOStream *, int) {}

void drawStringCentered(struct PageDesc *, const char *str, int16 startX, int16 y, int16 endX) {
    g_textCalls.push_back({str, startX, y, endX});
}

void waitForKeyOrJoy(void) { ++g_waitKeyCalls; }

void clearRect(struct PageDesc *, int16 x1, int16 y1, int16 x2, int16 y2) {
    ++g_clearCalls;
    g_lastClearX1 = x1;
    g_lastClearY1 = y1;
    g_lastClearX2 = x2;
    g_lastClearY2 = y2;
}

int main() {
    struct GameComm comm = {};
    struct Game game = {};

    resetAwardState(comm, game);
    comm.trainingFlag = kTrainingMission;
    game.rank = kRankSecondLieutenant;
    game.totalScore = promoThresholds[kRankSecondLieutenant] + 1;
    totalPoints = medalThresholds[kMedalHighestIndex] + 1;
    showPostMissionAwards();
    require(game.rank == kRankSecondLieutenant && game.medals == 0 &&
                g_pics.empty() && g_commitCalls == 0 && g_waitKeyCalls == 0,
            "showPostMissionAwards skips all awards for original training missions");
    require(g_clearCalls == 1 && g_flipCalls == 1,
            "showPostMissionAwards still clears and flips the award page for training missions");

    resetAwardState(comm, game);
    std::strcpy(game.pilotName, "ACE");
    game.careerState = kCampaignDeadDesk;
    showPostMissionAwards();
    require(g_fadeSteps.size() == 1 && g_fadeSteps[0] == kDeskFadeSteps &&
                g_pics.size() == 1 && g_pics[0] == "desk.pic",
            "showPostMissionAwards shows the original desk-job picture for careerState 1");
    require(sawText("desk job") && sawText("ACE"),
            "showPostMissionAwards writes original desk-job message and pilot name");
    require(awardPageDesc.color == kDefaultAwardColor && awardPageDesc.font == kDefaultAwardFont,
            "showPostMissionAwards restores original award color and font after desk-job name");
    require(g_commitCalls == 1 && g_waitKeyCalls == 1,
            "showPostMissionAwards displays exactly one desk-job award page");

    resetAwardState(comm, game);
    game.careerState = kCampaignDeath;
    showPostMissionAwards();
    require(g_fadeSteps.size() == 1 && g_fadeSteps[0] == kDeathFadeSteps &&
                g_pics.size() == 1 && g_pics[0] == "death.pic",
            "showPostMissionAwards shows the original death picture for careerState 2");
    require(sawText("horrible crash") && g_commitCalls == 1 && g_waitKeyCalls == 1,
            "showPostMissionAwards writes and waits on the original death message");

    resetAwardState(comm, game);
    game.careerState = kCampaignNone;
    game.rank = kRankSecondLieutenant;
    game.totalScore = promoThresholds[kRankSecondLieutenant] + 1;
    totalPoints = medalThresholds[kMedalSilverStarIndex] + 1;
    showPostMissionAwards();
    require(game.rank == kRankFirstLieutenant,
            "showPostMissionAwards promotes when total score strictly exceeds original threshold");
    require(game.medals == (kMedalBitBase << kMedalSilverStarIndex),
            "showPostMissionAwards awards the highest original medal below mission score");
    require(g_fadeSteps.size() == 2 && g_fadeSteps[0] == kPromotionFadeSteps &&
                g_fadeSteps[1] == kMedalFadeSteps,
            "showPostMissionAwards uses original promotion and medal fade steps");
    require(g_pics.size() == 2 && g_pics[0] == "promo.pic" && g_pics[1] == "medal.pic",
            "showPostMissionAwards shows promotion before medal like the original");
    require(sawText(rankNames[kRankFirstLieutenant]) && sawText(medalNames[kMedalSilverStarIndex]),
            "showPostMissionAwards writes original promotion and medal names");
    require(g_commitCalls == 2 && g_waitKeyCalls == 2 && g_waitRetraceCalls == 1,
            "showPostMissionAwards waits once for each displayed award and retraces before medal");

    resetAwardState(comm, game);
    game.rank = kRankSecondLieutenant;
    game.totalScore = promoThresholds[kRankSecondLieutenant];
    totalPoints = medalThresholds[0];
    showPostMissionAwards();
    require(game.rank == kRankSecondLieutenant && game.medals == 0 &&
                g_pics.empty() && g_commitCalls == 0 && g_waitKeyCalls == 0,
            "showPostMissionAwards requires strict greater-than thresholds for promotion and medal");

    resetAwardState(comm, game);
    game.rank = kRankGeneral;
    game.totalScore = promoThresholds[kRankGeneral - 1] + 100000L;
    totalPoints = medalThresholds[kMedalHighestIndex] + 1;
    game.medals = kMedalBitBase << kMedalHighestIndex;
    showPostMissionAwards();
    require(game.rank == kRankGeneral && game.medals == (kMedalBitBase << kMedalHighestIndex) &&
                g_pics.empty(),
            "showPostMissionAwards does not promote generals or re-award existing medals");

    require(g_clearCalls == 1 && g_lastClearX1 == kAwardPageClearX1 &&
                g_lastClearY1 == kAwardPageClearY1 &&
                g_lastClearX2 == kAwardPageClearX2 &&
                g_lastClearY2 == kAwardPageClearY2,
            "showPostMissionAwards always clears the original full award page rectangle");

    std::cout << "award_behavior_tests passed\n";
    return 0;
}
