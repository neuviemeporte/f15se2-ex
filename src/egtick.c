/*
 * egtick.c - per-timer-tick game work for the egame renderer.
 *
 * The original egame's timer ISR does work each game tick that the shared timer
 * (shared/timer.c) does not. egame registers egAdvanceFrameTick() as that ISR's tick hook (egmain.c).
 * Two effects matter to the renderer:
 *   1. Bump g_timerTickByte[0] - the tick counter waitFrameSync() busy-waits on.
 *      Without it the frame never paces: waitFrameSync returns instantly, the
 *      game loop runs unthrottled and the flight model integrates far too fast,
 *      so after the autostart warmup the plane is way past its spawn (the
 *      "wrong spawn position" symptom - it is actually a pacing bug, not a
 *      mission-init bug).
 * g_frameTimingAccum is also bumped (the frame-rate pacer recalibrates against
 * it). audio_timerTick is a no-op here (the sequencer runs off the audio
 * callback, not this tick) and the PIT rate-recalibration the original also
 * did here is skipped: the C timer runs a fixed rate.
 *
 * Lives in its own far code segment (/NT EGTICK_TEXT): the shared _TEXT is full,
 * and the callback is reached through a far function pointer so its segment is
 * irrelevant to the caller.
 */
#include "egtypes.h"
#include "egcode.h"
#include "egdata.h"
#include "inttype.h"
#include "slot.h"
#include "gfx.h"

void FAR egAdvanceFrameTick(void) {
    /* Clear the per-frame sync flag the render loop raises each iteration
     * (gameMainLoop). render3DView/setup3DTransform busy-wait on it to pace to
     * the timer tick; the original's timer ISR clears it just before calling
     * advanceFrameTick, so the C tick hook must too or the loop spins forever
     * on the second frame. */
    g_frameSyncPending = 0;
    g_timerTickByte[0]++;
    g_frameTimingAccum++;
    gfx_dacCycle();
}
