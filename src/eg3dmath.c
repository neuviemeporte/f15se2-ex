/*
 * eg3dmath.c - fixed-point math primitives for the egame renderer.
 *
 * The originals were hand-written assembly, never compiled C, so this is a functionally-equivalent
 * reimplementation rather than a 1:1 reconstruction.
 *
 * Angles are 16-bit: the high byte indexes the 256-entry sine table, the low
 * byte is the fraction used for linear interpolation between adjacent entries.
 * The table (sineTable, sin(i*2*pi/256) scaled to +-0x7FFF) lives in egdata.c
 * and is shared with the rest of the game.
 */
#include "egtypes.h"
#include "egcode.h"
#include "egdata.h"
#include "inttype.h"

/* sin/cos via table lookup + linear interpolation.
 * Mirrors sineLookup: idx = angle>>8, frac = angle&0xFF, then
 *   result = lut[idx] + round((lut[idx+1] - lut[idx]) * frac / 256). */
static int16 sineInterp(uint16 angle) {
    int16 idx = (angle >> 8) & 0xFF;
    int16 frac = angle & 0xFF;
    int16 v0 = sineTable[idx];
    int16 v1 = sineTable[idx + 1];
    int32 step = (int32)(v1 - v0) * frac;
    return v0 + (int16)((step + 0x80) >> 8);
}

int16 sine(int16 angle) {
    return sineInterp(angle);
}

int16 cosine(int16 angle) {
    /* cos(x) = sin(x + 90deg); a quarter turn is 0x4000 in 16-bit angle space. */
    return sineInterp((uint16)angle + 0x4000);
}

/* Q15-style fixed multiply: returns round((a*b) >> 15).
 *   P = a*b; result = (P>>15) + (bit14 of P). */
int fixedMulQ15Round(int a, int b) {
    long p = (long)a * (long)b;
    return (int)((p >> 15) + ((p >> 14) & 1L));
}

/* In-place 32-bit shifts */
void shiftLongLeftInPlace(int count, long *ptr) {
    /* long may be 64 bits, so truncate before shifting and store the signed 32-bit result. */
    uint32 bits = (uint32)(int32)*ptr;
    *ptr = (int32)(bits << count);
}

void shiftLongRightInPlace(int count, long *ptr) {
    *ptr = (int32)((int32)*ptr >> count);
}
