#ifndef F15_SE2_GFX
#define F15_SE2_GFX

#include "inttype.h"
#include <dos.h>

#define INT_VID_MODESET 0
#define MODE_640_350 0x10

/* Logical resolutions presented through SDL. */
#define LOGICAL_WIDTH 320
#define LOGICAL_HEIGHT 200
#define HIRES_WIDTH 640
#define HIRES_HEIGHT 350

/* The SDL window and renderer are owned by the graphics layer (gfx_impl.c).
 * gfx_videoInit() creates them; gfx_videoShutdown() tears them down. */
void gfx_videoInit(void);
void gfx_videoShutdown(void);

/* Toggle borderless-desktop fullscreen (bound to Alt+Enter in the input pump). */
void gfx_toggleFullscreen(void);

/* Toggle the upper-left FPS counter overlay (bound to Alt+P in the input pump). */
void gfx_toggleFps(void);

/* Re-present the current visible frame. The input pump calls this on window
 * events (resize / fullscreen toggle / expose) so the image is redrawn even on
 * a static screen that is blocked in a key-wait and produces no game frame. */
void gfx_repaint(void);

/* Register a callback that fully reproduces the current frame for a screen whose
 * content is drawn as native/HD overlay each frame rather than baked into the page
 * (so gfx_repaint reproduces the overlay on expose/focus instead of dropping to the
 * page's legacy sprites). Pass NULL to restore the plain page re-present. */
void gfx_setRepaintHook(void (*hook)(void));

/* SDL text input (IME composition) is only needed for pilot-name entry in the
 * menus; the input pump disables it in flight so a desktop IME can't
 * intercept/delay editing keys it treats specially (Backspace above all). */
void gfx_setTextInputEnabled(bool enabled);

/* Title-screen hi-res. Asks SDL change resolution to 640x350 and returns whether that took. */
bool video_setHiRes(void);

/* Hi-res (640x350) title surface and its present. picBlit decodes the planar
 * Title640.pic into this surface; gfx_presentHiRes pushes it to the renderer. */
struct SDL_Surface *gfx_getHiResSurface(void);
void gfx_presentHiRes(void);

/* ---- Off-buffer save/restore images ----
 * A save-under is an owned r2d image: capture a page region into it, draw it back
 * later. These thin wrappers bridge page indices to the r2d image API so the game
 * code stays free of r2d/SDL surface details. Coordinates match gfx_copyRect's,
 * so a save-under maps 1:1 onto the same (x,y) in the image. */
struct R2DImage;
struct R2DImage *gfx_allocImage(int w, int h);  /* blank owned image; NULL on failure */
void gfx_freeImage(struct R2DImage *img);        /* release; safe on NULL */
/* Copy a w x h rect from page `srcPage` (srcX,srcY) into `img` at (dstX,dstY). */
void gfx_captureToImage(struct R2DImage *img, int srcPage, int srcX, int srcY,
                        int dstX, int dstY, int w, int h);
/* Copy a w x h rect from `img` (srcX,srcY) into page `dstPage` at (dstX,dstY). */
void gfx_restoreFromImage(struct R2DImage *img, int dstPage, int srcX, int srcY,
                          int dstX, int dstY, int w, int h);
/* Read one palette-index pixel from `img` at (x,y); -1 if img is NULL or (x,y) is
 * out of bounds. Lets game code sample a cached surface without touching SDL. */
int gfx_readImagePixel(struct R2DImage *img, int x, int y);
/* Opaque copy of a w x h rect from sprite buffer `handle` (srcX,srcY) into page
 * `dstPage` at (dstX,dstY). For asset sheets drawn opaquely (e.g. the debrief
 * popup icons), as distinct from gfx_blitSprite's transparent (skip-index-0) blit. */
void gfx_drawSpriteOpaque(int handle, int srcX, int srcY, int dstPage,
                          int dstX, int dstY, int w, int h);
/* The R2DImage behind sprite-buffer `handle` (1-based; 0 = none), or NULL. Lets
 * game code submit a sheet sprite through the renderer's float image path. */
struct R2DImage *gfx_spriteBufImage(int handle);

/* ---- public draw API ---- */
int gfx_allocSpriteBuf(void);                                                 /* alloc a sprite-sheet surface, returns a handle */
void gfx_freeSpriteBuf(int handle);                                           /* release a sprite-sheet surface handle */
void FAR CDECL gfx_fillDirty(int16 *params, const char *string);              /* clipped glyph variant (vertical window) */
void FAR CDECL gfx_blitTransparent(int16 *params, const char *string);        /* clipped glyph variant (horizontal window) */
void FAR CDECL gfx_blitVariant(int16 *params, const char *string);            /* clipped glyph variant (horizontal window) */
void FAR CDECL gfx_copyBlock(int16 *params, const char *string);              /* glyph blit core (no clip) */
void FAR CDECL gfx_drawString(int16 *pageNum, const char *string);            /* draw clipped string */
void FAR CDECL gfx_drawStringUnclipped(int16 *params, const char *string);    /* draw string (both clip windows) */
/* Clipped glyph engine. The slot index picks the clip mode. */
void FAR CDECL gfx_drawGlyphStr(int16 *desc, const char *str, int slot);
/* Rotated, sub-grid HUD label for the GL native-res overlay (no-op on software).
 * (ax,ay) float anchor = string top-left in absolute 320-space; (exX,exY)/(eyX,eyY)
 * are the per-column / per-row 320-space basis vectors (rotation + aspect); scissored
 * to the half-open clip rect. Used for the rotating pitch-ladder climb/dive labels. */
void FAR gfx_drawGlyphStrRot(const char *string, int fontIdx, int color,
                             float ax, float ay, float exX, float exY,
                             float eyX, float eyY,
                             int cx0, int cy0, int cx1, int cy1);
/* Writable pixels + stride of a page (its surface is the single back buffer), for
 * the egame HUD primitives that fill the page directly (eghudr fillSpanRect). */
uint8 *gfx_pagePixels(int page, int *pitchOut);
int FAR CDECL gfx_blitSprite(struct SpriteParams *spritePtr);                                                                     /* sprite blit */
void FAR CDECL gfx_setBlitOffset2();                                                                                              /* setBlitOffset */
void FAR CDECL gfx_setBlitOffset(int offset);
int FAR CDECL gfx_getPresetOffset1();                                                                                             /* returns baked constant 0x5580 */
int FAR CDECL gfx_getPresetOffset2();                                                                                             /* returns baked constant 0x1950 */
int FAR CDECL gfx_getBlitOffset();                                                                                                /* returns live blitOffset */
void FAR CDECL gfx_drawLine(uint16 x1, uint16 y1, uint16 x2, uint16 y2);                                                          /* drawLine (Bresenham) */
void FAR CDECL gfx_setColor(int color);                                                                                           /* set fill/draw color */
void FAR CDECL gfx_nop22();                                                                                                       /* bare RETF no-op (does NOT reset blitOffset) */
void FAR CDECL gfx_nop23();                                                                                                       /* bare RETF no-op */
void FAR CDECL gfx_dirtyRect(int16 *spanBuf, int yMin, int yMax);                                                                 /* dirtyRect (reg-called: BX=spanBuf AX=yMin CX=yMax) */
void FAR CDECL gfx_dirtyRect2(const int16 *spanMinBuf, uint16 yMin, uint16 yMax);                                                 /* fill dirty spans */
void FAR CDECL gfx_switchColor(int16 *pageDesc, int x1, int y1, int x2, int y2, int oldColor, int newColor);                      /* replace color in rect */
void FAR CDECL gfx_copyRect(int srcPage, uint16 srcX, uint16 srcY, int dstPage, uint16 dstX, uint16 dstY, int width, int height); /* copyRect between pages */
void FAR CDECL gfx_dacAnimate();                                                                                                  /* DAC palette animation */
void FAR CDECL gfx_dacCycle();                                                                                                    /* DAC fire/colour-cycle animation */
int FAR CDECL gfx_setFont(uint16 ch, uint16 fontIdx);                                                                             /* setup font metrics */
int FAR CDECL gfx_getRowOffset(int y);                                                                                            /* returns y*320 */
void FAR CDECL gfx_setMode13(void);          /* switch to 320x200 (lo-res) */
void FAR CDECL gfx_setFadeSteps(int steps);
int FAR CDECL gfx_calcRowAddr(int y, int x);
int FAR CDECL gfx_getModecode();                                              /* returns 3 (MCGA) */
void FAR CDECL gfx_setOvlVal1(int val);                                       /* overlay scratch, never read back */
void FAR CDECL gfx_setOvlVal2(int val);                                       /* overlay scratch, never read back */
void FAR CDECL gfx_setDac(uint16 palIdx);                                     /* set VGA DAC palette */
void gfx_setDacRange(uint16 startReg, uint16 count, const uint8 *vgaTriples); /* native INT 10h AX=1012h: load DAC register block */
void FAR CDECL gfx_waitRetrace();                                             /* wait for vblank */
void FAR CDECL gfx_flipPage();                                                /* vblank + flip to VGA */
void FAR CDECL gfx_blitSpriteClipped(int16 *ptr);                             /* sprite variant */
void FAR CDECL gfx_blitSpriteOpaque(int16 *ptr);                              /* sprite blit (=0x11) */
int FAR CDECL gfx_getModeFlag();
void FAR CDECL gfx_setDacAnimCount(uint16 count);
void FAR CDECL gfx_commitPage();

#endif /* F15_SE2_GFX */
