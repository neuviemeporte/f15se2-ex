/*
 * eghudr.c - HUD instrument gauges for the egame C renderer.
 *
 * The originals were hand-written assembly, never compiled C, so this is a
 * functionally-equivalent reimplementation rather than a 1:1 reconstruction:
 * it drives the same gfx_* calls with the same parameters to paint the
 * same speed/altitude tapes, compass strip, pitch ladder and gauge frame.
 */
#include "egtypes.h"
#include "egcode.h"
#include "egdata.h"
#include "inttype.h"
#include "struct.h"
#include "gfx.h"
#include "r2d.h"
#include <dos.h>
#include <math.h>
#include <string.h>

/* Sub-pixel rotated pitch-ladder vertices for the native-res overlay path (filled
 * by hudRotateLadderF; indexed by vertex, di>>1). ~30 vertices max (5 rungs x <=6). */
static float g_ladderFx[64];
static float g_ladderFy[64];

/* Draws the world, targets and gauges smaller, for a lower detail level. Never set. */
uint8 halfScaleRender = 0;
uint8 hudDrawnFlag = 0;
/* ===== HUD gauge data =====
 * tapeDigitStrip + compassTapeBuf were ONE contiguous block in the original
 * data segment: the thousands-altitude tape (drawHudTapes) reads past the
 * 176-byte digit strip into the heading-number table that immediately follows it.
 * Keep them physically adjacent in one struct so the cross-boundary read lands in
 * valid digit data instead of overrunning the array. */
/* clang-format off */
static struct HudTapeTables {
    uint8 digitStrip[176];
    uint8 compassBuf[516];
} g_hudTapeTables = {
    {
        0x00, 0x30, 0x30, 0x00, 0x39, 0x30, 0x30, 0x00, 0x20, 0x30, 0x20, 0x30, 0x20, 0x31, 0x20, 0x31,
        0x20, 0x32, 0x20, 0x32, 0x20, 0x33, 0x20, 0x33, 0x20, 0x34, 0x20, 0x34, 0x20, 0x35, 0x20, 0x35,
        0x20, 0x36, 0x20, 0x36, 0x20, 0x37, 0x20, 0x37, 0x20, 0x38, 0x20, 0x38, 0x20, 0x39, 0x20, 0x39,
        0x31, 0x30, 0x31, 0x30, 0x31, 0x31, 0x31, 0x31, 0x31, 0x32, 0x31, 0x32, 0x31, 0x33, 0x31, 0x33,
        0x31, 0x34, 0x31, 0x34, 0x31, 0x35, 0x31, 0x35, 0x31, 0x36, 0x31, 0x36, 0x31, 0x37, 0x31, 0x37,
        0x31, 0x38, 0x31, 0x38, 0x31, 0x39, 0x31, 0x39, 0x30, 0x30, 0x35, 0x30, 0x30, 0x30, 0x35, 0x30,
        0x30, 0x30, 0x35, 0x30, 0x30, 0x30, 0x35, 0x30, 0x30, 0x30, 0x35, 0x30, 0x30, 0x30, 0x35, 0x30,
        0x30, 0x30, 0x35, 0x30, 0x30, 0x30, 0x35, 0x30, 0x30, 0x30, 0x35, 0x30, 0x30, 0x30, 0x35, 0x30,
        0x30, 0x30, 0x35, 0x30, 0x30, 0x30, 0x35, 0x30, 0x30, 0x30, 0x35, 0x30, 0x30, 0x30, 0x35, 0x30,
        0x30, 0x30, 0x35, 0x30, 0x30, 0x30, 0x35, 0x30, 0x30, 0x30, 0x35, 0x30, 0x30, 0x30, 0x35, 0x30,
        0x30, 0x30, 0x35, 0x30, 0x30, 0x30, 0x35, 0x30, 0x20, 0x30, 0x20, 0x31, 0x20, 0x32, 0x20, 0x33,
    },
    /* compassBuf: heading-tape numbers (+0..+131), cardinal labels (+132), ladder
     * vertex/index scratch (+0xEC..); its leading digits also continue the strip
     * read by the thousands-altitude tape above. */
    {
        0x20, 0x34, 0x20, 0x35, 0x20, 0x36, 0x20, 0x37, 0x20, 0x38, 0x20, 0x39, 0x31, 0x30, 0x31, 0x31,
        0x31, 0x32, 0x31, 0x33, 0x31, 0x34, 0x31, 0x35, 0x31, 0x36, 0x31, 0x37, 0x31, 0x38, 0x31, 0x39,
        0x32, 0x30, 0x32, 0x31, 0x32, 0x32, 0x32, 0x33, 0x32, 0x34, 0x32, 0x35, 0x32, 0x36, 0x32, 0x37,
        0x32, 0x38, 0x32, 0x39, 0x33, 0x30, 0x33, 0x31, 0x33, 0x32, 0x33, 0x33, 0x33, 0x34, 0x33, 0x35,
        0x33, 0x36, 0x33, 0x37, 0x33, 0x38, 0x33, 0x39, 0x34, 0x30, 0x34, 0x31, 0x34, 0x32, 0x34, 0x33,
        0x34, 0x34, 0x34, 0x35, 0x34, 0x36, 0x34, 0x37, 0x34, 0x38, 0x34, 0x39, 0x35, 0x30, 0x35, 0x31,
        0x35, 0x32, 0x35, 0x33, 0x35, 0x34, 0x35, 0x35, 0x35, 0x36, 0x35, 0x37, 0x35, 0x38, 0x35, 0x39,
        0x36, 0x30, 0x36, 0x31, 0x36, 0x32, 0x36, 0x33, 0x36, 0x34, 0x36, 0x35, 0x36, 0x36, 0x36, 0x37,
        0x36, 0x38, 0x36, 0x39, 0x30, 0x30, 0x30, 0x00, 0x20, 0x20, 0x20, 0x00, 0x30, 0x34, 0x35, 0x00,
        0x20, 0x20, 0x20, 0x00, 0x30, 0x39, 0x30, 0x00, 0x20, 0x20, 0x20, 0x00, 0x31, 0x33, 0x35, 0x00,
        0x20, 0x20, 0x20, 0x00, 0x31, 0x38, 0x30, 0x00, 0x20, 0x20, 0x20, 0x00, 0x32, 0x32, 0x35, 0x00,
        0x20, 0x20, 0x20, 0x00, 0x32, 0x37, 0x30, 0x00, 0x20, 0x20, 0x20, 0x00, 0x33, 0x31, 0x35, 0x00,
        0x20, 0x20, 0x20, 0x00, 0x1b, 0x00, 0x18, 0x00, 0x15, 0x00, 0x12, 0x00, 0x0f, 0x00, 0x0c, 0x00,
        0x09, 0x00, 0x06, 0x00, 0x03, 0x00, 0x00, 0x00, 0x20, 0x00, 0x1e, 0x00, 0x24, 0x00, 0x22, 0x00,
        0x0f, 0x00, 0x0c, 0x00, 0x09, 0x00, 0x06, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00,
    }};
/* clang-format on */
uint8 *tapeDigitStrip = g_hudTapeTables.digitStrip;
uint8 *compassTapeBuf = g_hudTapeTables.compassBuf;
/* pitchLabelTable: pitch-ladder rung labels, 4-byte null-terminated entries
 * ("-70".."-90","00","10".."90"..), indexed by tapeCursorX. */
/* clang-format off */
uint8 pitchLabelTable[92] = {
    0x2d, 0x37, 0x30, 0x00, 0x2d, 0x38, 0x30, 0x00, 0x2d, 0x39, 0x30, 0x00, 0x2d, 0x38, 0x30, 0x00,
    0x2d, 0x37, 0x30, 0x00, 0x2d, 0x36, 0x30, 0x00, 0x2d, 0x35, 0x30, 0x00, 0x2d, 0x34, 0x30, 0x00,
    0x2d, 0x33, 0x30, 0x00, 0x2d, 0x32, 0x30, 0x00, 0x2d, 0x31, 0x30, 0x00, 0x30, 0x30, 0x00, 0x00,
    0x31, 0x30, 0x00, 0x00, 0x32, 0x30, 0x00, 0x00, 0x33, 0x30, 0x00, 0x00, 0x34, 0x30, 0x00, 0x00,
    0x35, 0x30, 0x00, 0x00, 0x36, 0x30, 0x00, 0x00, 0x37, 0x30, 0x00, 0x00, 0x38, 0x30, 0x00, 0x00,
    0x39, 0x30, 0x00, 0x00, 0x38, 0x30, 0x00, 0x00, 0x37, 0x30, 0x00, 0x00,
};
/* clang-format on */
int16 tapeSprite0[15] = {0, 0, 0, 0, 0x5a, 0x10, 0x8d, 3, 0, 0xc7, 0, 0x136, 0xf01, 7, 7};
int16 tapeSprite1[15] = {0, 0, 0x29, 0, 0x93, 0x2e, 0x19, 0x11, 0, 0xc7, 0, 0x136, 0xf01, 7, 7};

/* Fill a rectangle with the colour of the page descriptor. */
int16 FAR fillSpanRect(const struct PageDesc *pageDesc, int16 left, int16 top, int16 right, int16 bottom) {
    int pitch, y;
    uint8 *px = gfx_pagePixels((int)pageDesc->page, &pitch);
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right > LOGICAL_WIDTH - 1) right = LOGICAL_WIDTH - 1;
    if (bottom > LOGICAL_HEIGHT - 1) bottom = LOGICAL_HEIGHT - 1;
    if (!px || right < left) return 0;
    for (y = top; y <= bottom; y++)
        memset(px + (size_t)y * pitch + left, (uint8)pageDesc->color, (size_t)(right - left + 1));
    return 0;
}

/* Per-frame rect fill (target-view horizon, radar-scope backdrop, damage flash):
 * draws IMMEDIATELY over the composited frame on a GL vector frame (so it lands in
 * true call order, under the frame's immediate MFD/scope/HUD content, and never
 * dirties the retained page), and bakes into the page on the software backend. The
 * fill colour is (uint8)pageDesc->color, as fillSpanRect reads it. */
int __far fillSpanRectImmediate(const struct PageDesc *pageDesc, int left, int top, int right, int bottom) {
    if (r2d_vectorActive()) {
        r2d_submitRect(left, top, right, bottom, (uint8)pageDesc->color);
        return 0;
    }
    return fillSpanRect(pageDesc, (int16)left, (int16)top, (int16)right, (int16)bottom);
}

/* helpers: little-endian word view of a byte buffer. */
#define W16(p) rdI16(p)            /* unaligned-safe 16-bit read */
#define W16W(p, v) wrI16((p), (v)) /* unaligned-safe 16-bit write */

/* What drawText cuts off at the edges of the text descriptor */
#define CLIP_ROWS 1
#define CLIP_RIGHT 2
#define CLIP_LEFT 3
#define CLIP_NONE 4
#define CLIP_ALL 6

/* Sides for gfx_drawTapeTicks */
#define TICKS_LEFT 0
#define TICKS_RIGHT 2

static void setFill(int16 color) { gfx_setColor(color); }
static void drawLine(int16 x1, int16 y1, int16 x2, int16 y2) {
    gfx_drawLine((uint16)x1, (uint16)y1, (uint16)x2, (uint16)y2);
}
static void drawText(struct PageDesc *text, const uint8 *string, int16 clip) {
    gfx_drawGlyphStr(text, (const char *)string, clip);
}

/* Advance width of a label string in font `fontIdx` (sums the per-char metric the
 * glyph engine itself advances by), for right-aligning the rotated GL labels. */
static float glyphStrWidthF(const uint8 *s, int fontIdx) {
    int w = 0, i;
    for (i = 0; i < 4 && s[i] != 0; i++) w += gfx_charWidth(s[i], (uint16)fontIdx);
    return (float)w;
}

/* One rotated pitch-ladder label (GL native-res path): place `str` in the rung's own
 * rotated frame at the float end vertex (vx,vy) — `side` -1 = left end (text
 * right-aligned a gap before the vertex), +1 = right end (a gap past it) — vertically
 * centred on the line. Replaces rungLabelOffsets, whose
 * integer 64-bucket curves place UPRIGHT text and step ~1px as roll sweeps; the
 * analytic basis placement is continuous and rotates with the rung. */
static void drawPitchLabelRot(const uint8 *str, float vx, float vy,
                              float exX, float exY, float eyX, float eyY, int side,
                              int cx0, int cy0, int cx1, int cy1) {
    int font = tapeText2.font;
    float along = (side < 0) ? -(glyphStrWidthF(str, font) + 2.0f) : 2.0f;
    float fx = vx + pitchLabelX + exX * along - eyX * 2.0f;
    float fy = vy + pitchLabelY + exY * along - eyY * 2.0f;
    gfx_drawGlyphStrRot((const char *)str, font, tapeText2.color, fx, fy,
                        exX, exY, eyX, eyY, cx0, cy0, cx1, cy1);
}

/* Native-res sub-pixel submission of one pitch-ladder (steep climb/dive) rung
 * segment: fold in the ladder's blit-offset viewport origin and draw offset, then
 * submit float endpoints to the GL overlay clipped to the ladder window (the same
 * region drawClipLineGlobal + the pitchBlitOfs origin produce). Mirrors
 * drawHudViewLineF; the software path stays on drawClipLineGlobal. */
static void submitPitchRungF(float x1, float y1, float x2, float y2) {
    int vx = (uint16)pitchBlitOfs % 320;
    int vy = (uint16)pitchBlitOfs / 320;
    r2d_submitScopeLine(x1 + pitchDrawX + (float)vx, y1 + pitchDrawY + (float)vy,
                        x2 + pitchDrawX + (float)vx, y2 + pitchDrawY + (float)vy, COLOR_LIGHTGRAY,
                        vx, vy, pitchClipMaxX + vx + 1, pitchClipMaxY + vy + 1, 1.0f);
}

void FAR setupHudLayoutFar(void) {
    tapeSprite0[0] = tapeSprite1[0] = tapeSprite2[0] = tapeSprite3[0] = gfxBufSeg;
    halfScaleRender = 0;
    if (halfScaleRender == 1) {
        /* the smaller gauges */
        tapeOriginX = 100;
        tapeCursorBackShift = 8;
        tapeTickPitch = 10;
        tapeScaleShift = 0;
        speedTapeTickStep = 0x66;
        altTapeTickStep = 0xcc;
        headingBase = 136;
        headingPixPerDeg = 18;
        compassWrapLimit = 175;
        headingModulus = 4;
        headingWrapOffset = 2;
        pitchVtxX0 = (int16)0xffe9;
        pitchVtxX1 = (int16)0xfff8;
        pitchVtxX2 = 9;
        pitchVtxX3 = 23;
        pitchRungVStep = 26;
        pitchCenterY = 52;
        pitchDrawX = 31;
        pitchDrawY = 13;
        pitchLabelY = 80;
        pitchLabelX = 159;
        pitchBlitOfs = (int16)gfx_getPresetOffset1();
        pitchClipMaxX = 66;
        pitchClipMaxY = 37;
        geeReadoutX = 108;
        tapeText0.clipTop = 68;
        tapeText0.clipBottom = 96;
        tapeText0.font = 2;
        tapeText1.font = tapeText2.font = tapeText3.font = 2;
        tapeText1.y = 59;
        tapeText1.clipLeft = 130;
        tapeText1.clipRight = 188;
        tapeSprite1[1] = 147;
        tapeSprite1[2] = 20;
        tapeSprite1[4] = 153;
        tapeSprite1[5] = 76;
        tapeSprite1[6] = 13;
        tapeSprite1[7] = 9;
        tapeSprite0[4] = 130;
        tapeSprite0[5] = 64;
        tapeSprite0[6] = 59;
        tapeSprite0[7] = 2;
        tapeText2.clipTop = 68;
        tapeText2.clipLeft = 127;
        tapeText2.clipRight = 195;
        tapeText3.y = 63;
    } else {
        /* the full-size gauges */
        tapeOriginX = 94;
        tapeCursorBackShift = 17;
        tapeTickPitch = 20;
        tapeScaleShift = 1;
        speedTapeTickStep = 0x31;
        altTapeTickStep = 0xff;
        headingBase = 109;
        headingPixPerDeg = 45;
        compassWrapLimit = 248;
        headingModulus = 10;
        headingWrapOffset = 5;
        pitchVtxX0 = (int16)0xffc4;
        pitchVtxX1 = (int16)0xfff1;
        pitchVtxX2 = 16;
        pitchVtxX3 = 60;
        pitchRungVStep = 52;
        pitchCenterY = 104;
        pitchDrawX = 79;
        pitchDrawY = 36;
        pitchLabelY = 56;
        pitchLabelX = 159;
        pitchBlitOfs = (int16)gfx_getPresetOffset2();
        pitchClipMaxX = 160;
        pitchClipMaxY = 76;
        geeReadoutX = 60;
        tapeText0.clipTop = 26;
        tapeText0.clipBottom = 86;
        tapeText0.font = 0;
        tapeText1.font = tapeText2.font = tapeText3.font = 0;
        tapeText1.y = 10;
        tapeText1.clipLeft = 90;
        tapeText1.clipRight = 230;
        tapeSprite1[1] = 130;
        tapeSprite1[2] = 38;
        tapeSprite1[4] = 147;
        tapeSprite1[5] = 48;
        tapeSprite1[6] = 25;
        tapeSprite1[7] = 15;
        tapeSprite0[4] = 90;
        tapeSprite0[5] = 16;
        tapeSprite0[6] = 141;
        tapeSprite0[7] = 3;
        tapeText2.clipTop = 20;
        tapeText2.clipLeft = 78;
        tapeText2.clipRight = 241;
        tapeText3.y = 16;
    }
}

static void drawSpeedTape(void) {
    int16 di;
    int8 dl;
    uint16 knots = currentSpeedKnots;
    uint8 al;
    dl = (int8)((knots / 50) - 1);
    knots = (uint16)((knots % 50) << tapeScaleShift);
    al = (uint8)((knots / 5) + tapeOriginX);
    tapeText0.y = al;
    tapeRenderMode = (uint8)dl;
    al = (uint8)(al - tapeCursorBackShift);
    tapeRenderX = al;
    di = ((uint8)dl) * 2;
    tapePageCounter = 4;
    for (;;) {
        tapeText0.y -= tapeTickPitch;
        tapeText0.x = speedTapeTickStep;
        if (di >= 40) {
            di = 0;
            tapeRenderX -= tapeTickPitch;
            /* from 900 to 949 knots this is the last label; the original runs on */
            if (--tapePageCounter == 0) break;
            continue;
        }
        W16W(speedLabelBuf, W16(tapeDigitStrip + di + 8));
        W16W(speedLabelBuf + 2, W16(tapeDigitStrip + di + 0x58));
        drawText(&tapeText0, speedLabelBuf, CLIP_ROWS);
        di += 2;
        if (--tapePageCounter == 0) break;
    }
    gfx_drawTapeTicks(tapeRenderX, tapeRenderMode, halfScaleRender, TICKS_LEFT);

    /* speed-indicator tick marks */
    setFill(COLOR_WHITE);
    if (halfScaleRender != 0) {
        drawLine(122, 82, 124, 82);
        drawLine(196, 82, 198, 82);
        drawLine(159, 67, 159, 68);
    } else {
        drawLine(73, 56, 76, 56);
        drawLine(243, 56, 246, 56);
        drawLine(159, 20, 159, 22);
    }
}

static void drawAltitudeTape(void) {
    int16 di;
    int8 dl;
    uint16 alt = (uint16)altitude;
    int16 thousands = (int16)(alt / 1000) - 1;
    uint16 rem = (uint16)(alt % 1000);
    uint16 hundredsPix;
    altRemainder = rem;
    hundredsPix = (uint16)((rem << tapeScaleShift) / 100);
    di = thousands * 2;
    tapePageCounter = 4;
    if (di < 0) {
        /* altitude < 1000 ft: build the hundreds tape */
        uint8 al;
        dl = (int8)((altRemainder / 100) - 1);
        rem = (uint16)((altRemainder % 100) << tapeScaleShift);
        al = (uint8)((rem / 10) + tapeOriginX);
        tapeText0.y = al;
        tapeRenderMode = (uint8)dl;
        al = (uint8)(al - tapeCursorBackShift);
        tapeRenderX = al;
        di = ((uint8)dl) * 2;
        for (;;) {
            tapeText0.y -= tapeTickPitch;
            tapeText0.x = altTapeTickStep;
            if (di >= 40) {
                di = 0;
                tapePageCounter--;
                tapeRenderX -= tapeTickPitch;
                continue;
            }
            tapeDigitStrip[0] = tapeDigitStrip[di + 0xa9];
            drawText(&tapeText0, tapeDigitStrip, CLIP_ROWS);
            di += 2;
            if (--tapePageCounter == 0) goto alt_done;
            if (di >= 20) {
                di = 2;
                break;
            } /* jump into the thousands loop */
        }
    } else {
        /* altitude >= 1000 ft */
        tapeText0.y = (int16)(hundredsPix + tapeOriginX);
        tapeRenderMode = 2;
        tapeRenderX = (int16)(hundredsPix + tapeOriginX - tapeCursorBackShift);
    }
    /* thousands tape (shared tail, also entered from the hundreds loop) */
    for (;;) {
        tapeText0.y -= tapeTickPitch;
        tapeText0.x = altTapeTickStep;
        if (di == 0) {
            drawText(&tapeText0, tapeDigitStrip + 4, CLIP_ROWS);
        } else {
            W16W(altLabelBuf, W16(tapeDigitStrip + di + 0xa8));
            drawText(&tapeText0, altLabelBuf, CLIP_ROWS);
        }
        di += 2;
        if (--tapePageCounter == 0) break;
    }
alt_done:
    gfx_drawTapeTicks(tapeRenderX, tapeRenderMode, halfScaleRender, TICKS_RIGHT);
}

static void drawCompass(void) {
    int16 di;
    uint16 head = (uint16)(ourHeading - 0x2000);
    uint8 head_hi = (uint8)((head >> 8) & 0xff);
    uint16 s = (uint16)((head & 0x1f80) << 1);
    uint16 prod = (uint16)((s >> 8) & 0xff) * (uint16)(uint8)headingPixPerDeg;
    uint16 p6 = (uint16)(prod >> 6);
    int16 idx;
    compassMarkerPhase = (uint8)(p6 & 0xff);
    compassDrawX = (uint8)((uint8)headingBase - (uint8)((p6 >> 8) & 0xff));
    tapeText1.x = compassDrawX;
    compassScrollIdx = (head_hi >> 2) & 0x38;

    drawText(&tapeText1, compassTapeBuf + 132 + compassScrollIdx, CLIP_RIGHT);

    compassScrollIdx = (compassScrollIdx + 8) & 0x3f;
    compassDrawX += headingPixPerDeg;
    tapeText1.x = compassDrawX;
    drawText(&tapeText1, compassTapeBuf + 132 + compassScrollIdx, CLIP_NONE);

    compassScrollIdx = (compassScrollIdx + 8) & 0x3f;
    compassDrawX += headingPixPerDeg;
    tapeText1.x = compassDrawX;
    drawText(&tapeText1, compassTapeBuf + 132 + compassScrollIdx, CLIP_NONE);

    if ((uint16)compassDrawX < (uint16)compassWrapLimit) {
        uint8 *bx;
        compassScrollIdx = (compassScrollIdx + 8) & 0x3f;
        bx = compassTapeBuf + 132 + compassScrollIdx;
        W16W(bx + 4, W16(bx));
        W16W(bx + 6, W16(bx + 2));
        bx += 4;
        compassDrawX += headingPixPerDeg;
        tapeText1.x = compassDrawX;
        drawText(&tapeText1, bx, CLIP_LEFT);

        /* directional marker sprite (selected by heading modulo) */
        idx = compassMarkerPhase % (uint8)headingModulus;
        if (ourHeading & 0x2000) idx += headingWrapOffset;
        if (idx >= headingModulus) idx -= headingModulus;
        di = idx * 2;
        if (halfScaleRender == 1)
            tapeSprite0[2] = W16(compassTapeBuf + 0xd8 + di);
        else
            tapeSprite0[2] = W16(compassTapeBuf + 0xc4 + di);
        gfx_blitSprite((struct SpriteParams *)tapeSprite0);
    }
}

static void drawGaugeFrame(void) {
    if (halfScaleRender == 0) {
        drawLine(46, 96, 46, 15);
        drawLine(274, 96, 274, 15);
        setFill(COLOR_DARKGRAY);
        drawLine(45, 96, 45, 15);
        drawLine(275, 96, 275, 15);
        drawLine(275, 15, 232, 3);
        drawLine(232, 3, 89, 3); /* meet the left diagonal's (89,3) exactly (was 90: 1px gap) */
        drawLine(45, 15, 89, 3);
    } else {
        drawLine(103, 96, 103, 63);
        drawLine(217, 96, 217, 63);
        setFill(COLOR_DARKGRAY);
        drawLine(102, 96, 102, 63);
        drawLine(218, 96, 218, 63);
        drawLine(217, 63, 196, 57);
        drawLine(196, 57, 124, 57);
        drawLine(124, 57, 103, 63);
    }
}

/* Fill compassTapeBuf with the unrotated line vertices of the five visible pitch
 * rungs, the first at row bxY. Returns the byte offset of the last vertex. */
static int16 buildPitchRungs(int16 bxY) {
    int16 di, si;
    int8 dl;
    int16 cl, ch;

    dl = (int8)(tapeCursorX & 0xff);
    cl = 5;
    di = 0;
    si = 0;
    ch = 0;

    for (;;) {
        int16 d = dl;
        if (d == 9) { /* single short rung */
            W16W(compassTapeBuf + 0xec + di, pitchVtxX0);
            W16W(compassTapeBuf + 0xee + di, pitchVtxX3);
            W16W(compassTapeBuf + 0x15c + di, bxY);
            W16W(compassTapeBuf + 0x15e + di, bxY);
            compassTapeBuf[0x1cc + si] = 1;
            compassTapeBuf[0x1cd + si] = 0;
            W16W(compassTapeBuf + 0x1e8 + si, di);
            di += 2;
            W16W(compassTapeBuf + 0x1e9 + si, di);
            di += 2;
            si += 2;
            bxY -= pitchRungVStep;
            ch += 1;
        } else if (d > 9) { /* 3-segment rung, shifted -5 */
            W16W(compassTapeBuf + 0xec + di, pitchVtxX0);
            W16W(compassTapeBuf + 0xee + di, pitchVtxX0);
            W16W(compassTapeBuf + 0xf0 + di, pitchVtxX3);
            W16W(compassTapeBuf + 0xf2 + di, pitchVtxX3);
            W16W(compassTapeBuf + 0x15e + di, bxY);
            W16W(compassTapeBuf + 0x160 + di, bxY);
            W16W(compassTapeBuf + 0x15c + di, bxY - 5);
            W16W(compassTapeBuf + 0x162 + di, bxY - 5);
            compassTapeBuf[0x1cc + si] = 3;
            compassTapeBuf[0x1cd + si] = 0;
            di += 2;
            W16W(compassTapeBuf + 0x1e8 + si, di);
            di += 2;
            W16W(compassTapeBuf + 0x1e9 + si, di);
            di += 4;
            si += 2;
            bxY -= pitchRungVStep;
            ch += 3;
        } else if (d == -9 || d == 0) { /* full 4-vertex rung */
            W16W(compassTapeBuf + 0xec + di, pitchVtxX0);
            W16W(compassTapeBuf + 0xee + di, pitchVtxX1);
            W16W(compassTapeBuf + 0xf0 + di, pitchVtxX2);
            W16W(compassTapeBuf + 0xf2 + di, pitchVtxX3);
            W16W(compassTapeBuf + 0x15c + di, bxY);
            W16W(compassTapeBuf + 0x15e + di, bxY);
            W16W(compassTapeBuf + 0x160 + di, bxY);
            W16W(compassTapeBuf + 0x162 + di, bxY);
            compassTapeBuf[0x1cc + si] = 1;
            compassTapeBuf[0x1cd + si] = 1;
            W16W(compassTapeBuf + 0x1e8 + si, di);
            di += 6;
            W16W(compassTapeBuf + 0x1e9 + si, di);
            di += 2;
            si += 2;
            bxY -= pitchRungVStep;
            ch += 2;
        } else if (d < -9) { /* 4-segment rung, shifted +5 */
            W16W(compassTapeBuf + 0xec + di, pitchVtxX0);
            W16W(compassTapeBuf + 0xee + di, pitchVtxX0);
            W16W(compassTapeBuf + 0xf0 + di, pitchVtxX1);
            W16W(compassTapeBuf + 0xf2 + di, pitchVtxX2);
            W16W(compassTapeBuf + 0xf4 + di, pitchVtxX3);
            W16W(compassTapeBuf + 0xf6 + di, pitchVtxX3);
            W16W(compassTapeBuf + 0x15e + di, bxY);
            W16W(compassTapeBuf + 0x160 + di, bxY);
            W16W(compassTapeBuf + 0x162 + di, bxY);
            W16W(compassTapeBuf + 0x164 + di, bxY);
            W16W(compassTapeBuf + 0x15c + di, bxY + 5);
            W16W(compassTapeBuf + 0x166 + di, bxY + 5);
            compassTapeBuf[0x1cc + si] = 2;
            compassTapeBuf[0x1cd + si] = 2;
            di += 2;
            W16W(compassTapeBuf + 0x1e8 + si, di);
            di += 6;
            W16W(compassTapeBuf + 0x1e9 + si, di);
            di += 4;
            si += 2;
            bxY -= pitchRungVStep;
            ch += 4;
        } else if (d > 0) { /* 1..8: 3-segment rung, +5 */
            W16W(compassTapeBuf + 0xec + di, pitchVtxX0);
            W16W(compassTapeBuf + 0xee + di, pitchVtxX0);
            W16W(compassTapeBuf + 0xf0 + di, pitchVtxX3);
            W16W(compassTapeBuf + 0xf2 + di, pitchVtxX3);
            W16W(compassTapeBuf + 0x15e + di, bxY);
            W16W(compassTapeBuf + 0x160 + di, bxY);
            W16W(compassTapeBuf + 0x15c + di, bxY + 5);
            W16W(compassTapeBuf + 0x162 + di, bxY + 5);
            compassTapeBuf[0x1cc + si] = 3;
            compassTapeBuf[0x1cd + si] = 0;
            di += 2;
            W16W(compassTapeBuf + 0x1e8 + si, di);
            di += 2;
            W16W(compassTapeBuf + 0x1e9 + si, di);
            di += 4;
            si += 2;
            bxY -= pitchRungVStep;
            ch += 3;
        } else { /* -8..-1: 4-segment rung, -5 */
            W16W(compassTapeBuf + 0xec + di, pitchVtxX0);
            W16W(compassTapeBuf + 0xee + di, pitchVtxX0);
            W16W(compassTapeBuf + 0xf0 + di, pitchVtxX1);
            W16W(compassTapeBuf + 0xf2 + di, pitchVtxX2);
            W16W(compassTapeBuf + 0xf4 + di, pitchVtxX3);
            W16W(compassTapeBuf + 0xf6 + di, pitchVtxX3);
            W16W(compassTapeBuf + 0x15e + di, bxY);
            W16W(compassTapeBuf + 0x160 + di, bxY);
            W16W(compassTapeBuf + 0x162 + di, bxY);
            W16W(compassTapeBuf + 0x164 + di, bxY);
            W16W(compassTapeBuf + 0x15c + di, bxY - 5);
            W16W(compassTapeBuf + 0x166 + di, bxY - 5);
            compassTapeBuf[0x1cc + si] = 2;
            compassTapeBuf[0x1cd + si] = 2;
            di += 2;
            W16W(compassTapeBuf + 0x1e8 + si, di);
            di += 6;
            W16W(compassTapeBuf + 0x1e9 + si, di);
            di += 4;
            si += 2;
            bxY -= pitchRungVStep;
            ch += 4;
        }
        dl = (int8)(dl + 1);
        if (--cl == 0) break;
    }
    tapeChar = (uint8)ch;
    di -= 2;
    return di;
}

static void drawPitchRungs(int vectorLadder) {
    int16 di, si;

    di = 0;
    si = 0;
    tapeColumn = 0;
    for (;;) {
        if (vectorLadder) {
            /* sub-pixel native-res rung (di>>1 = current vertex index) */
            submitPitchRungF(g_ladderFx[di >> 1], g_ladderFy[di >> 1],
                             g_ladderFx[(di >> 1) + 1], g_ladderFy[(di >> 1) + 1]);
        } else {
            lineX1 = W16(compassTapeBuf + 0xec + di) + pitchDrawX;
            lineY1 = W16(compassTapeBuf + 0x15c + di) + pitchDrawY;
            lineX2 = W16(compassTapeBuf + 0xee + di) + pitchDrawX;
            lineY2 = W16(compassTapeBuf + 0x15e + di) + pitchDrawY;
            drawClipLineGlobal();
        }
        di += 2;
        tapeColumn++;
        if (--compassTapeBuf[0x1cc + si] != 0) continue;
        di += 2;
        si++;
        if (compassTapeBuf[0x1cc + si] == 0) si++;
        if ((int16)tapeColumn < (int8)tapeChar) continue;
        break;
    }
}

/* Where to place a label next to the end of a rung of the pitch ladder, for 64 steps of roll:
 * x and y, then the same for the wider labels below the horizon. */
static const int16 rungLabelOffsets[4][64] = {
    {2, 2, 2, 2, 2, 1, 1, 1, 0, 0, 0, 0, -1, -1, -2, -2,
     -3, -4, -4, -5, -5, -6, -6, -7, -7, -8, -8, -8, -9, -9, -9, -9,
     -9, -9, -9, -9, -9, -8, -8, -8, -7, -7, -6, -6, -5, -5, -4, -4,
     -3, -2, -2, -1, -1, 0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 2},
    {-1, -2, -2, -3, -3, -4, -4, -5, -5, -6, -6, -6, -7, -7, -7, -7,
     -7, -7, -7, -7, -7, -6, -6, -6, -5, -5, -4, -4, -3, -3, -2, -2,
     -1, 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 3, 4, 4, 4, 4,
     4, 4, 4, 4, 4, 3, 3, 3, 2, 2, 1, 1, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, -1, -1, -2, -2, -3, -3, -4, -4,
     -5, -6, -6, -7, -7, -8, -8, -9, -9, -10, -10, -10, -11, -11, -11, -11,
     -11, -11, -11, -11, -11, -10, -10, -10, -9, -9, -8, -8, -7, -7, -6, -6,
     -5, -4, -4, -3, -3, -2, -2, -1, -1, 0, 0, 0, 0, 0, 0, 0},
    {-1, -2, -2, -3, -3, -4, -4, -5, -5, -6, -6, -6, -7, -7, -7, -7,
     -7, -7, -7, -7, -7, -6, -6, -6, -5, -5, -4, -4, -3, -3, -2, -2,
     -1, 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 3, 4, 4, 4, 4,
     4, 4, 4, 4, 4, 3, 3, 3, 2, 2, 1, 1, 0, 0, 0, 0}};

/* rung labels (rolled into position via rungLabelOffsets) */
static void drawPitchLabels(int vectorLadder) {
    int16 si;

    si = 0;
    tapeCursorX += 11;
    {
        int16 rollIdx = (((uint16)ourRoll >> 8) >> 2) & 0xff;
        tapeRollOfsA0 = rungLabelOffsets[0][rollIdx];
        tapeRollOfsA1 = rungLabelOffsets[1][rollIdx];
        tapeRollOfsA2 = rungLabelOffsets[2][rollIdx];
        tapeRollOfsA3 = rungLabelOffsets[3][rollIdx];
        /* the other end of the rung, half a turn further on */
        rollIdx = ((((uint16)ourRoll >> 8) + 0x80) & 0xff) >> 2;
        tapeRollOfsB0 = rungLabelOffsets[0][rollIdx];
        tapeRollOfsB1 = rungLabelOffsets[1][rollIdx];
        tapeRollOfsB2 = rungLabelOffsets[2][rollIdx];
        tapeRollOfsB3 = rungLabelOffsets[3][rollIdx];
    }
    {
        /* Rotated sub-grid label geometry (GL native-res path): the roll
         * basis so labels rotate with the rungs, and the glyph clip window
         * (tapeText2's two X / two Y bounds, normalised half-open). */
        float exX = 1.0f, exY = 0.0f, eyX = 0.0f, eyY = 1.0f;
        int lcx0, lcy0, lcx1, lcy1;
        int16 seg = 5;
        if (vectorLadder) hudLabelBasis(&exX, &exY, &eyX, &eyY);
        lcx0 = (tapeText2.clipLeft < tapeText2.clipRight) ? tapeText2.clipLeft : tapeText2.clipRight;
        lcx1 = ((tapeText2.clipLeft > tapeText2.clipRight) ? tapeText2.clipLeft : tapeText2.clipRight) + 1;
        lcy0 = (tapeText2.clipTop < tapeText2.clipBottom) ? tapeText2.clipTop : tapeText2.clipBottom;
        lcy1 = ((tapeText2.clipTop > tapeText2.clipBottom) ? tapeText2.clipTop : tapeText2.clipBottom) + 1;
        for (;;) {
            int16 idx4, vi, ax;
            /* first (B) label */
            idx4 = tapeCursorX * 4;
            if (idx4 >= 0 && idx4 + 3 < (int16)sizeof(pitchLabelTable)) {
                W16W(tapeDrawStr, W16(pitchLabelTable + idx4));
                W16W(tapeDrawStr + 2, W16(pitchLabelTable + idx4 + 2));
            } else {
                tapeDrawStr[0] = 0;
            }
            vi = W16(compassTapeBuf + 0x1e8 + si) & 0xff;
            if (vectorLadder) {
                /* left rung end: rotated label, right-aligned before it */
                drawPitchLabelRot(tapeDrawStr, g_ladderFx[vi >> 1], g_ladderFy[vi >> 1],
                                  exX, exY, eyX, eyY, -1, lcx0, lcy0, lcx1, lcy1);
            } else {
                ax = W16(compassTapeBuf + 0xec + vi);
                ax = (int16)(ax + ((idx4 >= 0x2c) ? tapeRollOfsB0 : tapeRollOfsB2));
                tapeText2.x = ax + pitchLabelX;
                ax = W16(compassTapeBuf + 0x15c + vi);
                ax = (int16)(ax + ((vi >= 0x2c) ? tapeRollOfsB1 : tapeRollOfsB3));
                tapeText2.y = ax + pitchLabelY;
                drawText(&tapeText2, tapeDrawStr, CLIP_ALL);
            }
            si++;
            /* second (A) label */
            idx4 = tapeCursorX * 4;
            if (idx4 >= 0 && idx4 + 3 < (int16)sizeof(pitchLabelTable)) {
                W16W(tapeDrawStr, W16(pitchLabelTable + idx4));
                W16W(tapeDrawStr + 2, W16(pitchLabelTable + idx4 + 2));
            } else {
                tapeDrawStr[0] = 0;
            }
            vi = W16(compassTapeBuf + 0x1e8 + si) & 0xff;
            if (vectorLadder) {
                /* right rung end: rotated label, a gap past it */
                drawPitchLabelRot(tapeDrawStr, g_ladderFx[vi >> 1], g_ladderFy[vi >> 1],
                                  exX, exY, eyX, eyY, 1, lcx0, lcy0, lcx1, lcy1);
            } else {
                ax = W16(compassTapeBuf + 0xec + vi);
                ax = (int16)(ax + ((idx4 >= 0x2c) ? tapeRollOfsA0 : tapeRollOfsA2));
                tapeText2.x = ax + pitchLabelX;
                ax = W16(compassTapeBuf + 0x15c + vi);
                ax = (int16)(ax + ((vi >= 0x2c) ? tapeRollOfsA1 : tapeRollOfsA3));
                tapeText2.y = ax + pitchLabelY;
                drawText(&tapeText2, tapeDrawStr, CLIP_ALL);
            }
            si++;
            tapeCursorX++;
            if (--seg == 0) break;
        }
    }
}

static void drawPitchLadder(void) {
    int16 di, ch;
    int16 pitch = ourPitch;
    uint16 apFull = (uint16)(pitch < 0 ? -pitch : pitch); /* full-precision |pitch| */
    uint16 ap = apFull >> 6;
    uint16 tScale = (uint16)hudPitchScale(ap);
    uint16 t;
    int16 subY;
    int vectorLadder = r2d_vectorActive();
    /* Sub-pixel vertical-scroll offset the DOS integer path drops to the >>6 /
     * >>8 / /40 truncations, folded into the native-res rungs so the steep
     * climb/dive ladder glides instead of snapping in ~2px steps (same
     * sub-pixel-vector fix as the target box / scope lines). tScale untruncated
     * is |pitch|*360/16384; the scroll slope within a rung is rungVStep/40. */
    float dyFrac = ((float)((uint32)apFull * 360u) / 16384.0f - (float)tScale) *
                   ((float)pitchRungVStep / 40.0f);
    if (pitch < 0) dyFrac = -dyFrac;
    ch = (tScale / 40) & 0xff; /* centre rung index */
    t = (uint16)((tScale % 40) * (uint8)pitchRungVStep);
    subY = (int16)(t / 40);
    if (pitch < 0) subY = (uint8)pitchRungVStep - subY;
    subY = (uint8)(subY + pitchCenterY);
    if (pitch < 0) ch = (int8)(-(int8)ch - 1);
    tapeCursorX = (int8)ch - 2;

    di = buildPitchRungs(subY);

    /* rotate the built ladder vertices by roll. The
     * float companion (native-res overlay) rotates the UN-rotated buffer, so it
     * must run first. */
    if (vectorLadder) hudRotateLadderF(di, dyFrac, g_ladderFx, g_ladderFy);
    hudRotateLadder(di);

    /* draw the rotated segments (unless the high-G blackout is active) */
    if (pitchLadderVisible != 0) {
        int16 savedMaxX = clipMaxX;
        int16 savedMaxY = clipMaxY;
        setFill(COLOR_LIGHTGRAY);
        gfx_setBlitOffset(pitchBlitOfs);
        clipMaxX = pitchClipMaxX;
        clipMaxY = pitchClipMaxY;
        drawPitchRungs(vectorLadder);
        drawPitchLabels(vectorLadder);
        clipMaxY = savedMaxY;
        clipMaxX = savedMaxX;
        gfx_setBlitOffset(0);
    }
}

/* ===== drawHudTapes ===== */
static void drawHudTapes(void) {
    int16 page;

    /* the gauge frame / pitch ladder use the page-relative blit origin; the
     * tapes and compass draw at absolute coords. Reset the origin so the frame
     * lands where the original (which assumed offset 0) put it. */
    gfx_setBlitOffset(0);

    page = 0; /* single back buffer */
    tapeText0.page = tapeText1.page = tapeText2.page = tapeText3.page = page;
    tapeSprite0[3] = tapeSprite1[3] = tapeSprite2[3] = tapeSprite3[3] = page;

    drawSpeedTape();
    drawAltitudeTape();
    drawCompass();
    drawGaugeFrame();

    /* ---- HUD gun-sight ---- */
    if (hudDrawnFlag != 0)
        gfx_blitSprite((struct SpriteParams *)tapeSprite1);

    /* ---- G-meter readout ---- */
    tapeText3.x = geeReadoutX;
    drawText(&tapeText3, (const uint8 *)geeLoadMsg, CLIP_NONE);

    drawPitchLadder();
}

void FAR drawHudTapesFar(void) {
    drawHudTapes();
}

/* sin/cos via the shared 256-entry table + linear interpolation (16-bit angle:
 * high byte = table index, low byte = fraction). Same as sine(). */
static int16 sineOf(int16 angle) {
    uint16 a = (uint16)angle;
    int16 idx = (a >> 8) & 0xff;
    int16 frac = a & 0xff;
    int16 v0 = sineTable[idx];
    int16 v1 = sineTable[idx + 1];
    return v0 + (int16)((((long)(v1 - v0) * frac) + 0x80) >> 8);
}

/* Vertical gain that makes the GL pitch ladder a RIGID on-screen rotation. The ladder
 * transform squashes Y by 3/4 (= 3/131072 vs 1/32768 in X); the 2D present then
 * stretches Y by parY = (320/200)/(4:3) = 1.2. The DOS product is 0.75*1.2 = 0.9 — a
 * rotation-plus-squash, so a local right angle (rung vs its bend tick) shears off
 * perpendicular, worsening with roll. Using 1/parY here makes the net gain 1.0, so
 * the bends stay square at any roll. Software keeps the DOS 3/4 (hudRotateLadder). */
static const float LADDER_ASPECT =
    (float)LOGICAL_HEIGHT / (float)LOGICAL_WIDTH * TARGET_DAR; /* = 1/1.2 */

/* pitch -> ladder pixel offset: (|pitch|>>6) * 360, taking the high bytes. */
int FAR CDECL hudPitchScale(int ap) {
    return (int)(((unsigned long)(uint16)ap * 360u) >> 8);
}

/* Clip the global segment (lineX1,lineY1)-(lineX2,lineY2) to the window
 * [0,clipMaxX] x [0,clipMaxY], then emit the visible part via gfx_drawLine
 * (which folds in the current blitOffset window origin, clips to the page and
 * uses the stored fill colour). */
int FAR drawClipLineGlobal(void) {
    if (clipLineToWindow())
        gfx_drawLine((uint16)lineX1, (uint16)lineY1, (uint16)lineX2, (uint16)lineY2);
    return 0;
}

/* Where the ticks of the left and right tape are, and of the smaller ones: the columns, first rows and last rows */
static const int16 tapeScales[3][4] = {
    {71, 248, 120, 200}, {26, 26, 68, 68}, {86, 86, 98, 98}};

/* Draw the ticks of a tape, 2 rows apart and upwards. Every 5th is 2 pixels wide
 * and every 10th 3. startRow may be below the tape, side is TICKS_LEFT or
 * TICKS_RIGHT. */
void FAR CDECL gfx_drawTapeTicks(int16 startRow, int16 firstLabel, int16 smallHud, int16 side) {
    int16 outward = side ? 1 : -1;
    uint16 row = (uint16)(startRow - 1);
    uint16 column, firstRow, lastRow;
    int16 scale;
    int32 tick;
    smallHud &= 0xff;
    if ((int8)(firstLabel & 0xff) >= 1) row += 20;
    if (smallHud) {
        side += 4;
        row++;
    }
    scale = side / 2;
    if (scale < 0 || scale > 3) return;
    column = (uint16)tapeScales[0][scale];
    firstRow = (uint16)tapeScales[1][scale];
    lastRow = (uint16)tapeScales[2][scale];
    tick = 1;
    if (row > lastRow) {
        int32 skipped = ((int32)(uint16)(row - lastRow) + 1) / 2;
        row = (uint16)(row - (uint16)(skipped * 2L));
        tick += skipped;
    }
    for (;; tick++) {
        int16 phase = (int16)((tick - 1L) % 10L);
        int16 thick = (phase == 0) ? 10 : phase;
        if (row < firstRow) break;
        if (row <= lastRow && row < 200) {
            /* Submitted as 2D points so the GL backend draws the ticks crisply at native
             * resolution (software still plots them into the page). */
            int col = (int)column;
            r2d_submitPoint(col, (int)row, COLOR_WHITE);
            if (thick == 5 || thick == 10) {
                col += outward;
                r2d_submitPoint(col, (int)row, COLOR_WHITE);
            }
            if (thick == 10 && !smallHud) {
                col += outward;
                r2d_submitPoint(col, (int)row, COLOR_WHITE);
            }
        }
        row -= 2;
    }
}

/* rotate each built ladder vertex pair (x,y) by roll, and squash it to 3/4 of the
 * height. `di` is the highest vertex byte offset. */
void FAR CDECL hudRotateLadder(int16 di) {
    int32 cosRoll = (int32)sineOf((int16)(0x4000 - ourRoll));
    int32 sinRoll = (int32)sineOf((int16)(-ourRoll));
    for (; di >= 0; di -= 2) {
        int32 x = (int32)W16(compassTapeBuf + 0xec + di);
        int32 y = (int32)W16(compassTapeBuf + 0x15c + di);
        int16 nx, ny;
        int32 v;
        nx = (int16)(((cosRoll * x) << 1) >> 16);
        nx -= (int16)(((sinRoll * y) << 1) >> 16);
        v = cosRoll * y;
        v = (v << 1) + v;
        ny = (int16)((int16)(v >> 16) >> 1);
        v = sinRoll * x;
        v = (v << 1) + v;
        ny += (int16)((int16)(v >> 16) >> 1);
        W16W(compassTapeBuf + 0xec + di, nx);
        W16W(compassTapeBuf + 0x15c + di, ny);
    }
}

/* Float companion to hudRotateLadder for the GL native-res HUD overlay. Rotates the
 * built ladder vertices by roll in float (no int16 truncation) and folds the
 * sub-pixel pitch-scroll offset dyFrac into each vertex's Y, so the steep climb/dive
 * rungs glide instead of snapping to the 320x200 grid — the same sub-pixel-vector
 * fix as the target box / scope lines. Reads the UN-rotated buffer, so call it
 * BEFORE hudRotateLadder overwrites compassTapeBuf. Vertex k → outX[k],outY[k].
 * The arithmetic mirrors hudRotateLadder ((cosRoll*x)*2>>16 etc.) without the (int16)
 * truncations, which never wrap for the HUD's small vertex range. */
void FAR hudRotateLadderF(int16 di, float dyFrac, float *outX, float *outY) {
    float cosRoll = (float)sineOf((int16)(0x4000 - ourRoll));
    float sinRoll = (float)sineOf((int16)(-ourRoll));
    int16 o;
    for (o = 0; o <= di; o += 2) {
        float x = (float)(int16)W16(compassTapeBuf + 0xec + o);
        float y = (float)(int16)W16(compassTapeBuf + 0x15c + o) + dyFrac;
        outX[o >> 1] = (cosRoll * x - sinRoll * y) / 32768.0f;
        /* rigid on screen: LADDER_ASPECT cancels the present's parY (vs the DOS 3/4) */
        outY[o >> 1] = LADDER_ASPECT * (cosRoll * y + sinRoll * x) / 32768.0f;
    }
}

/* 320-space text basis for the rotated pitch-ladder labels: ex = unit step per glyph
 * column, ey = unit step per row. ex follows the rung's on-screen direction from the
 * ladder transform (a horizontal rung's screen delta is proportional to (cosRoll,
 * 0.75*sinRoll) — the 0.75 is the transform's Y/X gain ratio 3/4), so labels tilt with
 * (and stay parallel to) the lines; ey is its rigid perpendicular, pointing down at
 * roll 0. Normalised so glyph texels keep unit (one-320-pixel) size at any roll. */
void FAR hudLabelBasis(float *exX, float *exY, float *eyX, float *eyY) {
    float cosRoll = (float)sineOf((int16)(0x4000 - ourRoll));
    float sinRoll = (float)sineOf((int16)(-ourRoll));
    float dx = cosRoll, dy = LADDER_ASPECT * sinRoll; /* match the rigid line transform */
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 1e-3f) len = 1.0f;
    *exX = dx / len;
    *exY = dy / len;
    *eyX = -*exY;
    *eyY = *exX;
}
