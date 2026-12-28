/*
 * egtick.c - per-timer-tick game work for the egame renderer.
 *
 * The original egame's timer ISR does work each game tick that the shared timer
 * (shared/timer.c) does not. egame registers advanceTimerTick() as that ISR's tick hook (egmain.c).
 * Two effects matter to the renderer:
 *   1. Bump timerTickByte - the tick counter waitTimerTicks() busy-waits on.
 *      Without it the frame never paces: waitTimerTicks returns instantly, the
 *      game loop runs unthrottled and the flight model integrates far too fast,
 *      so after the autostart warmup the plane is way past its spawn (the
 *      "wrong spawn position" symptom - it is actually a pacing bug, not a
 *      mission-init bug).
 * frameTimingAccum is also bumped (the frame-rate pacer recalibrates against
 * it). audio_timerTick is a no-op here (the sequencer runs off the audio
 * callback, not this tick) and the PIT rate-recalibration the original also
 * did here is skipped: the C timer runs a fixed rate.
 */
#include "egtypes.h"
#include "egcode.h"
#include "egdata.h"
#include "inttype.h"
#include "slot.h"
#include "gfx.h"

void advanceTimerTick(void) {
    timerTickByte++;
    frameTimingAccum++;
    gfx_dacCycle();
}
