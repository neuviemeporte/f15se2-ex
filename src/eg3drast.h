#ifndef F15_SE2_EG3DRAST
#define F15_SE2_EG3DRAST
/*
 * eg3drast.c — portable C reimplementation of the original assembly 2D rasterizer and
 * model-display-list decoder. This is the
 * 2D-emission backend of the 3D pipeline: model-stream decode, Cohen-Sutherland
 * edge clip, per-scanline span fill, filled-polygon outline, and the sorted
 * object dispatch. All screen output goes through the gfx_* functions.
 */
#include "inttype.h"

/* Per-scanline span buffers used by the rasterizer. gfx_dirtyRect gets a pointer
 * to minX and expects maxX right after it. */
struct SpanBuffers {
    int16 minX[220]; /* per-scanline left edge  (reset to 0xFFFF) */
    int16 maxX[220]; /* per-scanline right edge (reset to 0) */
};
extern struct SpanBuffers spanBuf;

#endif /* F15_SE2_EG3DRAST */
