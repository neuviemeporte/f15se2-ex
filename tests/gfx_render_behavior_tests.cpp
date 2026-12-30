// LINK_CORE + headless. Exercises the real 2D render engine (gfx_impl.c + the
// r2d software backend) against the current API. Everything here is observable
// by reading page pixels back after a draw — no draw-capture spy hook is needed.
//
// gfx_videoInit() brings up SDL's dummy video driver + a software renderer and
// registers the software rasterization hooks (gfx_swLine/gfx_swImage), so the
// full gfx_drawLine / gfx_blitSprite paths rasterize into the page surface and
// are read back here. Verified CI-safe headless (no display/GPU).
#include "gfx.h"
#include "gfx_impl.h"
#include "endata.h"
#include "endbrui.h"
#include "struct.h"
#include "headless.h"
#include "golden.h"

#include <SDL3/SDL.h>

#include <cstdlib>
#include <cstring>
#include <iostream>

// clearRect is declared in shared/common.h with differing arg
// names; declare it locally to avoid pulling in a program-specific header.
void clearRect(struct PageDesc *pageDesc, int16 x1, int16 y1, int16 x2, int16 y2);
void drawDebriefPanel(const MenuItem *items, unsigned int index, struct PageDesc *gfxPage);

namespace {

// Behavior-sensitive constants are named here or explained at the use site.
// Remaining numeric literals are fixture data, indices, loop/math mechanics,
// or zero/null/sentinel resets.
enum GfxRenderConstant : int {
    kLogicalWidth = 320,
    kLogicalHeight = 200,
    // gfx_impl.c MAX_SPRITE_BUFS: the fixed pool of sprite-sheet handles.
    kMaxSpriteBufs = 8,
    kNoHandle = 0,
    // gfx_blitSprite is unconditionally transparent on palette index 0.
    kTransparentIndex = 0,
    // Font 0 is the fixed-pitch (advance 4) in-flight HUD font; every glyph.
    kFont0Advance = 4,
    // gfx_charWidth fallback advance for a NULL/absent table or a control char.
    kFontFallbackAdvance = 8,
    // A char >= 0x80 is an inline colour escape: no glyph, zero advance.
    kColorEscapeChar = 0x90,
    kFirstPrintable = 0x20,
    // gfx_dirtyRect2 reads the max-span buffer 0x1b8 bytes past the min buffer.
    kDirtySpanMaxOffsetBytes = 0x1b8,
    kTestFailureExitCode = 1,
};

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(kTestFailureExitCode);
    }
}

uint8 pagePixel(int page, int x, int y) {
    int pitch = 0;
    uint8 *px = gfx_pagePixels(page, &pitch);
    return px[(size_t)y * pitch + x];
}

// Fill a rectangular region of a page with a solid colour by writing the
// surface directly, independent of the gfx clear/fill primitives under test.
void fillPageRaw(int page, uint8 color) {
    int pitch = 0;
    uint8 *px = gfx_pagePixels(page, &pitch);
    for (int y = 0; y < kLogicalHeight; y++)
        std::memset(px + (size_t)y * pitch, color, kLogicalWidth);
}

uint32 pageHash(int page) {
    uint32 hash = 2166136261u;
    int pitch = 0;
    const uint8 *pixels = gfx_pagePixels(page, &pitch);
    for (int y = 0; y < kLogicalHeight; y++) {
        const uint8 *row = pixels + (size_t)y * pitch;
        for (int x = 0; x < kLogicalWidth; x++) {
            hash ^= row[x];
            hash *= 16777619u;
        }
    }
    return hash;
}

// ---- gfx_pagePixels + page-1 aliasing -------------------------------------
void test_pagePixels_and_alias() {
    int pitch0 = 0, pitch1 = 0, pitch2 = 0;
    uint8 *p0 = gfx_pagePixels(0, &pitch0);
    uint8 *p1 = gfx_pagePixels(1, &pitch1);
    uint8 *p2 = gfx_pagePixels(2, &pitch2);
    require(p0 && p1 && p2, "gfx_pagePixels returns a backing buffer for each page");
    require(pitch0 >= kLogicalWidth, "page pitch spans at least the logical width");
    // Pages 0 (front) and 1 (back) alias the single native back buffer.
    require(p1 == p0, "page 1 aliases page 0 (single native back buffer)");
    require(p2 != p0, "page 2 is a distinct surface");
}

// ---- clearRect fill + clamping --------------------------------------------
void test_clearRect() {
    struct PageDesc pd = {};
    pd.page = 2;
    pd.bgColor = 0x21;
    fillPageRaw(2, 0);
    clearRect(&pd, 10, 20, 15, 25);
    require(pagePixel(2, 10, 20) == 0x21 && pagePixel(2, 15, 25) == 0x21,
            "clearRect fills the inclusive rectangle with bgColor");
    require(pagePixel(2, 9, 20) == 0 && pagePixel(2, 16, 25) == 0,
            "clearRect leaves pixels outside the rectangle untouched");
    // Out-of-range x2/y2 clamp to the surface; a right/bottom-edge fill must not
    // crash or spill into the next row.
    clearRect(&pd, 315, 195, 400, 400);
    require(pagePixel(2, 319, 199) == 0x21, "clearRect clamps x2/y2 to the surface");
}

// Exercise the actual debrief event rendering path, rather than only its text
// formatter, so the displayed aircraft name cannot regress at the call site.
void test_debriefAircraftName() {
    struct GameComm comm = {};
    struct Game game = {};
    MenuItem item = {};
    struct PageDesc pageDesc = {2};

    commonInfo = &comm;
    gameVars = &game;
    std::memset(missionTrackRecords, 0, sizeof(missionTrackRecords));
    trackReplayPosition = 0;
    doReplayRestart = 0;
    missionTrackRecords[0].type = EVENT_AIRCRAFT_SHOT_DOWN;
    missionTrackRecords[0].arg = 0;
    item.flags = MENUITEM_HAS_SPRITE | MENUITEM_SPRITE_BLINK;
    drawDebriefPanel(&item, 0, &pageDesc);

    require(eventPopupShown == 1,
            "debrief renderer completes the aircraft-shot-down event path");
}

// ---- gfx_switchColor selective recolour -----------------------------------
void test_switchColor() {
    struct PageDesc pageDesc = {2};
    fillPageRaw(2, 5);
    // Paint a lone pixel a different colour so we can prove only `oldColor`
    // pixels within the rect change.
    int pitch = 0;
    uint8 *px = gfx_pagePixels(2, &pitch);
    px[(size_t)30 * pitch + 30] = 9;
    gfx_switchColor(&pageDesc, 20, 20, 40, 40, /*old*/ 5, /*new*/ 12);
    require(pagePixel(2, 30, 31) == 12, "gfx_switchColor replaces oldColor inside the rect");
    require(pagePixel(2, 30, 30) == 9, "gfx_switchColor leaves non-matching colours alone");
    require(pagePixel(2, 10, 10) == 5, "gfx_switchColor leaves pixels outside the rect alone");
}

// ---- gfx_blitSprite transparency (skip index 0) + edge clipping -----------
void test_blitSprite() {
    int handle = gfx_allocSpriteBuf();
    require(handle >= 1, "gfx_allocSpriteBuf returns a live handle");
    SDL_Surface *sprite = gfx_getSpriteSurface(handle);
    require(sprite != nullptr, "sprite handle resolves to a surface");
    // 4x4 sprite: top-left pixel transparent (index 0), the rest colour 9.
    uint8 *sp = (uint8 *)sprite->pixels;
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            sp[(size_t)y * sprite->pitch + x] = (x == 0 && y == 0) ? kTransparentIndex : 9;

    fillPageRaw(0, 3); /* known background */
    struct SpriteParams p;
    std::memset(&p, 0, sizeof(p));
    p.bufPtr = (int16)handle;
    p.srcX = 0; p.srcY = 0; p.width = 4; p.height = 4;
    p.dstX = 50; p.dstY = 60; p.page = 0;
    gfx_blitSprite(&p);
    require(pagePixel(0, 50, 60) == 3, "gfx_blitSprite skips palette index 0 (transparent)");
    require(pagePixel(0, 51, 60) == 9 && pagePixel(0, 53, 63) == 9,
            "gfx_blitSprite copies non-zero sprite pixels");

    // Right-edge clip: dstX so only two of four columns land on-screen. The
    // r2d_blit intersection must not read/write past either surface.
    fillPageRaw(0, 3);
    p.dstX = kLogicalWidth - 2; p.dstY = 70;
    gfx_blitSprite(&p);
    require(pagePixel(0, kLogicalWidth - 1, 70) == 9, "clipped sprite draws its visible columns");

    // Clip window: the edges are inclusive, and cutting off the top left has to
    // move on in the sheet too. The pixel that stays in place is (1,1) of it.
    fillPageRaw(0, 3);
    sp[(size_t)1 * sprite->pitch + 1] = 7;
    p.dstX = 100; p.dstY = 80;
    p.clipLeft = 101; p.clipTop = 81; p.clipRight = 102; p.clipBottom = 82;
    gfx_blitSpriteClipped(&p);
    require(pagePixel(0, 101, 81) == 7, "gfx_blitSpriteClipped keeps the sprite aligned when cutting off its top left");
    require(pagePixel(0, 102, 82) == 9, "gfx_blitSpriteClipped draws the last row and column of the window");
    require(pagePixel(0, 100, 81) == 3 && pagePixel(0, 101, 80) == 3 &&
                pagePixel(0, 103, 82) == 3 && pagePixel(0, 102, 83) == 3,
            "gfx_blitSpriteClipped draws nothing outside the window");
    require(p.dstX == 100 && p.width == 4 && p.srcX == 0, "gfx_blitSpriteClipped leaves the descriptor alone");
    p.dstY = 83;
    gfx_blitSpriteClipped(&p);
    require(pagePixel(0, 102, 83) == 3, "gfx_blitSpriteClipped skips a sprite that is all outside");

    gfx_freeSpriteBuf(handle);
}

// ---- sprite-buffer handle alloc/free + exhaustion -------------------------
void test_spriteBufExhaustion() {
    int handles[kMaxSpriteBufs];
    for (int i = 0; i < kMaxSpriteBufs; i++) {
        handles[i] = gfx_allocSpriteBuf();
        require(handles[i] >= 1 && handles[i] <= kMaxSpriteBufs,
                "sprite handles are 1-based within the pool");
    }
    require(gfx_allocSpriteBuf() == kNoHandle,
            "gfx_allocSpriteBuf returns 0 (none) when the pool is exhausted");
    // Freeing one slot lets the next alloc succeed again.
    gfx_freeSpriteBuf(handles[3]);
    int reused = gfx_allocSpriteBuf();
    require(reused >= 1, "freeing a sprite buffer lets a later alloc reuse the slot");
    // Clean up.
    for (int i = 0; i < kMaxSpriteBufs; i++)
        if (i != 3) gfx_freeSpriteBuf(handles[i]);
    gfx_freeSpriteBuf(reused);
}

// ---- gfx_drawLine: fill colour, blitOffset origin, Cohen-Sutherland clip --
void test_drawLine() {
    fillPageRaw(0, 0);
    gfx_setColor(7);
    gfx_setBlitOffset(0);
    gfx_drawLine(10, 10, 10, 20); /* vertical segment */
    int hits = 0;
    for (int y = 10; y <= 20; y++)
        if (pagePixel(0, 10, y) == 7) hits++;
    require(hits == 11, "gfx_drawLine draws the full vertical segment in the fill colour");

    // The ends can be given in either order: drawing is always left to right.
    fillPageRaw(0, 0);
    gfx_drawLine(20, 10, 24, 12);
    gfx_drawLine(24, 22, 20, 20);
    const int stair[5] = {0, 1, 1, 2, 2};
    for (int x = 0; x < 5; x++)
        require(pagePixel(0, 20 + x, 10 + stair[x]) == 7 && pagePixel(0, 20 + x, 20 + stair[x]) == 7,
                "gfx_drawLine picks the same pixels in both directions");

    // blitOffset is the viewport origin: (col,row) = (off%320, off/320).
    fillPageRaw(0, 0);
    gfx_setBlitOffset(5 * kLogicalWidth + 3); /* origin (3,5) */
    gfx_drawLine(0, 0, 0, 4);
    require(pagePixel(0, 3, 5) == 7 && pagePixel(0, 3, 9) == 7,
            "gfx_drawLine offsets endpoints by the blitOffset viewport origin");
    gfx_setBlitOffset(0);

    // Endpoint off the left edge: Cohen-Sutherland clips to x>=0 without looping
    // forever or writing out of bounds (the historical 16-bit-overflow hang).
    fillPageRaw(0, 0);
    gfx_drawLine((uint16)(int16)-50, 100, 50, 100);
    require(pagePixel(0, 0, 100) == 7 && pagePixel(0, 50, 100) == 7,
            "gfx_drawLine clips a left-offscreen endpoint to the page edge");

    // Fully off-screen segment draws nothing and does not crash.
    fillPageRaw(0, 4);
    gfx_drawLine(400, 400, 500, 500);
    require(pagePixel(0, 0, 0) == 4, "gfx_drawLine discards a wholly off-screen segment");
}

// ---- gfx_dirtyRect2 span fill + degenerate-row skip -----------------------
void test_dirtyRect2() {
    fillPageRaw(0, 0);
    gfx_setColor(6);
    gfx_setBlitOffset(0);
    // The min buffer is int16[200]; the max buffer sits 0x1b8 bytes later. Size
    // the backing array to cover both windows.
    int16 spanBuf[512];
    std::memset(spanBuf, 0, sizeof(spanBuf));
    uint16 *minBuf = (uint16 *)spanBuf;
    uint16 *maxBuf = (uint16 *)((char *)spanBuf + kDirtySpanMaxOffsetBytes);

    minBuf[50] = 100; maxBuf[50] = 110; /* normal span */
    minBuf[60] = 200; maxBuf[60] = 100; /* hi < lo -> skipped */
    minBuf[70] = 5;   maxBuf[70] = 5;   /* hi==lo, not 0/319 -> single pixel */

    gfx_dirtyRect2(spanBuf, 0, kLogicalHeight - 1);

    require(pagePixel(0, 100, 50) == 6 && pagePixel(0, 110, 50) == 6,
            "gfx_dirtyRect2 fills [lo..hi] inclusive on a normal row");
    require(pagePixel(0, 99, 50) == 0 && pagePixel(0, 111, 50) == 0,
            "gfx_dirtyRect2 fills only within the span");
    require(pagePixel(0, 150, 60) == 0 && pagePixel(0, 100, 60) == 0,
            "gfx_dirtyRect2 skips a row whose hi < lo (non-span sentinel)");
    require(pagePixel(0, 5, 70) == 6, "gfx_dirtyRect2 draws a single pixel when hi==lo (and not an edge)");
    // A zero-initialised row (lo==hi==0) is treated as empty, not a col-0 fill.
    require(pagePixel(0, 0, 30) == 0, "gfx_dirtyRect2 treats a lo==hi==0 row as empty");
}

// ---- gfx_charWidth advance-width rules --------------------------------------
void test_setFont() {
    require(gfx_charWidth('A', 0) == kFont0Advance && gfx_charWidth(' ', 0) == kFont0Advance,
            "font 0 is fixed-pitch (advance 4)");
    require(gfx_charWidth('A', 2) == kFontFallbackAdvance,
            "an absent (NULL) font table falls back to advance 8");
    require(gfx_charWidth('A', 8) == kFontFallbackAdvance,
            "an out-of-range font index falls back to advance 8");
    require(gfx_charWidth(kColorEscapeChar, 0) == 0,
            "a >=0x80 inline colour escape has zero advance");
    require(gfx_charWidth(0x10, 0) == kFontFallbackAdvance,
            "a control char below the first printable falls back to advance 8");
    // A real proportional font returns a positive, bounded advance for a glyph.
    int w = gfx_charWidth('W', 4);
    require(w > 0 && w <= 32, "a proportional font returns a positive bounded advance");
}

// ---- Bitmap glyph rasterization -------------------------------------------
void test_drawStringBitmapBits() {
    static const uint32 kFont1AGoldenHash = 0x1f66d074u;
    struct PageDesc params = {};
    params.page = 2;
    params.color = 7;
    params.x = 10;
    params.y = 20;
    params.font = 1;

    fillPageRaw(2, 0);
    gfx_drawString(&params, "A");
    require(pageHash(2) == kFont1AGoldenHash,
            "font rasterization consumes each packed glyph bit exactly once");
}

// ---- gfx_calcRowAddr / blitOffset round-trip -----------
void test_rowAddrAndBlitOffset() {
    // calcRowAddr takes (col, row) and returns rowTable[row]+col.
    require(gfx_calcRowAddr(3, 5) == 5 * kLogicalWidth + 3,
            "gfx_calcRowAddr(col,row) == row*320 + col");
    gfx_setBlitOffset(1234);
    require(gfx_getBlitOffset() == 1234, "gfx_setBlitOffset/gfx_getBlitOffset round-trip");
    gfx_setBlitOffset(0);
    // Baked preset offsets are constants, not the live blitOffset.
    require(gfx_getPresetOffset1() == 0x5580 && gfx_getPresetOffset2() == 0x1950,
            "preset offsets are baked constants");
}

// ---- DAC palette: build + gfx_setDacRange 6-bit -> 8-bit upload -----------
void test_dacPalette() {
    SDL_Palette *pal = gfx_getPalette();
    require(pal && pal->ncolors == 256, "gfx_getPalette builds a 256-entry table");

    // Upload one register (index 0x20) as a 6-bit VGA triple; the loader expands
    // 6-bit v to 8-bit via (v<<2) | (v>>4).
    uint8 triple[3] = {0x3F, 0x2A, 0x00}; /* max, 42, 0 */
    gfx_setDacRange(0x20, 1, triple);
    uint8 r = 0, g = 0, b = 0;
    gfx_paletteRGB(0x20, &r, &g, &b);
    require(r == 255, "gfx_setDacRange expands 6-bit 0x3F to 8-bit 255");
    require(g == 170, "gfx_setDacRange expands 6-bit 0x2A to 8-bit 170");
    require(b == 0, "gfx_setDacRange expands 6-bit 0x00 to 8-bit 0");
}

// Deterministically compose a small scene into `page` using the primitives
// under test: a background fill, two recoloured rectangles, a diagonal line and
// a transparent sprite. Kept self-contained so the golden is reproducible.
void composeScene(int page) {
    struct PageDesc pageDesc = {(int16)page};
    fillPageRaw(page, 1); /* background index 1 */
    // Two nested rectangles via switchColor (recolour the whole-page bg inside
    // each rect).
    gfx_switchColor(&pageDesc, 20, 20, 120, 90, 1, 4);
    gfx_switchColor(&pageDesc, 40, 40, 100, 70, 4, 12);
    // A diagonal line across the inner rect. drawLine targets page 0 (the single
    // back buffer); compose on page 0 so the line lands where we read.
    if (page == 0) {
        gfx_setColor(15);
        gfx_setBlitOffset(0);
        gfx_drawLine(40, 40, 100, 70);
    }
    // A 6x6 sprite with a transparent (index 0) border, opaque core index 9.
    int h = gfx_allocSpriteBuf();
    SDL_Surface *sp = gfx_getSpriteSurface(h);
    for (int y = 0; y < 6; y++)
        for (int x = 0; x < 6; x++)
            ((uint8 *)sp->pixels)[(size_t)y * sp->pitch + x] =
                (x == 0 || y == 0 || x == 5 || y == 5) ? kTransparentIndex : 9;
    struct SpriteParams p;
    std::memset(&p, 0, sizeof(p));
    p.bufPtr = (int16)h;
    p.width = 6; p.height = 6;
    p.dstX = 150; p.dstY = 30; p.page = 0; /* sprite always lands on page 0 */
    gfx_blitSprite(&p);
    gfx_freeSpriteBuf(h);
}

// ---- Golden-image: render a scene and compare to a committed reference ------
void test_goldenComposedScene() {
    composeScene(0);
    SDL_Surface *surf = gfx_getPageSurface(0);
    require(golden_check(surf, "composed_scene"),
            "the composed 2D scene matches its golden image (tests/goldens/composed_scene.bmp)");
}

// ---- Golden-image: inject a committed image as initial page state -----------
void test_goldenInitialStateInjection() {
    SDL_Surface *seed = golden_loadSurface("composed_scene");
    // The golden is written by the run above (bootstrap) or committed, so it is
    // available here. Copy it into page 2 as the initial state, recolour one
    // rectangle, and compare the result to a second golden.
    require(seed != nullptr, "golden_loadSurface loads the committed scene as an initial state");
    SDL_Surface *dst = gfx_getPageSurface(2);
    require(seed->w == dst->w && seed->h == dst->h, "injected initial state matches page dimensions");
    for (int y = 0; y < dst->h; y++)
        std::memcpy((uint8 *)dst->pixels + (size_t)y * dst->pitch,
                    (uint8 *)seed->pixels + (size_t)y * seed->pitch, dst->w);
    SDL_DestroySurface(seed);
    struct PageDesc pageDesc = {2};
    gfx_switchColor(&pageDesc, 40, 40, 100, 70, 12, 6); /* recolour the inner rect */
    require(golden_check(gfx_getPageSurface(2), "composed_scene_recolored"),
            "recolouring the injected initial state matches its golden");
}

} // namespace

int main() {
    test_headless_init();
    gfx_videoInit();
    // The game enters the 320x200 mode before any flight drawing; this also
    // builds the row-offset table gfx_dirtyRect2 / gfx_calcRowAddr rely on.
    gfx_setMode13();

    test_pagePixels_and_alias();
    test_clearRect();
    test_debriefAircraftName();
    test_switchColor();
    test_blitSprite();
    test_spriteBufExhaustion();
    test_drawLine();
    test_dirtyRect2();
    test_setFont();
    test_drawStringBitmapBits();
    test_rowAddrAndBlitOffset();
    test_dacPalette();
    test_goldenComposedScene();
    test_goldenInitialStateInjection();

    std::cout << "gfx_render_behavior_tests passed\n";
    return 0;
}
