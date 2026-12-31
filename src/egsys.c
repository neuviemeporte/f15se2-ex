/*
 * egsys.c - system services for egame (game loop, DAC palette), isolated here
 * so a fork can replace just this file.
 */

#include "egtypes.h"
#include "egcode.h"
#include "egdata.h"
#include "egflight.h"
#include "egframe.h"
#include "egtacmap.h"
#include "inttype.h"
#include "gfx.h"

#include <string.h>

/* ---- Fixed-timestep sim + interpolated rendering ----
 *
 * The original ran one sim step per rendered frame and an adaptive governor held
 * the sim cadence constant by *sleeping* the loop (waitTimerTicks),
 * which also pinned the frame rate to the sim rate (~15 fps).
 *
 * Here the sim advances at a fixed wall-clock rate while rendering runs at the
 * display refresh, interpolating the camera between the previous and current sim
 * state. Game speed is unchanged: the governor's invariant was always
 * stepRate == framesPerSecond (giving the mission clock 1 Hz), so we step at
 * exactly framesPerSecond steps/s. The governor's auto-rescale and the sleep
 * are retired (egframe.c/egkeys.c); framesPerSecond is pinned at 15 (max
 * precision). ALT+A "ACCEL" (egkeys.c) multiplies the wall-clock step rate by
 * timeAccelMode (see simStepNsNow), a clean 2x time compression at full
 * precision. */

#define NS_PER_SEC 1000000000ULL
#define SIM_OBJ_MAX 20
#define PROJ_MAX 12
#define PLAYER_PROJ_FIRST 8         /* slots below are threat shots */
#define OBJ_TELEPORT_GUARD 0x2000   /* world units/axis; a real step moves << this */
#define SEEKER_TELEPORT_GUARD 0x400 /* seeker units/axis; a lock switch jumps >> a tracking step */

/* The authoritative sim state the camera is derived from each renderView(). We
 * snapshot prev/next and write an interpolated copy into the live globals just
 * for the render, then restore the authoritative "next" values for the next sim
 * step. Beyond the player's own coords (used by the forward/side/rear/chase
 * views), this includes the player *map* coords (jetCoarsePosX/jetCoarsePosY, used for the
 * player->target bearing in the director/target views) and the crash-cam eye
 * (pilotViewXMap etc., VIEW_EJECT) so those tracking views interpolate coherently
 * too. Moving objects are interpolated separately (object snapshot helpers
 * below). */
typedef struct {
    int32 viewX, viewY, viewZ;
    int32 head, pitch, roll;
    int32 mapX, mapY; /* jetCoarsePosX / jetCoarsePosY */
    int32 crashX, crashY, crashZ;
    int32 wreckX, wreckY, wreckAlt; /* downed-aircraft wreck/parachute */
    /* HUD reticle inputs derived from the player state each sim step (gun-reticle
     * vertical trim, air-to-air seeker head offset). They ride the same snapshot so
     * the reticles glide every render frame instead of snapping at the sim rate. */
    int32 rollPitchTrim, aamSeekerX, aamSeekerY;
} CamSnapshot;

/* ===== VGA DAC palette tables =====
 * dacValues1 fills DAC entries 0x10-0x5F; dacValues fills 0x60-0xFF and embeds
 * the ground palette (the 0x30-byte ground ramp) at its +0x30 offset;
 * otherDacValues is the night variant; dacGroundPaletteSrc is the ground ramp
 * copied over the ground palette unless horizonGroundColor == 2. */
extern const uint8 dacValues1[240] = {
    0x00,
    0x00,
    0x00,
    0x04,
    0x04,
    0x04,
    0x08,
    0x08,
    0x08,
    0x0c,
    0x0c,
    0x0c,
    0x10,
    0x10,
    0x10,
    0x14,
    0x14,
    0x14,
    0x18,
    0x18,
    0x18,
    0x1c,
    0x1c,
    0x1c,
    0x20,
    0x20,
    0x20,
    0x24,
    0x24,
    0x24,
    0x28,
    0x28,
    0x28,
    0x2c,
    0x2c,
    0x2c,
    0x30,
    0x30,
    0x30,
    0x34,
    0x34,
    0x34,
    0x38,
    0x38,
    0x38,
    0x3c,
    0x3c,
    0x3c,
    0x00,
    0x3f,
    0x00,
    0x00,
    0x38,
    0x00,
    0x00,
    0x31,
    0x00,
    0x00,
    0x2a,
    0x00,
    0x00,
    0x23,
    0x00,
    0x00,
    0x1c,
    0x00,
    0x00,
    0x15,
    0x00,
    0x00,
    0x0e,
    0x00,
    0x3f,
    0x31,
    0x00,
    0x39,
    0x2a,
    0x00,
    0x33,
    0x26,
    0x00,
    0x2d,
    0x20,
    0x00,
    0x26,
    0x1c,
    0x00,
    0x20,
    0x17,
    0x00,
    0x1a,
    0x12,
    0x00,
    0x14,
    0x0e,
    0x00,
    0x37,
    0x3a,
    0x3f,
    0x35,
    0x38,
    0x3e,
    0x34,
    0x37,
    0x3c,
    0x33,
    0x35,
    0x3b,
    0x31,
    0x33,
    0x3a,
    0x30,
    0x32,
    0x38,
    0x2f,
    0x30,
    0x37,
    0x2e,
    0x2f,
    0x36,
    0x39,
    0x1b,
    0x00,
    0x32,
    0x17,
    0x00,
    0x2c,
    0x14,
    0x00,
    0x25,
    0x11,
    0x00,
    0x1f,
    0x0f,
    0x00,
    0x19,
    0x0c,
    0x00,
    0x12,
    0x09,
    0x00,
    0x0c,
    0x06,
    0x00,
    0x3f,
    0x00,
    0x00,
    0x38,
    0x00,
    0x00,
    0x31,
    0x00,
    0x00,
    0x2b,
    0x00,
    0x00,
    0x24,
    0x00,
    0x00,
    0x1d,
    0x00,
    0x00,
    0x17,
    0x00,
    0x00,
    0x10,
    0x00,
    0x00,
    0x00,
    0x00,
    0x3f,
    0x00,
    0x01,
    0x38,
    0x00,
    0x01,
    0x31,
    0x00,
    0x00,
    0x2a,
    0x00,
    0x00,
    0x23,
    0x00,
    0x00,
    0x1c,
    0x00,
    0x00,
    0x15,
    0x00,
    0x00,
    0x0e,
    0x18,
    0x1f,
    0x26,
    0x16,
    0x1d,
    0x24,
    0x15,
    0x1c,
    0x22,
    0x14,
    0x1a,
    0x20,
    0x13,
    0x19,
    0x1e,
    0x12,
    0x17,
    0x1c,
    0x10,
    0x15,
    0x1a,
    0x0f,
    0x14,
    0x18,
    0x3f,
    0x2c,
    0x24,
    0x3a,
    0x28,
    0x21,
    0x35,
    0x25,
    0x1e,
    0x31,
    0x21,
    0x1c,
    0x2c,
    0x1f,
    0x19,
    0x28,
    0x1b,
    0x16,
    0x23,
    0x18,
    0x14,
    0x1e,
    0x15,
    0x11,
};
/* dacValues: DAC entries 0x60-0xFF; the 0x30-byte ground ramp is embedded at
 * offset 0x30 (entries 0x70-0x7F). */
extern const uint8 dacValues[480] = {
    0x34,
    0x34,
    0x34,
    0x31,
    0x33,
    0x34,
    0x2e,
    0x32,
    0x35,
    0x2b,
    0x32,
    0x36,
    0x28,
    0x31,
    0x37,
    0x25,
    0x30,
    0x37,
    0x22,
    0x30,
    0x38,
    0x1e,
    0x2f,
    0x39,
    0x1b,
    0x2e,
    0x3a,
    0x17,
    0x2d,
    0x3a,
    0x14,
    0x2c,
    0x3b,
    0x10,
    0x2b,
    0x3c,
    0x0c,
    0x2a,
    0x3d,
    0x08,
    0x2a,
    0x3d,
    0x04,
    0x28,
    0x3e,
    0x00,
    0x27,
    0x3f,
    0x34,
    0x34,
    0x34,
    0x2f,
    0x33,
    0x2f,
    0x2c,
    0x32,
    0x2b,
    0x27,
    0x31,
    0x27,
    0x24,
    0x30,
    0x23,
    0x20,
    0x2f,
    0x20,
    0x1d,
    0x2f,
    0x1c,
    0x19,
    0x2e,
    0x18,
    0x16,
    0x2d,
    0x15,
    0x12,
    0x2c,
    0x11,
    0x0f,
    0x2b,
    0x0e,
    0x0c,
    0x2a,
    0x0b,
    0x09,
    0x29,
    0x08,
    0x06,
    0x28,
    0x05,
    0x04,
    0x28,
    0x03,
    0x01,
    0x27,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x2a,
    0x00,
    0x2a,
    0x00,
    0x00,
    0x2a,
    0x2a,
    0x2a,
    0x00,
    0x00,
    0x2a,
    0x00,
    0x2a,
    0x2a,
    0x15,
    0x00,
    0x2a,
    0x2a,
    0x2a,
    0x15,
    0x15,
    0x15,
    0x15,
    0x15,
    0x3f,
    0x15,
    0x3f,
    0x15,
    0x15,
    0x3f,
    0x3f,
    0x3f,
    0x15,
    0x15,
    0x3f,
    0x15,
    0x3f,
    0x3f,
    0x3f,
    0x15,
    0x3f,
    0x3f,
    0x3f,
    0x03,
    0x03,
    0x03,
    0x05,
    0x05,
    0x2a,
    0x05,
    0x2a,
    0x04,
    0x05,
    0x2a,
    0x29,
    0x2a,
    0x05,
    0x05,
    0x29,
    0x05,
    0x2a,
    0x2a,
    0x17,
    0x05,
    0x29,
    0x29,
    0x29,
    0x17,
    0x17,
    0x17,
    0x19,
    0x19,
    0x3d,
    0x19,
    0x3d,
    0x19,
    0x19,
    0x3d,
    0x3c,
    0x3d,
    0x18,
    0x18,
    0x3d,
    0x19,
    0x3d,
    0x3d,
    0x3c,
    0x18,
    0x3b,
    0x3b,
    0x3b,
    0x06,
    0x06,
    0x06,
    0x09,
    0x0a,
    0x2a,
    0x09,
    0x2a,
    0x09,
    0x09,
    0x2a,
    0x29,
    0x2a,
    0x09,
    0x09,
    0x29,
    0x0a,
    0x2a,
    0x2a,
    0x1a,
    0x0a,
    0x27,
    0x27,
    0x27,
    0x19,
    0x19,
    0x19,
    0x1c,
    0x1d,
    0x3b,
    0x1d,
    0x3b,
    0x1c,
    0x1c,
    0x3b,
    0x3a,
    0x3b,
    0x1c,
    0x1c,
    0x3b,
    0x1d,
    0x3b,
    0x3b,
    0x3a,
    0x1c,
    0x37,
    0x37,
    0x37,
    0x09,
    0x09,
    0x09,
    0x0e,
    0x0e,
    0x2a,
    0x0e,
    0x2a,
    0x0d,
    0x0e,
    0x2a,
    0x29,
    0x2a,
    0x0e,
    0x0e,
    0x29,
    0x0f,
    0x2a,
    0x2a,
    0x1d,
    0x10,
    0x26,
    0x26,
    0x26,
    0x1a,
    0x1a,
    0x1a,
    0x1f,
    0x1f,
    0x39,
    0x20,
    0x3a,
    0x20,
    0x1f,
    0x39,
    0x38,
    0x3a,
    0x1f,
    0x1f,
    0x3a,
    0x20,
    0x3a,
    0x39,
    0x38,
    0x1e,
    0x32,
    0x32,
    0x32,
    0x0c,
    0x0c,
    0x0c,
    0x12,
    0x13,
    0x2a,
    0x12,
    0x2a,
    0x11,
    0x12,
    0x2a,
    0x29,
    0x2a,
    0x12,
    0x12,
    0x29,
    0x14,
    0x2a,
    0x2a,
    0x1f,
    0x15,
    0x25,
    0x25,
    0x25,
    0x1c,
    0x1c,
    0x1c,
    0x22,
    0x22,
    0x37,
    0x23,
    0x38,
    0x23,
    0x22,
    0x37,
    0x36,
    0x38,
    0x21,
    0x21,
    0x38,
    0x24,
    0x38,
    0x37,
    0x36,
    0x21,
    0x2f,
    0x2f,
    0x2f,
    0x0f,
    0x0f,
    0x0f,
    0x17,
    0x17,
    0x2a,
    0x16,
    0x2a,
    0x16,
    0x17,
    0x2a,
    0x29,
    0x2a,
    0x17,
    0x17,
    0x2a,
    0x19,
    0x2a,
    0x2a,
    0x22,
    0x1a,
    0x24,
    0x24,
    0x24,
    0x1e,
    0x1e,
    0x1e,
    0x24,
    0x25,
    0x35,
    0x26,
    0x36,
    0x25,
    0x24,
    0x35,
    0x34,
    0x36,
    0x24,
    0x24,
    0x36,
    0x27,
    0x36,
    0x35,
    0x34,
    0x23,
    0x2a,
    0x2a,
    0x2a,
    0x11,
    0x11,
    0x11,
    0x1c,
    0x1c,
    0x2a,
    0x1a,
    0x2a,
    0x1a,
    0x1c,
    0x2a,
    0x29,
    0x2a,
    0x1c,
    0x1c,
    0x2a,
    0x1e,
    0x2a,
    0x2a,
    0x24,
    0x1f,
    0x23,
    0x23,
    0x23,
    0x20,
    0x20,
    0x20,
    0x27,
    0x27,
    0x34,
    0x28,
    0x34,
    0x28,
    0x27,
    0x32,
    0x32,
    0x34,
    0x27,
    0x27,
    0x34,
    0x29,
    0x34,
    0x32,
    0x32,
    0x25,
    0x26,
    0x26,
    0x26,
    0x14,
    0x14,
    0x14,
    0x20,
    0x20,
    0x2a,
    0x1f,
    0x2a,
    0x1f,
    0x20,
    0x2a,
    0x29,
    0x2a,
    0x20,
    0x20,
    0x2a,
    0x23,
    0x2a,
    0x2a,
    0x27,
    0x24,
    0x22,
    0x22,
    0x22,
    0x22,
    0x22,
    0x22,
    0x29,
    0x29,
    0x32,
    0x2a,
    0x32,
    0x2a,
    0x29,
    0x30,
    0x30,
    0x32,
    0x29,
    0x29,
    0x32,
    0x2c,
    0x32,
    0x30,
    0x30,
    0x27,
    0x22,
    0x22,
    0x22,
};
extern const uint8 otherDacValues[480] = {
    0x1f,
    0x10,
    0x1e,
    0x1d,
    0x0f,
    0x1e,
    0x1b,
    0x0f,
    0x1d,
    0x19,
    0x0e,
    0x1c,
    0x17,
    0x0d,
    0x1b,
    0x15,
    0x0d,
    0x1a,
    0x13,
    0x0c,
    0x19,
    0x11,
    0x0c,
    0x18,
    0x0f,
    0x0b,
    0x17,
    0x0d,
    0x0b,
    0x16,
    0x0c,
    0x0a,
    0x15,
    0x0a,
    0x0a,
    0x14,
    0x09,
    0x0a,
    0x13,
    0x09,
    0x0a,
    0x12,
    0x08,
    0x0a,
    0x12,
    0x08,
    0x0b,
    0x11,
    0x06,
    0x04,
    0x01,
    0x06,
    0x04,
    0x01,
    0x07,
    0x05,
    0x02,
    0x08,
    0x06,
    0x02,
    0x09,
    0x07,
    0x03,
    0x0a,
    0x07,
    0x03,
    0x0b,
    0x08,
    0x04,
    0x0c,
    0x09,
    0x05,
    0x0d,
    0x0a,
    0x06,
    0x0d,
    0x0b,
    0x07,
    0x0e,
    0x0c,
    0x08,
    0x0f,
    0x0d,
    0x08,
    0x10,
    0x0e,
    0x09,
    0x11,
    0x0f,
    0x0a,
    0x12,
    0x10,
    0x0c,
    0x13,
    0x11,
    0x0d,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x1e,
    0x00,
    0x20,
    0x00,
    0x00,
    0x20,
    0x1f,
    0x1e,
    0x00,
    0x00,
    0x20,
    0x00,
    0x20,
    0x1e,
    0x0f,
    0x00,
    0x1e,
    0x1e,
    0x1e,
    0x13,
    0x19,
    0x1e,
    0x10,
    0x11,
    0x30,
    0x0e,
    0x28,
    0x0e,
    0x10,
    0x30,
    0x30,
    0x30,
    0x10,
    0x10,
    0x2a,
    0x00,
    0x00,
    0x30,
    0x30,
    0x10,
    0x39,
    0x39,
    0x39,
    0x03,
    0x03,
    0x03,
    0x04,
    0x04,
    0x1e,
    0x04,
    0x20,
    0x03,
    0x04,
    0x20,
    0x1f,
    0x20,
    0x04,
    0x04,
    0x1d,
    0x03,
    0x1e,
    0x1e,
    0x10,
    0x03,
    0x1c,
    0x1c,
    0x1c,
    0x11,
    0x18,
    0x1c,
    0x11,
    0x12,
    0x2a,
    0x11,
    0x28,
    0x10,
    0x13,
    0x2f,
    0x2d,
    0x2f,
    0x12,
    0x12,
    0x2a,
    0x00,
    0x00,
    0x2f,
    0x2d,
    0x12,
    0x34,
    0x34,
    0x34,
    0x06,
    0x06,
    0x06,
    0x06,
    0x08,
    0x1c,
    0x07,
    0x1e,
    0x06,
    0x06,
    0x1e,
    0x1d,
    0x1e,
    0x06,
    0x06,
    0x1a,
    0x06,
    0x1a,
    0x1e,
    0x12,
    0x07,
    0x1a,
    0x1a,
    0x1a,
    0x10,
    0x16,
    0x1a,
    0x14,
    0x15,
    0x2a,
    0x13,
    0x26,
    0x12,
    0x15,
    0x2c,
    0x2b,
    0x2c,
    0x15,
    0x15,
    0x2a,
    0x00,
    0x00,
    0x2c,
    0x2b,
    0x15,
    0x32,
    0x32,
    0x32,
    0x09,
    0x09,
    0x09,
    0x09,
    0x0a,
    0x1c,
    0x09,
    0x1c,
    0x09,
    0x0a,
    0x1e,
    0x1d,
    0x1e,
    0x0a,
    0x0a,
    0x19,
    0x09,
    0x1a,
    0x1c,
    0x13,
    0x0b,
    0x1c,
    0x1c,
    0x1c,
    0x0f,
    0x14,
    0x18,
    0x17,
    0x17,
    0x2a,
    0x15,
    0x26,
    0x15,
    0x18,
    0x2c,
    0x2b,
    0x2c,
    0x17,
    0x17,
    0x2a,
    0x00,
    0x00,
    0x2a,
    0x2a,
    0x16,
    0x2c,
    0x2c,
    0x2c,
    0x0c,
    0x0c,
    0x0c,
    0x0c,
    0x0d,
    0x1c,
    0x0d,
    0x1c,
    0x0c,
    0x0c,
    0x1c,
    0x1c,
    0x1c,
    0x0c,
    0x0c,
    0x19,
    0x0c,
    0x1a,
    0x1c,
    0x15,
    0x0e,
    0x1a,
    0x1a,
    0x1a,
    0x0e,
    0x12,
    0x16,
    0x19,
    0x19,
    0x28,
    0x17,
    0x24,
    0x17,
    0x1a,
    0x2a,
    0x29,
    0x2a,
    0x19,
    0x19,
    0x2a,
    0x00,
    0x00,
    0x2a,
    0x29,
    0x19,
    0x26,
    0x26,
    0x26,
    0x0f,
    0x0f,
    0x0f,
    0x0e,
    0x0e,
    0x1a,
    0x0e,
    0x1a,
    0x0e,
    0x0e,
    0x1a,
    0x19,
    0x1a,
    0x0f,
    0x0f,
    0x1a,
    0x0f,
    0x1a,
    0x1a,
    0x15,
    0x10,
    0x1a,
    0x1a,
    0x1a,
    0x0c,
    0x11,
    0x14,
    0x19,
    0x1a,
    0x24,
    0x1a,
    0x24,
    0x19,
    0x1d,
    0x2a,
    0x29,
    0x28,
    0x1b,
    0x1b,
    0x2a,
    0x00,
    0x00,
    0x2a,
    0x29,
    0x1c,
    0x26,
    0x26,
    0x26,
    0x11,
    0x11,
    0x11,
    0x0f,
    0x0f,
    0x16,
    0x0e,
    0x16,
    0x0e,
    0x0f,
    0x16,
    0x16,
    0x1a,
    0x11,
    0x11,
    0x18,
    0x11,
    0x18,
    0x18,
    0x14,
    0x11,
    0x18,
    0x18,
    0x18,
    0x0c,
    0x11,
    0x14,
    0x1e,
    0x1e,
    0x28,
    0x19,
    0x20,
    0x18,
    0x20,
    0x28,
    0x28,
    0x28,
    0x1e,
    0x1e,
    0x2a,
    0x00,
    0x00,
    0x28,
    0x28,
    0x1e,
    0x22,
    0x22,
    0x22,
    0x14,
    0x14,
    0x14,
    0x12,
    0x12,
    0x18,
    0x12,
    0x18,
    0x12,
    0x11,
    0x16,
    0x15,
    0x16,
    0x11,
    0x11,
    0x16,
    0x12,
    0x16,
    0x16,
    0x14,
    0x13,
    0x16,
    0x16,
    0x16,
    0x0b,
    0x0f,
    0x12,
    0x1f,
    0x20,
    0x26,
    0x19,
    0x1e,
    0x19,
    0x20,
    0x26,
    0x26,
    0x20,
    0x1a,
    0x1a,
    0x2a,
    0x00,
    0x00,
    0x26,
    0x26,
    0x1f,
    0x1e,
    0x1e,
    0x1e,
};
extern const uint8 dacGroundPaletteSrc[48] = {
    0x34,
    0x34,
    0x34,
    0x33,
    0x31,
    0x2f,
    0x32,
    0x2f,
    0x2c,
    0x32,
    0x2d,
    0x28,
    0x31,
    0x2a,
    0x24,
    0x30,
    0x28,
    0x20,
    0x30,
    0x26,
    0x1d,
    0x2f,
    0x24,
    0x19,
    0x2e,
    0x22,
    0x16,
    0x2e,
    0x20,
    0x12,
    0x2d,
    0x1e,
    0x0f,
    0x2c,
    0x1c,
    0x0c,
    0x2c,
    0x1a,
    0x09,
    0x2b,
    0x18,
    0x06,
    0x2a,
    0x16,
    0x03,
    0x2a,
    0x15,
    0x00,
};

static int32 iabs32(int32 v) {
    return v < 0 ? -v : v;
}

static void camCapture(CamSnapshot *s) {
    s->viewX = playerJetFinePosX;
    s->viewY = playerJetFinePosY;
    s->viewZ = scaledAltitude;
    s->head = ourHeading;
    s->pitch = ourPitch;
    s->roll = ourRoll;
    s->mapX = jetCoarsePosX;
    s->mapY = jetCoarsePosY;
    s->crashX = pilotViewXMap;
    s->crashY = pilotViewYMap;
    s->crashZ = pilotViewZMap;
    s->wreckX = shotDownPlaneX;
    s->wreckY = shotDownPlaneY;
    s->wreckAlt = shotDownPlaneHeight;
    s->rollPitchTrim = flightPathPitchOffset;
    s->aamSeekerX = missileSeekerCirclePosX;
    s->aamSeekerY = missileSeekerCirclePosY;
}

static void camRestore(const CamSnapshot *s) {
    playerJetFinePosX = s->viewX;
    playerJetFinePosY = s->viewY;
    scaledAltitude = (int16)s->viewZ;
    ourHeading = (int16)s->head;
    ourPitch = (int16)s->pitch;
    ourRoll = (int16)s->roll;
    jetCoarsePosX = (int16)s->mapX;
    jetCoarsePosY = (int16)s->mapY;
    pilotViewXMap = (int16)s->crashX;
    pilotViewYMap = (int16)s->crashY;
    pilotViewZMap = (int16)s->crashZ;
    shotDownPlaneX = (int16)s->wreckX;
    shotDownPlaneY = (int16)s->wreckY;
    shotDownPlaneHeight = (int16)s->wreckAlt;
    flightPathPitchOffset = (int16)s->rollPitchTrim;
    missileSeekerCirclePosX = (int16)s->aamSeekerX;
    missileSeekerCirclePosY = (int16)s->aamSeekerY;
}

static int32 lerpLinear(int32 a, int32 b, int64 num, int64 den) {
    return a + (int32)(((int64)(b - a) * num) / den);
}

/* Shortest-arc interpolation in 16-bit angle space (heading wraps; pitch/roll
 * don't in practice, where the int16 delta degenerates to a plain difference). */
static int32 lerpAngle(int32 a, int32 b, int64 num, int64 den) {
    int16 d = (int16)(b - a);
    /* A single sim step never rotates the airframe ~90deg from stick input; a
     * delta that large is the discontinuous 0x8000 heading/roll flip
     * computeAttitudeAngles() emits as pitch crosses +/-90deg (gimbal). Tweening
     * across it would sweep the view 180deg for one render frame, so snap to the
     * new pose instead. */
    if (d >= 0x4000 || d <= -0x4000)
        return b;
    return a + (int32)(((int64)d * num) / den);
}

static int angleSnaps(int32 a, int32 b) {
    int16 d = (int16)(b - a);
    return d >= 0x4000 || d <= -0x4000;
}

/* Interpolate a heading/pitch/roll pose. The gimbal flip changes the
 * REPRESENTATION of all three components at once (head/roll jump 0x8000 while
 * pitch reflects with a small delta); snapping only the offending component
 * while the others keep tweening mixes two representations into a visibly
 * wrong pose (the "90deg flip-flop" when pulling through the vertical), so a
 * flip in any component snaps the whole triple to the new pose. */
static void lerpPose(int32 h0, int32 p0, int32 r0, int32 h1, int32 p1, int32 r1,
                     int64 num, int64 den, int32 *h, int32 *p, int32 *r) {
    if (angleSnaps(h0, h1) || angleSnaps(p0, p1) || angleSnaps(r0, r1)) {
        *h = h1;
        *p = p1;
        *r = r1;
    } else {
        *h = lerpAngle(h0, h1, num, den);
        *p = lerpAngle(p0, p1, num, den);
        *r = lerpAngle(r0, r1, num, den);
    }
}

static void camApplyInterp(const CamSnapshot *p, const CamSnapshot *n, int64 num, int64 den) {
    int32 poseH, poseP, poseR;
    playerJetFinePosX = lerpLinear(p->viewX, n->viewX, num, den);
    playerJetFinePosY = lerpLinear(p->viewY, n->viewY, num, den);
    scaledAltitude = (int16)lerpLinear(p->viewZ, n->viewZ, num, den);
    lerpPose(p->head, p->pitch, p->roll, n->head, n->pitch, n->roll,
             num, den, &poseH, &poseP, &poseR);
    ourHeading = (int16)poseH;
    ourPitch = (int16)poseP;
    ourRoll = (int16)poseR;
    jetCoarsePosX = (int16)lerpLinear(p->mapX, n->mapX, num, den);
    jetCoarsePosY = (int16)lerpLinear(p->mapY, n->mapY, num, den);
    pilotViewXMap = (int16)lerpLinear(p->crashX, n->crashX, num, den);
    pilotViewYMap = (int16)lerpLinear(p->crashY, n->crashY, num, den);
    pilotViewZMap = (int16)lerpLinear(p->crashZ, n->crashZ, num, den);
    /* Wreck/parachute: alt falls per sim step. Interpolate only while present in
     * both frames and not jumped to a fresh kill (else leave at the live next). */
    if (p->wreckAlt > 0 && n->wreckAlt > 0 &&
        iabs32(n->wreckX - p->wreckX) < OBJ_TELEPORT_GUARD &&
        iabs32(n->wreckY - p->wreckY) < OBJ_TELEPORT_GUARD) {
        shotDownPlaneX = (int16)lerpLinear(p->wreckX, n->wreckX, num, den);
        shotDownPlaneY = (int16)lerpLinear(p->wreckY, n->wreckY, num, den);
        shotDownPlaneHeight = (int16)lerpLinear(p->wreckAlt, n->wreckAlt, num, den);
    }
    /* Gun-reticle vertical trim tracks the roll pose; snap it across the gimbal
     * flip with the pose (else it would swing through centre for one frame). */
    flightPathPitchOffset = (int16)(angleSnaps(p->roll, n->roll)
                                        ? n->rollPitchTrim
                                        : lerpLinear(p->rollPitchTrim, n->rollPitchTrim, num, den));
    /* Seeker head: snap on a lock switch (a large one-step jump), tween otherwise. */
    if (iabs32(n->aamSeekerX - p->aamSeekerX) >= SEEKER_TELEPORT_GUARD ||
        iabs32(n->aamSeekerY - p->aamSeekerY) >= SEEKER_TELEPORT_GUARD) {
        missileSeekerCirclePosX = (int16)n->aamSeekerX;
        missileSeekerCirclePosY = (int16)n->aamSeekerY;
    } else {
        missileSeekerCirclePosX = (int16)lerpLinear(p->aamSeekerX, n->aamSeekerX, num, den);
        missileSeekerCirclePosY = (int16)lerpLinear(p->aamSeekerY, n->aamSeekerY, num, den);
    }
}

static uint64 simStepNsNow(void) {
    int scaling = framesPerSecond;
    int accel = timeAccelMode; /* 2 = ACCEL (ALT+A): step 2x faster in wall-clock */
    if (scaling < 1) scaling = 1;
    if (accel < 1) accel = 1;
    return NS_PER_SEC / ((uint64)scaling * (uint64)accel);
}

/* ---- Object interpolation (stage 2) ----
 * The moving 3D scene objects — enemy aircraft (mapPlaneList[]) and in-flight
 * missiles/SAMs (projectiles[]) — are drawn from live globals by
 * updateTargetsAndDrawObjects() during renderView(). Like the camera, snapshot prev/next
 * each sim step, write an interpolated copy into the live fields for the render,
 * then restore the authoritative "next". Identity gating avoids tweening across
 * a slot reuse / teleport (which would streak):
 *   - sim objects: only while alive (flags bit1) in both frames and the world
 *     position moved less than a step could plausibly carry it (a real step
 *     advances a few hundred world units; a reuse/respawn jumps map-scale).
 *   - projectiles: ttl decrements by exactly 1 per step in flight and a reused
 *     slot always passes through ttl==0, so interpolate iff next.ttl==prev.ttl-1.
 * mapX/mapY mirror worldX/worldY (>>5) so the HUD reticle (projectWorldToHud,
 * which reads mapX/mapY) and the 3D model (drawWorldObject, worldX/worldY) stay
 * consistent. */
typedef struct {
    int32 worldX, worldY;
    uint16 mapX, mapY;
    int16 alt, head, pitch, bank;
    uint8 alive;
} SimObjSnap;

typedef struct {
    int32 fineX, fineY, alt; /* fineX/fineY: authoritative mapX<<5-scale position */
    int16 head, pitch;       /* projectiles[].heading/worldY hold the missile yaw/pitch */
    int16 ttl;
} ProjSnap;

static int simObjCount(void) {
    int n = mapPlanesNumber;
    if (n < 0) n = 0;
    if (n > SIM_OBJ_MAX) n = SIM_OBJ_MAX;
    return n;
}

static void objCapture(SimObjSnap *sim, ProjSnap *proj) {
    int i, n = simObjCount();
    for (i = 0; i < n; i++) {
        sim[i].worldX = mapPlaneList[i].worldX;
        sim[i].worldY = mapPlaneList[i].worldY;
        sim[i].mapX = mapPlaneList[i].mapX;
        sim[i].mapY = mapPlaneList[i].mapY;
        sim[i].alt = mapPlaneList[i].alt;
        sim[i].head = mapPlaneList[i].heading;
        sim[i].pitch = mapPlaneList[i].pitch;
        sim[i].bank = mapPlaneList[i].bank;
        sim[i].alive = (mapPlaneList[i].flags & AIRCRAFTF_PRESENT) ? 1 : 0;
    }
    for (i = 0; i < PROJ_MAX; i++) {
        proj[i].fineX = projectiles[i].fineX;
        proj[i].fineY = projectiles[i].fineY;
        proj[i].alt = projectiles[i].alt;
        proj[i].head = projectiles[i].heading;
        proj[i].pitch = projectiles[i].pitch;
        proj[i].ttl = projectiles[i].ttl;
    }
}

/* A missile fired this step appears where the step left the player, but the camera
 * is still on its way there. Give it a previous position that moves along with the
 * player, so it stays under the aircraft instead of showing up ahead of it. */
static void carryLaunchedMissiles(ProjSnap *pp, const ProjSnap *pn,
                                  const CamSnapshot *camPrev, const CamSnapshot *camNext) {
    int i;
    for (i = PLAYER_PROJ_FIRST; i < PROJ_MAX; i++) {
        if (pp[i].ttl != 0 || pn[i].ttl == 0)
            continue;
        pp[i] = pn[i];
        pp[i].ttl = (int16)(pn[i].ttl + 1); /* reads as one step of flight */
        pp[i].fineX -= camNext->viewX - camPrev->viewX;
        pp[i].fineY += camNext->viewY - camPrev->viewY; /* map Y runs opposite to world Y */
        pp[i].alt -= camNext->viewZ - camPrev->viewZ;
    }
}

static void objApplyInterp(const SimObjSnap *sp, const SimObjSnap *sn,
                           const ProjSnap *pp, const ProjSnap *pn,
                           int64 num, int64 den) {
    int i, n = simObjCount();
    for (i = 0; i < n; i++) {
        int32 wx, wy, poseH, poseP, poseR;
        if (!sp[i].alive || !sn[i].alive)
            continue;
        if (iabs32(sn[i].worldX - sp[i].worldX) >= OBJ_TELEPORT_GUARD ||
            iabs32(sn[i].worldY - sp[i].worldY) >= OBJ_TELEPORT_GUARD)
            continue;
        wx = lerpLinear(sp[i].worldX, sn[i].worldX, num, den);
        wy = lerpLinear(sp[i].worldY, sn[i].worldY, num, den);
        mapPlaneList[i].worldX = wx;
        mapPlaneList[i].worldY = wy;
        mapPlaneList[i].mapX = (uint16)(wx >> 5);
        mapPlaneList[i].mapY = (uint16)(wy >> 5);
        mapPlaneList[i].alt = (int16)lerpLinear(sp[i].alt, sn[i].alt, num, den);
        /* enemy AI flips its pose representation the same way as the player
         * (egthreat pitch>0x4000: head+=0x8000, bank+=0x8000, pitch reflected) */
        lerpPose(sp[i].head, sp[i].pitch, sp[i].bank, sn[i].head, sn[i].pitch, sn[i].bank,
                 num, den, &poseH, &poseP, &poseR);
        mapPlaneList[i].heading = (int16)poseH;
        mapPlaneList[i].pitch = (int16)poseP;
        mapPlaneList[i].bank = (int16)poseR;
    }
    for (i = 0; i < PROJ_MAX; i++) {
        /* Default to the authoritative (next) position so a just-fired /
         * non-interpolated slot still has a valid fine value. */
        g_projInterpX[i] = pn[i].fineX;
        g_projInterpY[i] = pn[i].fineY;
        if (pp[i].ttl <= 0 || pn[i].ttl != pp[i].ttl - 1)
            continue;
        projectiles[i].fineX = lerpLinear(pp[i].fineX, pn[i].fineX, num, den);
        projectiles[i].fineY = lerpLinear(pp[i].fineY, pn[i].fineY, num, den);
        projectiles[i].mapX = (uint16)(projectiles[i].fineX >> 5);
        projectiles[i].mapY = (uint16)(projectiles[i].fineY >> 5);
        g_projInterpX[i] = projectiles[i].fineX;
        g_projInterpY[i] = projectiles[i].fineY;
        /* alt's low bit is the track-state flag (radar draws gray when clear),
         * not real altitude — interpolate the altitude but keep the authoritative
         * flag bit so "lost track" stays gray. */
        projectiles[i].alt = ((int16)lerpLinear(pp[i].alt, pn[i].alt, num, den) & ~1) | (pn[i].alt & 1);
        projectiles[i].heading = (int16)lerpAngle(pp[i].head, pn[i].head, num, den);
        projectiles[i].pitch = (int16)lerpAngle(pp[i].pitch, pn[i].pitch, num, den);
    }
}

static void objRestore(const SimObjSnap *sn, const ProjSnap *pn) {
    int i, n = simObjCount();
    for (i = 0; i < n; i++) {
        mapPlaneList[i].worldX = sn[i].worldX;
        mapPlaneList[i].worldY = sn[i].worldY;
        mapPlaneList[i].mapX = sn[i].mapX;
        mapPlaneList[i].mapY = sn[i].mapY;
        mapPlaneList[i].alt = sn[i].alt;
        mapPlaneList[i].heading = sn[i].head;
        mapPlaneList[i].pitch = sn[i].pitch;
        mapPlaneList[i].bank = sn[i].bank;
    }
    for (i = 0; i < PROJ_MAX; i++) {
        projectiles[i].fineX = pn[i].fineX;
        projectiles[i].fineY = pn[i].fineY;
        projectiles[i].mapX = (uint16)(pn[i].fineX >> 5);
        projectiles[i].mapY = (uint16)(pn[i].fineY >> 5);
        g_projInterpX[i] = pn[i].fineX;
        g_projInterpY[i] = pn[i].fineY;
        projectiles[i].alt = (int16)pn[i].alt;
        projectiles[i].heading = pn[i].head;
        projectiles[i].pitch = pn[i].pitch;
    }
}

/* gameMainLoop / runGameLoop. Each rendered frame composites the 3D world
 * (renderView), the tac map / 2D overlays (renderHudFrame) and the dynamic
 * gauges (unless a menu key overlay is up), then presents (gfx_dacAnimate, slot
 * 0x2c, vsync-paced). Between presents the sim is stepped fixed-rate and the
 * camera interpolated; under load the sim catches up and frames are dropped
 * rather than the game slowing. */
void gameMainLoop(void) {
    CamSnapshot camPrev, camNext;
    SimObjSnap simPrev[SIM_OBJ_MAX], simNext[SIM_OBJ_MAX];
    ProjSnap projPrev[PROJ_MAX], projNext[PROJ_MAX];
    uint64 simStepNs;
    uint64 accumNs = 0;
    uint64 prevNs;
    int steps;

    /* Diverges from the original, which drew a frame before the first step. The
     * first step sets up the mission; the second brings the view altitude and map
     * position in line with the start position it chose. */
    for (steps = 0; steps < 2; steps++) {
        stepFlightModel();
        updateMission();
    }

    camCapture(&camNext);
    camPrev = camNext; /* first frame renders the start state, no interpolation */
    objCapture(simNext, projNext);
    objCapture(simPrev, projPrev);
    simStepNs = simStepNsNow();
    prevNs = timerNowNs();

    do {
        uint64 nowNs = timerNowNs();
        accumNs += nowNs - prevNs;
        prevNs = nowNs;
        timerPump(); /* advance the 60 Hz tick counters + per-tick / colour-cycle hook */

        steps = 0;
        while (accumNs >= simStepNs) {
            accumNs -= simStepNs;
            camPrev = camNext;
            objCapture(simPrev, projPrev); /* prev = live = previous step's result */
            stepFlightModel();
            updateMission();
            camCapture(&camNext);
            objCapture(simNext, projNext); /* next = live = this step's result */
            carryLaunchedMissiles(projPrev, projNext, &camPrev, &camNext);
            simStepNs = simStepNsNow(); /* slow-motion changes the sim rate */
            if (missionDoneSignal != 0) {
                accumNs = 0;
                break;
            }
            if (++steps >= 4) {
                accumNs = 0; /* far behind: drop the backlog, don't spiral */
                break;
            }
        }
        g_simStepsThisFrame = steps;                                   /* paces render-rate animations (spinAngle) to the sim */
        g_renderAlphaQ12 = (int)(((uint64)accumNs << 12) / simStepNs); /* for renderView's own interp (0x84 ring) */

        /* All views interpolate: camera, the player map coords + crash-cam eye,
         * and the moving objects. The director/target/crash views track an
         * object, but that object (and the player coords they bear against) are
         * now interpolated too, so the whole view stays coherent and smooth. */
        camApplyInterp(&camPrev, &camNext, (int64)accumNs, (int64)simStepNs);
        objApplyInterp(simPrev, simNext, projPrev, projNext, (int64)accumNs, (int64)simStepNs);
        renderView();
        renderHudFrame();
        if (curViewNo == VIEW_COCKPIT)
            drawHudTapesFar();
        gfx_dacAnimate();
        camRestore(&camNext); /* restore authoritative sim state for the next step */
        objRestore(simNext, projNext);
    } while (missionDoneSignal == 0);
}

void runGameLoop(void) {
    gameMainLoop();
}

/* setupDac - load the 256-colour palette: dacValues1 → DAC entries 0x10-0x5F,
 * dacValues (otherDacValues at night) → 0x60-0xFF. By day, unless
 * horizonGroundColor==2, dacGroundPaletteSrc replaces the 16-entry ground
 * ramp at 0x70. The tables stay untouched, since they outlive the mission. */
void setupDac(void) {
    static uint8 dayPalette[sizeof(dacValues)];
    gfx_setDacRange(0x10, 0x50, dacValues1);
    memcpy(dayPalette, dacValues, sizeof(dayPalette));
    if (horizonGroundColor != 2) {
        memcpy(dayPalette + 0x30, dacGroundPaletteSrc, 0x30);
    }
    gfx_setDacRange(0x60, 0xA0, nightMode != 0 ? otherDacValues : dayPalette);
}
