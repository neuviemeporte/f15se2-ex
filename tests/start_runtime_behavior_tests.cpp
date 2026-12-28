#include "shared/common.h"
#include "stdata.h"
#include "stsprit.h"
#include "struct.h"

extern struct SpriteParams spriteParams;

#include <cstdlib>
#include <iostream>

namespace {

// Behavior-sensitive constants are named here or explained at the use site.
// Remaining numeric literals are fixture data, indices, loop/math mechanics,
// or zero/null/sentinel resets.
enum StartRuntimeOriginalConstant : int {
    kMenuSpriteHandle = 0x1357,
    kSpritePage = 1,
    kSpriteDstX = 22,
    kSpriteDstY = 33,
    kSpriteSrcX = 44,
    kSpriteSrcY = 55,
    kSpriteWidth = 66,
    kSpriteHeight = 77,
    kSpriteFlags = 0x10,
    kSpriteByte12 = 0x6D,
    kSpriteByte16 = 0x3F,
    kSpriteByte17 = 0x01,
    kExpectedOneCall = 1,
    kTestFailureExitCode = 1,
};

int g_blitCalls = 0;
struct SpriteParams *g_lastSpriteParams = nullptr;

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(kTestFailureExitCode);
    }
}

void resetRuntimeState() {
    g_blitCalls = 0;
    g_lastSpriteParams = nullptr;
    menuSpritesSeg = kMenuSpriteHandle;
}

} // namespace

int FAR CDECL gfx_blitSprite(struct SpriteParams *spritePtr) {
    ++g_blitCalls;
    g_lastSpriteParams = spritePtr;
    return 0;
}

int main() {
    resetRuntimeState();
    showSprite(kSpritePage, kSpriteDstX, kSpriteDstY,
               kSpriteSrcX, kSpriteSrcY, kSpriteWidth, kSpriteHeight);
    require(g_blitCalls == kExpectedOneCall && g_lastSpriteParams == &spriteParams,
            "showSprite submits the original global sprite descriptor to the gfx blitter");
    require(spriteParams.bufPtr == kMenuSpriteHandle &&
                spriteParams.srcX == kSpriteSrcX &&
                spriteParams.srcY == kSpriteSrcY &&
                spriteParams.page == kSpritePage &&
                spriteParams.dstX == kSpriteDstX &&
                spriteParams.dstY == kSpriteDstY &&
                spriteParams.width == kSpriteWidth &&
                spriteParams.height == kSpriteHeight &&
                spriteParams.flags == kSpriteFlags,
            "showSprite fills the original sprite descriptor fields");
    require(spriteParams.byte12 == kSpriteByte12 &&
                spriteParams.byte16 == kSpriteByte16 &&
                spriteParams.byte17 == kSpriteByte17,
            "showSprite preserves original sprite descriptor constant bytes");

    std::cout << "start_runtime_behavior_tests passed\n";
    return 0;
}
