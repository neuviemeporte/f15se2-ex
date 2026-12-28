/*
 * ovlimpl.c - the keyboard functions of slot.h. The joystick button is in joystick.c, the sound in asound/asound_sdl.c.
 */

#include "inttype.h"
#include "comm.h"
#include "const.h"
#include "input.h"
#include <dos.h>
#include <SDL3/SDL.h>

/* The SDL event pump and the BIOS-style key ring are in input.c; these are the
 * thin menu-side wrappers over it, selecting INPUT_MODE_MENU (arrows navigate,
 * printable keys come through as localized text, and the gamepad drives menu
 * navigation). Callers mask with `& 0xff` for text and compare the full word
 * against KEYCODE_UPARROW etc. */

/* 0 if a key is waiting, 0xFFFF if empty. */
int far cdecl misc_checkKeyBuf(void) {
    input_setMode(INPUT_MODE_MENU);
    /* Callers poll this in tight wait loops; yield a sub-tick slice so those
     * waits advance the clock (via the pump) without pegging a core. egame's
     * per-frame loop uses INPUT_MODE_FLIGHT, so it is unaffected. */
    bool waiting = input_keyWaiting();
    SDL_DelayNS(SDL_NS_PER_MS);
    return waiting ? 0 : 0xFFFF;
}

/* Blocking read: scan code in the high byte, ASCII in the low one. */
int far cdecl misc_getKey(void) {
    input_setMode(INPUT_MODE_MENU);
    return input_readKey();
}

void far cdecl misc_clearKeyFlags(void) {
    input_setMode(INPUT_MODE_MENU);
    input_ringReset();
}
