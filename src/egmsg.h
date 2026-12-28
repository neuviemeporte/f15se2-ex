#ifndef F15_SE2_EGMSG
#define F15_SE2_EGMSG
/* Bounded building of the message in stringBuffer; text that does not fit is cut off. */
#include "egdata.h"
#include <SDL3/SDL_stdinc.h>

static inline void msgSet(const char *text) {
    SDL_strlcpy(stringBuffer, text, sizeof(stringBuffer));
}

static inline void msgAdd(const char *text) {
    SDL_strlcat(stringBuffer, text, sizeof(stringBuffer));
}

static inline void msgAddInt(int value) {
    char digits[12];
    SDL_snprintf(digits, sizeof(digits), "%d", value);
    msgAdd(digits);
}

#endif /* F15_SE2_EGMSG */
