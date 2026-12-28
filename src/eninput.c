/* eninput.c — input handling */
#include "slot.h"
#include "endata.h"
#include "eninput.h"
#include "shared/common.h"

#include <stdlib.h>

void waitForKeyOrJoy(void) {
    int16 key = 0; /* the joystick button leaves it at 0, which is not Alt-Q */
    if (commonInfo->setupUseJoy == 1) {
        while (misc_checkKeyBuf() != 0 && misc_readJoyButton(0) == 0) {
        }
        if (misc_checkKeyBuf() == 0) {
            key = (int16)misc_getKey();
        }
    } else {
        key = (int16)misc_getKey();
    }
    if (key == KEYCODE_ALTQ || cbreakHit != 0) {
        cleanup();
        exit(0);
    }
}
