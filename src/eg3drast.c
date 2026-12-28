/*
 * eg3drast.c — the 3D renderer of the software backend: a C reimplementation of
 * the original assembly rasterizer + model display-list decoder. See eg3drast.h.
 *
 *   scene     drawOrQueueObject culls each object and queues it by depth;
 *             renderSortedListFar draws the queue, farthest first
 *   object    face visibility, vertex transform, edge projection, display list
 *   polygon   edges are walked into per-row spans, which gfx_dirtyRect fills
 *   clipping  model edges by bisection, everything else by clipToWindow
 *   horizon   the flat horizon of the lower detail levels
 *
 * Everything has to stay inside the window, 0, 0 to clipMaxX, clipMaxY: the
 * cockpit around it isn't drawn again every frame, so damage to it stays. The
 * line drawing only clips to the whole page.
 */
#include "egtypes.h"
#include "egcode.h"
#include "egdata.h"
#include "eg3drast.h"
#include "eg3dvp.h"
#include "struct.h"
#include "gfx_impl.h"
#include "gfx.h"
#include "r2d.h"
#include "inttype.h"
#include <string.h>

/* Packed model display-list byte fields. Keep these hexadecimal because they
 * are masks and tags in the original stream, not numeric quantities. */
enum ModelDisplayListConstant {
    MODEL_STORE_TRANSFORM_MASK = 0x60,
    MODEL_TRANSFORM_SLOT_MASK = 0x03
};

/* Set while rendering an aircraft ground shadow (projectSceneShadow): the object's
 * faces/edges fill flat black instead of their model colour. Captured per object
 * into the depth-sorted record so deferred draws recover it. This is the software
 * backend's shadow baseline — correct silhouette, level, no ground projection (the
 * GPU backend does the flattened translucent version). */
#define SHADOW_COLOR_INDEX 0 /* COLOR_BLACK */
static int g_shadowDraw = 0;

/* ---- this TU's own scratch ---- */
struct SpanBuffers spanBuf;
static uint8 rleWorkBuf[0x100]; /* +1 the order to draw the planes in, +0x42 which of them are visible */

/* A model starts with the planes of its faces. Everything after that is tagged
 * with the planes it belongs to, one bit each, and is only processed when one of
 * those faces the viewer: visiblePlanesLo/Hi hold the planes that do. */
static const uint16 planeBit[16] = {
    0x0001, 0x0002, 0x0004, 0x0008, 0x0010, 0x0020, 0x0040, 0x0080,
    0x0100, 0x0200, 0x0400, 0x0800, 0x1000, 0x2000, 0x4000, 0x8000};

#define NEAR_CUT_VTX 120 /* spare vertex for the point where an edge is cut */

#define EDGE_HIDDEN 0x80   /* no part is inside the window */
#define EDGE_NEAR_CUT 0x40 /* one end is behind the viewer */
#define EDGE_SIDE1 0x20    /* the first end was clipped to another row */
#define EDGE_SIDE2 0x10    /* the second end was */

/* A projected and clipped edge of the current model, laid over scratchBuf (stride 0x1a). */
struct EdgeRec {
    int16 x1, x1h, y1, y1h; /* +00 P1 (32-bit lo/hi pre-clip, 16-bit post-clip) */
    int16 x2, x2h, y2, y2h; /* +08 P2 */
    int16 cv[4];            /* +10 near-clip replacement coords */
    uint8 flags;            /* +18 EDGE_* */
    uint8 pad;              /* +19 */
};
/* scratchBuf holds 160 edge records. An index past the end goes to a trash
 * record, so a bad model can't corrupt the data behind the buffer. */
#define EREC_COUNT (0x1040 / 0x1a)
static struct EdgeRec g_erecTrash;

static struct EdgeRec *erec(int i) {
    if ((unsigned)i >= (unsigned)EREC_COUNT)
        return &g_erecTrash;
    return (struct EdgeRec *)(scratchBuf + i * 0x1a);
}
#define EREC(i) erec(i)

/* The line that closes a face with two edges that were cut at the near plane. */
static struct EdgeRec g_clipVtx;

/* ===================================================================== */
/* 32/16 divides.                                                        */
/* Saturate to +/-0x7f00 on overflow, like the original's overflow handler. */
/* ===================================================================== */
static unsigned udiv32by16(unsigned long num, unsigned den) {
    uint32 q;
    if (den == 0) return 0x7f00;
    q = (uint32)num / (uint32)den;
    return q > 0x7fff ? 0x7f00 : (unsigned)q;
}

/* Full-precision unsigned 32/16 divide: returns the complete 32-bit quotient,
 * NO saturation. projectVertexToScreen needs this — the original perspective
 * divide stores the full quotient into 32-bit fields (the
 * downstream Cohen-Sutherland clip works in 32-bit), so a near-plane vertex
 * projects to a large off-screen coord rather than a clamped ±0x7f00. */
static unsigned long udiv32by16_full(unsigned long num, unsigned den) {
    if (den == 0) return 0xffffffffUL;
    return (unsigned long)((uint32)num / (uint32)den);
}

/* Signed full-precision 32/16 divide (no saturation). */
static long sdivFull(long num, int den) {
    int neg = 0;
    unsigned long n;
    int d = den;
    unsigned long q;
    n = (num < 0) ? (neg ^= 1, (unsigned long)(-num)) : (unsigned long)num;
    if (d < 0) {
        neg ^= 1;
        d = -d;
    }
    q = udiv32by16_full(n, (unsigned)d);
    return neg ? -(long)q : (long)q;
}

static int sdiv32by16(long num, int den) {
    int neg = 0;
    long n = num;
    int d = den;
    unsigned q;
    if (n < 0) {
        neg ^= 1;
        n = -n;
    }
    if (d < 0) {
        neg ^= 1;
        d = -d;
    }
    q = udiv32by16((unsigned long)n, (unsigned)d);
    return neg ? -(int)q : (int)q;
}

/* Combine a lo/hi int16 pair into a signed 32-bit value. */
#define JOIN32(lo, hi) (((long)(int16)(hi) << 16) | (unsigned)(uint16)(lo))
/* High word of a 32-bit value. */
#define HI16(v) ((int16)((v) >> 16))
/* Bit 15 of the 32-bit value's low word. Added to HI16(p<<1) this rounds like
 * fixedMulQ15Round. */
#define LOCARRY(v) ((((uint16)(v)) & 0x8000u) ? 1 : 0)

/* Keep the original signed 16-bit inputs, but use the CPU's multiplication
 * instruction instead of building the result one bit at a time. */
static long imul16(int a, int b) {
    return (long)(int16)a * (long)(int16)b;
}

/* arithmetic right shift of a long by n */
static long lshr_s(long v, int n) { return v >> n; }

/* ===================================================================== */
/* lookupSine/lookupCosine — identical to eg3dmath.c's sine() and        */
/* cosine() (sineTable + linear interpolation).                         */
/* ===================================================================== */
static int16 sineOf(int angle) {
    unsigned a = (unsigned)angle;
    int idx = (int)((a >> 8) & 0xff);
    int frac = (int)(a & 0xff);
    int v0 = sineTable[idx];
    int v1 = sineTable[idx + 1];
    long step = imul16(v1 - v0, frac);
    return (int16)(v0 + (int)lshr_s(step + 0x80, 8));
}
static int16 cosineOf(int angle) { return sineOf(angle + 0x4000); }

/* a * b */
static int16 mulQ15(int a, int b) {
    long p = imul16(a, b);
    p <<= 1;
    return HI16(p);
}

/* High word of a doubled Q15 product sum, limited to +-1.0. Diverges from the
 * original, where a rotation-matrix entry that rounded just past 1.0 wrapped to
 * the opposite sign and flipped that axis. */
static int16 q15Saturate(long sum) {
    long v = sum >> 15;
    if (v > 0x7fff) return 0x7fff;
    if (v < -0x7fff) return -0x7fff;
    return (int16)v;
}

/* a * b + c * d, or a * b - c * d with sub set */
static int16 q15sum(int a, int b, int c, int d, int sub) {
    long t = imul16(a, b);
    long u = imul16(c, d);
    return q15Saturate(sub ? (t - u) : (t + u));
}

/* ===================================================================== */
/* buildRotationMatrix: lookup sin/cos of the three Euler */
/* angles into the sphere terms (also consumed by the horizon renderer)   */
/* and compose the 3x3 view rotation matrix at *matrix. Each entry is the */
/* high word of a doubled Q15 product or product-sum.                     */
/* ===================================================================== */
static void buildRotationMatrix(int16 *matrix, int yaw, int pitch, int roll) {
    int pitchSinRoll, pitchCosRoll;

    rotSinYaw = sineOf(yaw);
    rotCosYaw = cosineOf(yaw);
    rotSinPitch = sineOf(pitch);
    rotCosPitch = cosineOf(pitch);
    rotSinRoll = sineOf(roll);
    rotCosRoll = cosineOf(roll);
    pitchSinRoll = mulQ15(rotSinPitch, rotSinRoll);
    pitchCosRoll = mulQ15(rotSinPitch, rotCosRoll);

    matrix[0] = q15sum(pitchSinRoll, rotSinYaw, rotCosYaw, rotCosRoll, 0);
    matrix[1] = q15sum(pitchCosRoll, rotSinYaw, rotCosYaw, rotSinRoll, 1);
    matrix[2] = mulQ15(rotSinYaw, rotCosPitch);
    matrix[3] = mulQ15(rotSinRoll, rotCosPitch);
    matrix[4] = mulQ15(rotCosRoll, rotCosPitch);
    matrix[5] = (int16)(-rotSinPitch);
    matrix[6] = q15sum(pitchSinRoll, rotCosYaw, rotSinYaw, rotCosRoll, 1);
    matrix[7] = q15sum(pitchCosRoll, rotCosYaw, rotSinYaw, rotSinRoll, 0);
    matrix[8] = mulQ15(rotCosYaw, rotCosPitch);
}

int far buildRotationMatrixFar(int16 *matrix, int yaw, int pitch, int roll) {
    buildRotationMatrix(matrix, yaw, pitch, roll);
    return 0;
}

/* ===================================================================== */
/* Models have alternatives by distance: skip to the one to use.          */
/* ===================================================================== */
static void selectLod(unsigned char far **pp) {
    unsigned char far *p = *pp;
    int al;
    while ((al = p[0]) & 0x80) {
        int lod = al & 7;
        int distance = (int)(objDistance >> extraScaleShift);
        if (distance <= lodDistances[lod]) {
            p += 3;
        } else {
            p += rdI16(p + 1);
        }
    }
    *pp = p;
}

/* advance modelStreamPtr to the LOD-selected display list. */
int far advanceModelPointerLod(void) {
    unsigned char far *p = (unsigned char far *)modelStreamPtr;
    selectLod(&p);
    modelStreamPtr = (char far *)p;
    return 0;
}

/* ===================================================================== */
/* testVisibilityMask: read a plane mask and test it. Models with over 16  */
/* planes have 32-bit masks. Returns 0 => not visible.                    */
/* ===================================================================== */
static int testVisibilityMask(unsigned char far **pp) {
    unsigned char far *p = *pp;
    int lo = rdI16(p);
    int r;
    p += 2;
    if (modelWidePlaneMasks == 0) {
        r = lo & visiblePlanesLo;
    } else {
        int hi = rdI16(p);
        p += 2;
        r = (lo & visiblePlanesLo) | (hi & visiblePlanesHi);
    }
    *pp = p;
    return r;
}

/* Per-vertex projection scratch. The depth is in vproj.in[], its high word .div
 * is the perspective divisor. The accessors take a byte offset (a vertex index * 4),
 * so >> 2 recovers the element index. */
static int32 vtxCamX[121];    /* camera-space X numerator per vertex */
static int32 vtxCamY[121];    /* camera-space Y numerator per vertex */
static int32 g_vtxXform[0x400]; /* shared-vertex transform cache */
#define DW(off) g_vtxXform[(off) >> 2]
#define VCAMX(bx) vtxCamX[(bx) >> 2]
#define VCAMY(bx) vtxCamY[(bx) >> 2]

/* The per-vertex 32-bit camera depth is stored in the vproj.in[] pair: .div is
 * its high word (the perspective divisor), .num its low word. Compose/decompose
 * explicitly rather than aliasing the slot through a union. */
static int32 getVtxDepth(int vtx) {
    return (int32)JOIN32(vtxScratch.vproj.in[vtx].num, vtxScratch.vproj.in[vtx].div);
}
static void setVtxDepth(int vtx, int32 depth) {
    vtxScratch.vproj.in[vtx].num = (int16)depth;
    vtxScratch.vproj.in[vtx].div = (int16)(depth >> 16);
}

/* ===================================================================== */
/* projectVertexToScreen: perspective divide of the                      */
/* per-vertex camera-space coords (vtxCamX/vtxCamY) by the depth      */
/* (vproj.in[].div) into vproj.x and vproj.y.                            */
/* Flight-path only (the tac map writes vproj directly and never calls it).*/
/* ===================================================================== */
static void projectVertexToScreen(int vtx) {
    long camX, camY;
    int depth = vtxScratch.vproj.in[vtx].div;
    if (halfScaleRender) depth <<= 1;
    if (extraScaleShift) depth = (int)(depth >> extraScaleShift);
    if (depth <= 0) {
        vtxScratch.vproj.x.v[vtx] = (int32)(0x8000L | (0x8000L << 16));
        vtxScratch.vproj.y.v[vtx] = (int32)(0x8000L | (0x8000L << 16));
        return;
    }
    camX = vtxCamX[vtx];
    vtxScratch.vproj.x.v[vtx] = (int32)(sdivFull(lshr_s(camX, 8), depth) + viewCenterX);
    /* pixels are not square: 3/4, and Y goes down */
    camY = vtxCamY[vtx];
    {
        long n = lshr_s(camY, 8);
        long scaled = lshr_s(n, 2) - n; /* = -(n*3/4) */
        vtxScratch.vproj.y.v[vtx] = (int32)(sdivFull(scaled, depth) + viewCenterY);
    }
}

/* ===================================================================== */
/* cutAtNearPlane: intersect an edge with the near                    */
/* plane (front vertex depth>=1, behind vertex depth<1) and write the    */
/* clipped P1 + cv into the edge record. Flight-path only.               */
/* ===================================================================== */
static void cutAtNearPlane(struct EdgeRec *rec, int behind, int front) {
    int fraction;
    long t;
    long fc, bc, delta, prod;
    /* t = ((frontDiv-1)<<16 | frontNum) / (frontDiv - behindDiv), then >>1 */
    {
        unsigned div = (unsigned)(vtxScratch.vproj.in[front].div - vtxScratch.vproj.in[behind].div);
        unsigned long num = ((unsigned long)(vtxScratch.vproj.in[front].div - 1) << 16) | (uint16)vtxScratch.vproj.in[front].num;
        /* How far along the edge the cut is: 0 at the front vertex, 0x7fff at the
         * other. The quotient can be up to 0xffff, so this needs the uncapped
         * divide: udiv32by16 would limit it to 0x7f00 and move the cut. */
        fraction = (int)(udiv32by16_full(num, div) >> 1);
    }
    /* The cut, at a depth of 1, is left in NEAR_CUT_VTX. */
    fc = vtxCamX[front];
    bc = vtxCamX[behind];
    delta = fc - bc;
    prod = imul16(HI16(delta) + LOCARRY(delta), fraction) << 1;
    t = fc - prod;
    vtxCamX[NEAR_CUT_VTX] = (int32)t;
    fc = vtxCamY[front];
    bc = vtxCamY[behind];
    delta = fc - bc;
    prod = imul16(HI16(delta) + LOCARRY(delta), fraction) << 1;
    t = fc - prod;
    vtxCamY[NEAR_CUT_VTX] = (int32)t;
    vtxScratch.vproj.in[NEAR_CUT_VTX].num = 0;
    vtxScratch.vproj.in[NEAR_CUT_VTX].div = 1;
    projectVertexToScreen(NEAR_CUT_VTX);
    rec->x1 = (int16)vtxScratch.vproj.x.v[NEAR_CUT_VTX];
    rec->x1h = HI16(vtxScratch.vproj.x.v[NEAR_CUT_VTX]);
    rec->cv[0] = rec->x1;
    rec->cv[1] = rec->x1h;
    rec->y1 = (int16)vtxScratch.vproj.y.v[NEAR_CUT_VTX];
    rec->y1h = HI16(vtxScratch.vproj.y.v[NEAR_CUT_VTX]);
    rec->cv[2] = rec->y1;
    rec->cv[3] = rec->y1h;
    rec->flags |= EDGE_NEAR_CUT;
}

/* ===================================================================== */
/* Cohen-Sutherland edge clip to [0,clipMaxX] x [0,clipMaxY], 32-bit fixed */
/* coords with recursive midpoint subdivision.                             */
/* The working endpoint is carried as (wx,wy) longs; the partner endpoint  */
/* and midpoint targets live in the clip* globals.                         */
/* ===================================================================== */

#define OUT_RIGHT 1
#define OUT_BOTTOM 2
#define OUT_TOP 4
#define OUT_LEFT 8

/* outcode of (wx,wy) relative to the clip rect. */
static int clipComputeOutcode(long wx, long wy) {
    int al = OUT_LEFT | OUT_TOP;
    if (!(wx < 0)) {
        al ^= OUT_LEFT | OUT_RIGHT;
        if (!(wx > clipMaxX)) al ^= OUT_RIGHT;
    }
    if (!(wy < 0)) {
        al ^= OUT_TOP | OUT_BOTTOM;
        if (!(wy > clipMaxY)) al ^= OUT_BOTTOM;
    }
    return al & 0xff;
}

/* computeClipOutcode (16-bit variant used in subdivide). */
static int computeClipOutcode(int bx, int si) {
    int al = OUT_LEFT | OUT_TOP;
    if (!(bx < 0)) {
        al ^= OUT_LEFT | OUT_RIGHT;
        if (!(bx > clipMaxX)) al ^= OUT_RIGHT;
    }
    if (!(si < 0)) {
        al ^= OUT_TOP | OUT_BOTTOM;
        if (!(si > clipMaxY)) al ^= OUT_BOTTOM;
    }
    return al & 0xff;
}

/* clipPointInside: is the 32-bit point a usable boundary point?
 * x = (xhi:xlo), y = (yhi:ylo). */
static int clipPointInside(int xlo, int xhi, int ylo, int yhi) {
    if (xhi == 0 && (xlo == 0 || xlo == clipMaxX)) {
        if (yhi != 0) return 0;
        if ((uint16)ylo > (uint16)clipMaxY) return 0;
        return 1;
    }
    if (yhi == 0 && (ylo == 0 || ylo == clipMaxY)) {
        if (xhi != 0) return 0;
        if ((uint16)xlo > (uint16)clipMaxX) return 0;
        return 1;
    }
    return 0;
}

/* pointOnClipEdge (16-bit). */
static int pointOnClipEdge(int bx, int si) {
    if (bx == 0 || bx == clipMaxX) {
        if (si < 0 || si > clipMaxY) return 0;
        return 1;
    }
    if (si == 0 || si == clipMaxY) {
        if (bx < 0 || bx > clipMaxX) return 0;
        return 1;
    }
    return 0;
}

/* clampToClipEdge: clamp (wx,wy) to the boundary selected                   */
/* by outcode `al`; returns clamped X, *outY = clamped Y; ORs clipNeedsSubdiv*/
/* when the source coords are large (need recursive subdivision).            */
static int clampToClipEdge(int al, long wx, long wy, int *outY) {
    int needsSub = 1;
    /* The high words tell if the coordinate fits in the +/-1 range a direct
     * clamp can handle. */
    int xhi = HI16(wx), xlo = (int)wx;
    int yhi = HI16(wy), ylo = (int)wy;
    if ((unsigned)(xhi + 1) <= 1) {
        int t = (xhi >> 1) ^ xlo;
        if ((t & 0xc000) == 0) {
            if ((unsigned)(yhi + 1) <= 1) {
                int u = (yhi >> 1) ^ ylo;
                if ((u & 0xc000) == 0) needsSub = 0;
            }
        }
    }
    clipNeedsSubdiv |= (uint8)needsSub;
    {
        int bp = ylo;
        if (al & OUT_TOP) bp = 0;
        if (al & OUT_BOTTOM) bp = clipMaxY;
        *outY = bp;
    }
    if (al & OUT_LEFT) return 0;
    if (al & OUT_RIGHT) return clipMaxX;
    return xlo;
}

/* forward decls for the mutually-recursive subdivide helpers */
static int clipMidpointSubdivide(int *bx, int *cx, int *si, int *dx);
static int clipLineMidpoint(int *bx, int *cx, int *si, int *dx);

/* clipMidpointSubdivide: walk from (bx,si) toward the saved */
/* midpoint target, halving, until a usable interior point is found.         */
/* Returns the final point via bxp/cxp/sip/dxp, and what clipPointInside said. */
static int clipMidpointSubdivide(int *bxp, int *cxp, int *sip, int *dxp) {
    int bx = *bxp, cx = *cxp, si = *sip, dx = *dxp;
    int bp;
    int al;
    if (clipNeedsSubdiv == 0) {
        /* bisection toward midpoint using pointOnClipEdge */
        int mcx = clipMidxLo, mdx = clipMidyLo;
        int di, esv;
        bp = 16;
        for (;;) {
            di = bx;
            esv = si;
            for (;;) {
                bx = (bx + mcx) >> 1;
                si = (si + mdx) >> 1;
                if (pointOnClipEdge(bx, si)) {
                    *bxp = bx;
                    *cxp = cx;
                    *sip = si;
                    *dxp = dx;
                    return 0;
                }
                if (--bp == 0) {
                    *bxp = mcx;
                    *sip = mdx;
                    *cxp = cx;
                    *dxp = dx;
                    return 0;
                }
                al = computeClipOutcode(bx, si);
                if (al != 0) break; /* avg outside: re-save & continue */
                mcx = bx;
                mdx = si;
                bx = di;
                si = esv; /* avg inside: target=avg, restore */
            }
        }
    }
    bp = 32;
    for (;;) {
        clipSavedxLo = (int16)bx;
        clipSavedxHi = (int16)cx;
        clipSavedyLo = (int16)si;
        clipSavedyHi = (int16)dx;
        for (;;) {
            long nx = JOIN32(bx, cx) + JOIN32(clipMidxLo, clipMidxHi);
            long ny = JOIN32(si, dx) + JOIN32(clipMidyLo, clipMidyHi);
            nx >>= 1;
            ny >>= 1;
            bx = (int)nx;
            cx = HI16(nx);
            si = (int)ny;
            dx = HI16(ny);
            al = clipPointInside(bx, cx, si, dx);
            if (al) {
                *bxp = bx;
                *cxp = cx;
                *sip = si;
                *dxp = dx;
                return al;
            }
            if (--bp == 0) {
                *bxp = clipMidxLo;
                *cxp = clipMidxHi;
                *sip = clipMidyLo;
                *dxp = clipMidyHi;
                return 0;
            }
            al = clipComputeOutcode(JOIN32(bx, cx), JOIN32(si, dx));
            if (al != 0) break; /* re-save and continue */
            clipMidxLo = (int16)bx;
            clipMidxHi = (int16)cx;
            clipMidyLo = (int16)si;
            clipMidyHi = (int16)dx;
            bx = clipSavedxLo;
            cx = clipSavedxHi;
            si = clipSavedyLo;
            dx = clipSavedyHi;
        }
    }
}

/* clipLineMidpoint: like the above but bisects against both */
/* endpoints' outcodes (clipOutcode1/2). Returns AL (0 => settled inside). */
static int clipLineMidpoint(int *bxp, int *cxp, int *sip, int *dxp) {
    int bx = *bxp, cx = *cxp, si = *sip, dx = *dxp;
    int bp, al;
    if (clipNeedsSubdiv == 0) {
        /* bisection with computeClipOutcode against outcode1/2 */
        int mcx = clipMidxLo, mdx = clipMidyLo;
        int di, esv;
        bp = 16;
        for (;;) {
            di = bx;
            esv = si;
            for (;;) {
                bx = (bx + mcx) >> 1;
                si = (si + mdx) >> 1;
                al = computeClipOutcode(bx, si);
                if (al == 0) {
                    *bxp = bx;
                    *cxp = cx;
                    *sip = si;
                    *dxp = dx;
                    return 0;
                }
                if (--bp == 0) {
                    *bxp = bx;
                    *cxp = cx;
                    *sip = si;
                    *dxp = dx;
                    return al;
                }
                if ((clipOutcode1 & al) == 0) break; /* restart outer */
                if ((clipOutcode2 & al) != 0) {
                    *bxp = bx;
                    *cxp = cx;
                    *sip = si;
                    *dxp = dx;
                    return al;
                }
                mcx = bx;
                mdx = si;
                bx = di;
                si = esv;
            }
        }
    }
    bp = 32;
    for (;;) {
        clipSavedxLo = (int16)bx;
        clipSavedxHi = (int16)cx;
        clipSavedyLo = (int16)si;
        clipSavedyHi = (int16)dx;
        for (;;) {
            long nx = JOIN32(bx, cx) + JOIN32(clipMidxLo, clipMidxHi);
            long ny = JOIN32(si, dx) + JOIN32(clipMidyLo, clipMidyHi);
            nx >>= 1;
            ny >>= 1;
            bx = (int)nx;
            cx = HI16(nx);
            si = (int)ny;
            dx = HI16(ny);
            al = clipComputeOutcode(JOIN32(bx, cx), JOIN32(si, dx));
            if (al == 0) {
                *bxp = bx;
                *cxp = cx;
                *sip = si;
                *dxp = dx;
                return 0;
            }
            if (--bp == 0) {
                *bxp = bx;
                *cxp = cx;
                *sip = si;
                *dxp = dx;
                return al;
            }
            if ((clipOutcode1 & al) == 0) break;
            if ((clipOutcode2 & al) != 0) {
                *bxp = bx;
                *cxp = cx;
                *sip = si;
                *dxp = dx;
                return al;
            }
            clipMidxLo = (int16)bx;
            clipMidxHi = (int16)cx;
            clipMidyLo = (int16)si;
            clipMidyHi = (int16)dx;
            bx = clipSavedxLo;
            cx = clipSavedxHi;
            si = clipSavedyLo;
            dx = clipSavedyHi;
        }
    }
}

/* writeClippedStart: emit the clipped P1 into the record. */
static void writeClippedStart(struct EdgeRec *rec, int bx, int cx, int si, int dx) {
    int rx, rcx, rsi, rdx;
    clipMidxLo = (int16)bx;
    clipMidxHi = (int16)cx;
    clipMidyLo = (int16)si;
    clipMidyHi = (int16)dx;
    rx = clipP1xLo;
    rcx = clipP1xHi;
    rsi = clipP1yLo;
    rdx = clipP1yHi;
    clipMidpointSubdivide(&rx, &rcx, &rsi, &rdx);
    rec->x1 = (int16)rx;
    rec->y1 = (int16)rsi;
    if (rec->y1 != rec->y1h) rec->flags |= EDGE_SIDE1;
}

/* writeClippedEnd: emit the clipped P2 into the record. */
static void writeClippedEnd(struct EdgeRec *rec, int bx, int cx, int si, int dx) {
    int rx, rcx, rsi, rdx;
    clipMidxLo = (int16)bx;
    clipMidxHi = (int16)cx;
    clipMidyLo = (int16)si;
    clipMidyHi = (int16)dx;
    rx = clipP2xLo;
    rcx = clipP2xHi;
    rsi = clipP2yLo;
    rdx = clipP2yHi;
    clipMidpointSubdivide(&rx, &rcx, &rsi, &rdx);
    rec->x2 = (int16)rx;
    rec->y2 = (int16)rsi;
    if (rec->y2 != rec->y2h) rec->flags |= EDGE_SIDE2;
}

/* rejectClippedLine: both endpoints share an outside half- */
/* plane: only its extent along a side of the window is left.                */
static void rejectClippedLine(struct EdgeRec *rec, int al) {
    int cl = rec->flags | EDGE_HIDDEN;
    rec->y1 = rec->y2h;
    if (al & (OUT_LEFT | OUT_RIGHT)) {
        int dx = 0;
        if (!(al & OUT_LEFT)) dx = clipMaxX;
        rec->x1 = (int16)dx;
        if (rec->y1 != rec->y1h) cl |= EDGE_SIDE1;
    }
    rec->flags = (uint8)cl;
}

/* clipLineSubdivP1Outside */
static void clipLineSubdivP1Outside(struct EdgeRec *rec) {
    int bx = clipP2xLo, cx = clipP2xHi, si = clipP2yLo, dx = clipP2yHi;
    int al;
    clipMidxLo = clipP1xLo;
    clipMidxHi = clipP1xHi;
    clipMidyLo = clipP1yLo;
    clipMidyHi = clipP1yHi;
    al = clipLineMidpoint(&bx, &cx, &si, &dx);
    if (al != 0) {
        rec->y1 = rec->y2h;
        rejectClippedLine(rec, al);
        return;
    }
    clipSaved2xLo = (int16)bx;
    clipSaved2xHi = (int16)cx;
    clipSaved2yLo = (int16)si;
    clipSaved2yHi = (int16)dx;
    writeClippedStart(rec, bx, cx, si, dx);
    bx = clipSaved2xLo;
    cx = clipSaved2xHi;
    si = clipSaved2yLo;
    dx = clipSaved2yHi;
    writeClippedEnd(rec, bx, cx, si, dx);
}

/* clipLineSegment: clip a 32-bit edge record in place. */
static void clipLineSegment(struct EdgeRec *rec) {
    long x1 = JOIN32(rec->x1, rec->x1h);
    long y1 = JOIN32(rec->y1, rec->y1h);
    long x2 = JOIN32(rec->x2, rec->x2h);
    long y2 = JOIN32(rec->y2, rec->y2h);
    int al;

    /* trivial accept: both endpoints inside the clip rect */
    if ((uint32)x1 <= (uint32)clipMaxX && (uint32)x2 <= (uint32)clipMaxX &&
        (uint32)y1 <= (uint32)clipMaxY && (uint32)y2 <= (uint32)clipMaxY) {
        return;
    }

    clipNeedsSubdiv = 0;
    clipP1xLo = rec->x1;
    clipP1xHi = rec->x1h;
    clipP1yLo = rec->y1;
    clipP1yHi = rec->y1h;
    clipOutcode1 = (uint8)clipComputeOutcode(x1, y1);
    if (clipOutcode1) {
        int oy;
        rec->x1h = (int16)clampToClipEdge(clipOutcode1, x1, y1, &oy);
        rec->y1h = (int16)oy;
    }
    clipP2xLo = rec->x2;
    clipP2xHi = rec->x2h;
    clipP2yLo = rec->y2;
    clipP2yHi = rec->y2h;
    clipOutcode2 = (uint8)clipComputeOutcode(x2, y2);
    if (clipOutcode2) {
        int oy;
        rec->x2h = (int16)clampToClipEdge(clipOutcode2, x2, y2, &oy);
        rec->y2h = (int16)oy;
    }

    al = clipOutcode2;
    if (clipOutcode1 & clipOutcode2) { /* share an outside region */
        rejectClippedLine(rec, al);
        return;
    }
    if (clipOutcode2 == 0) { /* P2 inside -> clip P1 toward P2 */
        writeClippedStart(rec, clipP2xLo, clipP2xHi, clipP2yLo, clipP2yHi);
        return;
    }
    if (clipOutcode1 == 0) { /* P1 inside -> clip P2 toward P1 */
        writeClippedEnd(rec, clipP1xLo, clipP1xHi, clipP1yLo, clipP1yHi);
        return;
    }
    /* both endpoints outside (non-overlapping regions) */
    clipLineSubdivP1Outside(rec);
}

/* ===================================================================== */
/* Span buffer fill primitives.                                           */
/* ===================================================================== */

/* resetScanlineSpansImpl: reset spans for the accumulated                  */
/* dirty Y range, then clear the dirty bounds.                             */
static void resetScanlineSpansImpl(void) {
    int y = dirtyRectMinY;
    int yMax;
    size_t bytes;
    if (y < 0) return;
    yMax = dirtyRectMaxY;
    bytes = (size_t)(yMax - y + 1) * sizeof(spanBuf.minX[0]);
    memset(&spanBuf.minX[y], 0xff, bytes);
    memset(&spanBuf.maxX[y], 0, bytes);
    dirtyRectMinY = (int16)0xffff;
    dirtyRectMaxY = 0;
}

int far resetScanlineSpans(void) {
    resetScanlineSpansImpl();
    return 0;
}

int far fillScanlineSpans(void) {
    gfx_dirtyRect(spanBuf.minX,
                  dirtyRectMinY, dirtyRectMaxY);
    return 0;
}

/* clampScanlineSpan: extend the spans to the left or right side of the window */
/* between two rows, where the polygon continues outside of it. Does nothing   */
/* for any other x.                                                            */
static void clampScanlineSpan(int x, int y1, int y2) {
    int16 *side;
    int row;
    if (x == 0) {
        side = spanBuf.minX;
    } else if (x == clipMaxX) {
        side = spanBuf.maxX;
    } else {
        return;
    }
    if (y1 < y2) {
        int swap = y1;
        y1 = y2;
        y2 = swap;
    }
    if (y2 < 0) y2 = 0;
    if (y1 > clipMaxY) y1 = clipMaxY;
    if (y1 > dirtyRectMaxY) dirtyRectMaxY = (int16)y1;
    if ((uint16)y2 < (uint16)dirtyRectMinY) dirtyRectMinY = (int16)y2;
    for (row = y2; row <= y1; row++) side[row] = (int16)x;
}

/* rasterizeEdge: walk the edge (lineX1,Y1)-(X2,Y2),                    */
/* updating per-scanline min/max span extents (Bresenham, 16-bit only).      */
static void rasterizeEdge(void) {
    enum { SPAN_ROWS = sizeof(spanBuf.minX) / sizeof(spanBuf.minX[0]) };
    int x1 = lineX1, y1 = lineY1, x2 = lineX2, y2 = lineY2;
    int deltaX, deltaY, error, count, step = 1;
    int top, bottom;
    unsigned x;
    uint16 *minX, *maxX;

    /* An edge outside the buffer can't be walked; the original relied on
     * clipping and its divide-overflow trap to never get here with one. */
    if ((unsigned)y1 >= SPAN_ROWS || (unsigned)y2 >= SPAN_ROWS) return;

    if (x2 < x1) {
        int t = x1;
        x1 = x2;
        x2 = t;
        t = y1;
        y1 = y2;
        y2 = t;
    }
    deltaX = x2 - x1;
    deltaY = y2 - y1;
    top = y1;
    bottom = y2;
    if (deltaY < 0) {
        deltaY = -deltaY;
        step = -1;
        top = y2;
        bottom = y1;
    }
    if (bottom > dirtyRectMaxY) dirtyRectMaxY = (int16)bottom;
    if ((uint16)top < (uint16)dirtyRectMinY) dirtyRectMinY = (int16)top;

    minX = (uint16 *)spanBuf.minX + y1;
    maxX = (uint16 *)spanBuf.maxX + y1;
    x = (uint16)x1;
    if (deltaY == 0) {
        if (x < *minX) *minX = (uint16)x;
        x = (uint16)x2;
        if (x > *maxX) *maxX = (uint16)x;
    } else if (deltaY < deltaX) {
        /* shallow: only the first and last x of each row matter */
        error = -((deltaX + 1) >> 1);
        if (x < *minX) *minX = (uint16)x;
        for (count = deltaX; count > 0; count--) {
            error += deltaY;
            if (error >= 0) {
                if (x > *maxX) *maxX = (uint16)x;
                error -= deltaX;
                minX += step;
                maxX += step;
                x++;
                if (x < *minX) *minX = (uint16)x;
            } else {
                x++;
            }
        }
        if (x > *maxX) *maxX = (uint16)x;
    } else {
        /* steep: one x per row */
        error = -((deltaY + 1) >> 1);
        for (count = deltaY; count >= 0; count--) {
            if (x < *minX) *minX = (uint16)x;
            if (x > *maxX) *maxX = (uint16)x;
            minX += step;
            maxX += step;
            error += deltaX;
            if (error >= 0) {
                error -= deltaY;
                x++;
            }
        }
    }
}

/* ===================================================================== */
/* drawPrimitiveEdges: rasterize one edge record into the                  */
/* span buffers, plus the boundary vertical-fill for clipped endpoints.    */
/* ===================================================================== */
static void drawPrimitiveEdges(struct EdgeRec *rec) {
    if (!(rec->flags & EDGE_HIDDEN)) {
        lineX1 = rec->x1;
        lineY1 = rec->y1;
        lineX2 = rec->x2;
        lineY2 = rec->y2;
        rasterizeEdge();
    }
    if (rec->flags & EDGE_SIDE1) clampScanlineSpan(rec->x1, rec->y1, rec->y1h);
    if (rec->flags & EDGE_SIDE2) clampScanlineSpan(rec->x2, rec->y2, rec->y2h);
}

/* ===================================================================== */
/* decodeRleEdgeRow: expand the run-length edge ordering                    */
/* table into a flat sequence at dst, terminated by 0xFF. Depth-first walk   */
/* of the adjacency table at base using an explicit stack.                */
/* ===================================================================== */
static void decodeRleEdgeRow(unsigned char far *src, unsigned char *dst, unsigned char *base) {
    /* explicit stack of (state, parentValue) frames. The nodes are byte indices, so
     * the depth can reach 256. */
    unsigned char stState[256];
    unsigned char stParent[256];
    int sp = 0;
    int cx; /* current value */

    cx = *src++; /* first value */
    for (;;) {
        int dx;
        int al = base[cx];
        int bx = cx << 1;
        dx = (al == 0xff) ? 2 : 0;
        for (;;) {
            if (dx == 0) {
                dx = 1;
                goto read1;
            }
            if (dx == 1) {
                *dst++ = (uint8)cx;
                dx = 4;
                goto read0;
            }
            if (dx == 2) {
                dx = 3;
                goto read0;
            }
            if (dx == 3) {
                *dst++ = (uint8)cx;
                dx = 4;
                goto read1;
            }
            /* default: pop */
            if (--sp < 0) {
                *dst = 0xff;
                return;
            }
            dx = stState[sp];
            cx = stParent[sp];
            bx = cx << 1;
            continue;
        read0:
            al = src[bx];
            if (al == 0xff) continue; /* back to switch with same dx */
            goto push;
        read1:
            al = src[bx + 1];
            if (al == 0xff) continue;
            goto push;
        push:
            if (sp >= (int)sizeof(stState)) {
                *dst = 0xff;
                return;
            } /* guard: never corrupt the frame */
            stState[sp] = (uint8)dx;
            stParent[sp] = (uint8)cx;
            sp++;
            cx = al;
            break;
        }
    }
}

/* ===================================================================== */
/* renderPrimitiveCommand: decode one display-list command */
/* (filled face or line) and emit it. Walks the stream via *pp.              */
/* ===================================================================== */
static void renderPrimitiveCommand(unsigned char far **pp) {
    unsigned char far *p = *pp;
    int opcode = *p++;
    int bl = opcode;

    if ((opcode & 3) == 1) {
        /* ---- filled face ---- */
        int countByte = *p++;
        int cl = bl >> 2; /* the plane * 2 */
        uint16 mask = planeBit[(cl & 0x1e) >> 1];
        int visible;
        if (cl & 0x20)
            visible = (visiblePlanesHi & mask) != 0;
        else
            visible = (visiblePlanesLo & mask) != 0;
        /* a skipped face consumes its `count` vertex bytes plus the colour byte */
        if (!visible) {
            p += countByte + 1;
            *pp = p;
            return;
        }
        faceVtxCount = (uint8)countByte;
        {
            int colorByte = p[countByte];
            if (colorByte == 0xff) {
                p += countByte + 1;
                *pp = p;
                return;
            }
            if (objColorBase == 0x400 && colorByte != 1) {
                p += countByte + 1;
                *pp = p;
                return;
            }
            gfx_setColor((unsigned char)(g_shadowDraw ? SHADOW_COLOR_INDEX : (colorLut[colorByte] + objShade)));
            /* On a GL vector frame the only faces reaching here are the left-MFD
             * terrain-map tiles (the main/target 3D views render through the r3d
             * backend, not this span rasterizer). Submit the face as a native-res
             * filled polygon instead of rasterizing spans into the page. The face
             * is an UNORDERED set of boundary edges (each an arbitrary-orientation
             * v_a->v_b) — fine for the span fill, but GL_POLYGON needs the vertices
             * in loop order, so walk the edge adjacency around the cycle (matching
             * on the projected endpoints; the map has no near-plane clipping, so the
             * int coords are exact). blitOffset folds the viewport origin into
             * absolute 320-space. Software frames fall through to the span fill. */
            if (r2d_vectorActive()) {
                struct { short ax, ay, bx, by; uint8 used; } eg[64];
                short ring[64 * 2];
                int ne = 0, nv = 0, kk, cnt = faceVtxCount;
                int bo = gfx_getBlitOffset();
                int vx = (int)((uint16)bo % 320u), vy = (int)((uint16)bo / 320u);
                unsigned char far *rp = p;
                for (kk = 0; kk < cnt; kk++) {
                    struct EdgeRec *rec = EREC(*rp++);
                    if (rec->flags & EDGE_HIDDEN) continue; /* rejected edge */
                    if (ne < 64) {
                        eg[ne].ax = (short)(rec->x1 + vx); eg[ne].ay = (short)(rec->y1 + vy);
                        eg[ne].bx = (short)(rec->x2 + vx); eg[ne].by = (short)(rec->y2 + vy);
                        eg[ne].used = 0;
                        ne++;
                    }
                }
                p += cnt + 1; /* vertex indices + the colour byte */
                if (ne >= 2) {
                    short curX = eg[0].bx, curY = eg[0].by;
                    eg[0].used = 1;
                    ring[0] = eg[0].ax; ring[1] = eg[0].ay;
                    ring[2] = curX;     ring[3] = curY;
                    nv = 2;
                    while (nv < 64) {
                        int found = -1;
                        short ox = 0, oy = 0;
                        for (kk = 0; kk < ne; kk++) {
                            if (eg[kk].used) continue;
                            if (eg[kk].ax == curX && eg[kk].ay == curY) { found = kk; ox = eg[kk].bx; oy = eg[kk].by; break; }
                            if (eg[kk].bx == curX && eg[kk].by == curY) { found = kk; ox = eg[kk].ax; oy = eg[kk].ay; break; }
                        }
                        if (found < 0) break;
                        eg[found].used = 1;
                        if (ox == ring[0] && oy == ring[1]) break; /* closed the loop */
                        ring[nv * 2] = ox; ring[nv * 2 + 1] = oy;
                        nv++;
                        curX = ox; curY = oy;
                    }
                }
                /* Clip the filled polygon to the MFD viewport rect (the edges were
                 * left unclipped above); absolute 320-space, half-open on the far
                 * edge to match the viewport extent. */
                r2d_submitPoly(ring, nv, colorLut[colorByte] + objShade,
                               vx, vy, vx + clipMaxX + 1, vy + clipMaxY + 1);
                *pp = p;
                return;
            }
        }
        resetScanlineSpansImpl();
        vtxSlotPhase = 0;
        do {
            int vi = *p++;
            struct EdgeRec *rec = EREC(vi);
            if (rec->flags & EDGE_NEAR_CUT) {
                if (vtxSlotPhase == 0) {
                    g_clipVtx.x1 = rec->cv[0];
                    g_clipVtx.x1h = rec->cv[1];
                    g_clipVtx.y1 = rec->cv[2];
                    g_clipVtx.y1h = rec->cv[3];
                } else {
                    g_clipVtx.x2 = rec->cv[0];
                    g_clipVtx.x2h = rec->cv[1];
                    g_clipVtx.y2 = rec->cv[2];
                    g_clipVtx.y2h = rec->cv[3];
                }
                vtxSlotPhase++;
            }
            drawPrimitiveEdges(rec);
        } while (--faceVtxCount != 0);
        p++;
        /* a face that is partly behind the viewer has two edges that are cut: close it with a line between the cuts */
        if (vtxSlotPhase >= 2) {
            clipLineSegment(&g_clipVtx);
            drawPrimitiveEdges(&g_clipVtx);
        }
        gfx_dirtyRect(spanBuf.minX,
                      dirtyRectMinY, dirtyRectMaxY);
        *pp = p;
        return;
    }

    /* ---- line ---- */
    if (!testVisibilityMask(&p)) {
        p += 2;
        *pp = p;
        return;
    } /* skip index+colour */
    {
        int vi = *p++;
        struct EdgeRec *rec = EREC(vi);
        int colorByte;
        if (rec->flags & EDGE_HIDDEN) {
            p++;
            *pp = p;
            return;
        } /* rejected: skip colour */
        colorByte = *p++;
        gfx_setColor((unsigned char)(g_shadowDraw ? SHADOW_COLOR_INDEX : (colorLut[colorByte] + objShade)));
        /* Diverges from the original, which draws the edge unclipped: gfx_drawLine only
         * clips to the whole page, so an edge outside the window would damage the
         * cockpit, which isn't drawn again every frame. */
        lineX1 = rec->x1;
        lineY1 = rec->y1;
        lineX2 = rec->x2;
        lineY2 = rec->y2;
        drawClipLineGlobal();
    }
    *pp = p;
}

/* ===================================================================== */
/* drawDisplayList: iterate the display-list commands. */
/* ===================================================================== */
static void drawDisplayList(unsigned char far *p) {
    int count = *p++;
    if (count == 0) return;
    if (count != 0xff) {
        while (count--) renderPrimitiveCommand(&p);
        return;
    }
    /* ---- 0xFF: RLE-reordered shared-edge path ---- */
    {
        unsigned long mask = ((unsigned long)(uint16)visiblePlanesHi << 16) | (uint16)visiblePlanesLo;
        int cnt = modelPlaneCount;
        int i;
        if (cnt == 0) return; /* no groups: an empty shape */
        for (i = 0; i < cnt; i++) {
            rleWorkBuf[0x42 + i] = (mask & 1) ? 0x00 : 0xff;
            mask >>= 1;
        }
        decodeRleEdgeRow(p, rleWorkBuf + 1, rleWorkBuf + 0x42);
        {
            int edgeWords = modelPlaneCount * 2;
            unsigned char far *coord = p + edgeWords + 1;
            unsigned char far *cnts = coord + edgeWords;
            unsigned char far *dataBase = cnts + modelPlaneCount;
            unsigned char *order = rleWorkBuf + 1;
            int ai = *order++;
            for (;;) {
                unsigned char far *runp;
                primRunCount = cnts[ai];
                runp = dataBase + rdI16(coord + ai * 2);
                do {
                    renderPrimitiveCommand(&runp);
                } while (--primRunCount != 0);
                ai = *order++;
                if (ai == 0xff) break;
            }
        }
    }
}

/* drawModelDisplayList. */
int far drawModelDisplayList(void) {
    drawDisplayList((unsigned char far *)modelStreamPtr);
    return 0;
}

/* ===================================================================== */
/* projectModelEdges: build clipped 2D edge records from                    */
/* the projected vertex arrays (vproj.x/y), near-clipping behind vertices.  */
/* ===================================================================== */
static void projectModelEdges(unsigned char far **pp) {
    unsigned char far *p = *pp;
    int count = *p++;
    int i;
    struct EdgeRec *rec = (struct EdgeRec *)scratchBuf;
    if (count == 0) {
        *pp = p;
        return;
    }
    for (i = 0; i < count; i++) {
        if (!testVisibilityMask(&p)) {
            p += 2;
        } else {
            int va = *p++;
            int vb = *p++;
            rec->flags = 0;
            if (vtxScratch.vproj.in[va].div < 1) {
                if (vtxScratch.vproj.in[vb].div < 1) {
                    rec->flags |= EDGE_HIDDEN; /* both behind */
                    goto next;
                }
                cutAtNearPlane(rec, va, vb); /* va behind */
            } else if (vtxScratch.vproj.in[vb].div < 1) {
                cutAtNearPlane(rec, vb, va); /* vb behind (swapped) */
                vb = va;                        /* P2 = the front vertex */
            } else {
                rec->x1 = (int16)vtxScratch.vproj.x.v[va];
                rec->x1h = HI16(vtxScratch.vproj.x.v[va]);
                rec->y1 = (int16)vtxScratch.vproj.y.v[va];
                rec->y1h = HI16(vtxScratch.vproj.y.v[va]);
            }
            rec->x2 = (int16)vtxScratch.vproj.x.v[vb];
            rec->x2h = HI16(vtxScratch.vproj.x.v[vb]);
            rec->y2 = (int16)vtxScratch.vproj.y.v[vb];
            rec->y2h = HI16(vtxScratch.vproj.y.v[vb]);
            /* On a GL vector frame leave edges UNCLIPPED: the fill path (map tiles)
             * rebuilds the polygon ring from these endpoints and needs adjacent
             * edges to share the exact same outside-vertex — rect clipping would
             * split that shared vertex onto two different boundary points and break
             * the ring (dropping every edge-crossing tile). The filled polygon is
             * instead clipped to the MFD by a GL scissor at replay; the line path
             * re-clips in drawClipLineGlobal, so lines are unaffected. Software
             * still clips here (it span-fills to the viewport boundary directly). */
            if (!r2d_vectorActive()) clipLineSegment(rec);
        }
    next:
        rec = (struct EdgeRec *)((char *)rec + 0x1a);
    }
    *pp = p;
}

int far projectModelEdgesFar(void) {
    unsigned char far *p = (unsigned char far *)modelStreamPtr;
    projectModelEdges(&p);
    modelStreamPtr = (char far *)p;
    return 0;
}

/* ===================================================================== */
/* clipAndRasterizeEdge: clip the edge (lineX1..) to the                  */
/* clip rect, then rasterizeEdge, filling the boundary span columns for */
/* endpoints that land on the left/right edge. Used by fillPolygon.         */
/* ===================================================================== */
static int windowOutcode(int x, int y) {
    int outcode = 0;
    if (x < 0)
        outcode |= OUT_LEFT;
    else if (x > clipMaxX)
        outcode |= OUT_RIGHT;
    if (y < 0)
        outcode |= OUT_TOP;
    else if (y > clipMaxY)
        outcode |= OUT_BOTTOM;
    return outcode;
}

/* The same for whichever side x is outside of, if any. */
static void fillOutsideColumn(int x, int y1, int y2) {
    if (x < 0)
        clampScanlineSpan(0, y1, y2);
    else if (x > clipMaxX)
        clampScanlineSpan(clipMaxX, y1, y2);
}

/* a * b / d, limited to +-0x7f00. Rounds to nearest, but like the original it  */
/* takes a remainder of just under half a divisor as half when d is odd.         */
static int mulDivRound(int a, int b, int d) {
    int32 product = (int32)imul16(a, b);
    int negative = (product < 0) != (d < 0);
    uint32 dividend = product < 0 ? 0u - (uint32)product : (uint32)product;
    uint32 divisor = d < 0 ? 0u - (uint32)d : (uint32)d;
    uint32 result = 0x7f00, remainder = 0;
    if (divisor != 0 && dividend / divisor <= 0x7fff) {
        result = dividend / divisor;
        remainder = dividend - result * divisor;
    }
    if (d < 0 ? remainder > (divisor + 1) >> 1 : remainder >= divisor >> 1) result++;
    return negative ? -(int)result : (int)result;
}

/* Clip the line lineX1..lineY2 in place. Returns 0 if it misses the window. */
/* fillSides is for polygon edges: the parts of the edge that are cut off at the */
/* left and right still bound the polygon, so they go to the side of the window. */
static int clipToWindow(int fillSides) {
    int keepX = lineX1, keepY = lineY1; /* the end that is not being clipped */
    int cutX = lineX2, cutY = lineY2;
    int keepOut = windowOutcode(keepX, keepY);
    int cutOut = windowOutcode(cutX, cutY);
    int deltaX, deltaY;

    if (cutOut == 0) {
        if (keepOut == 0) return 1;
        cutX = keepX;
        cutY = keepY;
        cutOut = keepOut;
        keepX = lineX1 = lineX2;
        keepY = lineY1 = lineY2;
        keepOut = 0;
    }
    if (keepOut & cutOut) {
        if (fillSides && !(keepOut & cutOut & (OUT_TOP | OUT_BOTTOM))) fillOutsideColumn(keepX, cutY, keepY);
        return 0;
    }

    /* the rings of the sky reach so far that a difference may not fit in 16 bits; only the ratio matters */
    deltaX = cutX - keepX;
    deltaY = cutY - keepY;
    if (deltaX != (int16)deltaX || deltaY != (int16)deltaY) {
        deltaX >>= 1;
        deltaY >>= 1;
    }

    for (;;) {
        int x = 0, y = 0, swap;
        int side = cutOut & (OUT_LEFT | OUT_RIGHT);
        if (side) { /* where the line crosses the left or right side */
            x = cutX < 0 ? 0 : clipMaxX;
            y = keepY + mulDivRound(x - keepX, deltaY, deltaX);
        }
        if (!side || y < 0 || y > clipMaxY) {
            /* beyond the corner: where it crosses the top or bottom */
            y = (y >= 0 && cutY > clipMaxY) ? clipMaxY : 0;
            x = keepX + mulDivRound(y - keepY, deltaX, deltaY);
            if (x < 0 || x > clipMaxX) {
                if (fillSides) fillOutsideColumn(x, cutY, keepY);
                return 0;
            }
        }
        if (fillSides) clampScanlineSpan(x, y, cutY);

        if (keepOut == 0) {
            lineX2 = (int16)x;
            lineY2 = (int16)y;
            return 1;
        }
        /* now the other end */
        lineX1 = (int16)x;
        lineY1 = (int16)y;
        swap = keepX;
        keepX = cutX;
        cutX = swap;
        swap = keepY;
        keepY = cutY;
        cutY = swap;
        cutOut = keepOut;
        keepOut = 0;
    }
}

int far clipAndRasterizeEdge(void) {
    if (clipToWindow(1)) rasterizeEdge();
    return 0;
}

int far clipLineToWindow(void) { return clipToWindow(0); }

/* ===================================================================== */
/* clip the global segment (lineX1,lineY1)-(lineX2,                   */
/* lineY2) to [0,clipMaxX]x[0,clipMaxY], write the                    */
/* clipped endpoints back to the globals, and draw the visible part via     */
/* gfx_drawLine. Returns 1 when the segment is fully outside,             */
/* 0 when it was drawn. The horizon path needs both the clipped */
/* coords (left in the globals) and the inside/outside result.             */
/* ===================================================================== */
static int clipHorizonLineDraw(void) {
    if (!clipToWindow(0)) return 1;
    gfx_drawLine((uint16)lineX1, (uint16)lineY1, (uint16)lineX2, (uint16)lineY2);
    return 0;
}

/* ===================================================================== */
/* renderHorizonSky: draw the roll-tilted flat horizon at                   */
/* the lowest detail level. Projects a single horizon line from the view's  */
/* pitch/roll/radius/distance (the sphere terms set by buildRotationMatrix), */
/* clips+draws it, then fills the sky half and (unless detail==2) the ground */
/* half by walking the line into the span buffers and closing each region    */
/* against the top/bottom viewport edges. drawFlatHorizon sets the sky color */
/* and calls this. Output is via gfx_setColor + the span fill (gfx_dirtyRect).*/
/* ===================================================================== */
static void renderHorizonSky(void) {
    int scale, negPitch, roll, centerX, centerY, cx2, h, h2;
    long dividend, t1, t2, d, s, u1, u2, w, z;

    horizonNegPitch = (int16)(-rotSinRoll);
    negPitch = horizonNegPitch;

    /* scale = (radius<<8)/distZ, with a fixed fallback and a detail-2 bias */
    dividend = imul16(rotSinPitch, 256);
    if (rotCosPitch > 0x1F0B) {
        scale = (int)sdiv32by16(dividend, rotCosPitch);
        if (graphicsDetails == DETAIL_HIGH) {
            int hb = (int)(((uint16)viewPosZ) >> 8);
            scale -= ((hb + (hb >> 1)) >> 3) + 4;
        }
    } else {
        scale = 0x3FF;
    }
    if (extraScaleShift != 0) scale <<= extraScaleShift;
    if (halfScaleRender != 0) scale >>= 1;

    roll = rotCosRoll;
    centerX = viewCenterX;
    centerY = viewCenterY;
    cx2 = 2 * centerX;

    /* the two horizon-line endpoints: centerX +- (roll term) - (pitch term) */
    t1 = imul16(scale, negPitch);
    t1 <<= 1; /* pitch term  */
    t2 = imul16(cx2, roll);
    t2 <<= 1; /* roll  term  */
    d = t2 - t1;
    lineX1 = (int16)(HI16(d) + centerX + LOCARRY(d));
    s = t1 + t2;
    lineX2 = (int16)(centerX - (HI16(s) + LOCARRY(s)));

    u1 = imul16(scale, roll);
    u1 <<= 1;
    u2 = imul16(cx2, negPitch);
    u2 <<= 1;
    w = u2 - u1;
    h = HI16(w) + LOCARRY(w);
    lineY2 = (int16)((h - (h >> 2)) + centerY);
    z = u1 + u2;
    h2 = HI16(z) + LOCARRY(z);
    lineY1 = (int16)(centerY - (h2 - (h2 >> 2)));

    horizonSideFlag = 0;
    gfx_setColor(horizonSkyColor);
    resetScanlineSpansImpl();

    if (clipHorizonLineDraw() == 0 &&
        !(lineY1 == lineY2 &&
          (lineY1 == 0 || lineY1 == clipMaxY))) {
        /* horizon line is visible: fill the sky half, then the ground half */
        for (;;) {
            int sx1 = lineX1, sy1 = lineY1, sx2 = lineX2, sy2 = lineY2;
            int edgeX, far_, near_, sx, sy;
            /* Not rasterizeEdge: a tilted horizon runs off the window, and the parts
             * that are cut off still bound the area to fill. */
            clipAndRasterizeEdge(); /* clips + may swap the globals */
            lineX1 = (int16)sx1;
            lineY1 = (int16)sy1;
            lineX2 = (int16)sx2;
            lineY2 = (int16)sy2;

            edgeX = ((horizonSideFlag ^ negPitch) < 0) ? clipMaxX : 0;
            horizonEdgeX = (int16)edgeX;
            near_ = 0;
            far_ = clipMaxY;
            if ((horizonSideFlag ^ roll) < 0) {
                int tmp = near_;
                near_ = far_;
                far_ = tmp;
            }
            /* close each endpoint against the near boundary, snapping an     */
            /* endpoint that lands on the far edge to the viewport corner.    */
            sx = lineX1;
            sy = lineY1;
            if (sy != near_) {
                if (sy == far_) sx = horizonEdgeX;
                clampScanlineSpan(sx, sy, near_);
            }
            sx = lineX2;
            sy = lineY2;
            if (sy != near_) {
                if (sy == far_) sx = horizonEdgeX;
                clampScanlineSpan(sx, sy, near_);
            }
            gfx_dirtyRect(spanBuf.minX, dirtyRectMinY, dirtyRectMaxY);
            if (graphicsDetails == DETAIL_HIGH) break;
            horizonSideFlag ^= -1;
            if (horizonSideFlag == 0) break;
            gfx_setColor(horizonGroundColor);
            resetScanlineSpansImpl();
        }
    } else {
        /* line fully outside / degenerate: fill the whole viewport */
        int doFill = 1;
        if (rotSinPitch >= 0) {
            gfx_setColor(horizonGroundColor);
            if (graphicsDetails == DETAIL_HIGH) doFill = 0;
        }
        if (doFill) {
            clampScanlineSpan(0, 0, clipMaxY);
            clampScanlineSpan(clipMaxX, 0, clipMaxY);
            gfx_dirtyRect(spanBuf.minX, dirtyRectMinY, dirtyRectMaxY);
        }
    }
}

int far drawFlatHorizon(int skyColor) {
    horizonSkyColor = (uint8)skyColor;
    renderHorizonSky();
    return 0;
}

/* ===================================================================== */
/* fillPolygon: clip+rasterize each edge of a closed                      */
/* polygon into the span buffers, then flush via gfx_dirtyRect.            */
/* The fill colour is edgeColor.                                          */
/* ===================================================================== */
int far fillPolygon(int pointCount, int *points, int edgeColor) {
    int n = pointCount - 1;
    int *pt = points;
    int firstX, firstY;
    gfx_setColor(edgeColor);
    resetScanlineSpansImpl();
    firstX = *pt++;
    lineX1 = (int16)firstX;
    firstY = *pt++;
    lineY1 = (int16)firstY;
    while (n--) {
        /* clipping changes the globals, so start each edge from the point itself */
        int nx = *pt++;
        int ny = *pt++;
        lineX2 = (int16)nx;
        lineY2 = (int16)ny;
        clipAndRasterizeEdge();
        lineX1 = (int16)nx;
        lineY1 = (int16)ny;
    }
    lineX2 = (int16)firstX;
    lineY2 = (int16)firstY;
    clipAndRasterizeEdge();
    gfx_dirtyRect(spanBuf.minX,
                  dirtyRectMinY, dirtyRectMaxY);
    return 0;
}

/* ====================================================================== */
/* The perspective scene pipeline.                                          */
/*                                                                          */
/* drawTerrainObjects (eg3dproj.c) spawns each tile/world object through        */
/* drawOrQueueObject; transformAndCullObject transforms the object origin  */
/* into camera space and view-frustum-culls it; survivors are either        */
/* rendered immediately (ground-coplanar) or queued into a depth-sorted     */
/* list (queueObject). drawQueuedObjects then flushes the list back    */
/* to front (renderSortedList -> drawSceneObject), and each object builds */
/* its orientation matrix, rotates+culls its faces (findVisiblePlanes), projects */
/* its vertices (transformVertices -> projectVertexToScreen) and emits its */
/* display list (projectModelEdges + drawDisplayList, both above).      */
/* ====================================================================== */

/* The current object: its origin on the screen-X axis in camera space (camTransX/Y
 * have the other two), and its matrices. */
static long g_camBaseX;
static int16 objOrientMatrix[9];   /* object rotation */
static int16 objCombinedMatrix[9]; /* object rotation * view rotation */

/* The objects that are waiting to be drawn, and their order: farthest first. */
#define MAX_QUEUED 35
struct QueuedObject {
    int16 depthLo, depthHi;
    char far *model;
    int16 relX, relY;
    int16 transform[4];
    long baseX;
    int16 camXLo, camXHi;
    int16 camYLo, camYHi;
    int16 shadow; /* draw flat black (ground shadow) */
};
static struct QueuedObject queue[MAX_QUEUED];
static int queueOrder[MAX_QUEUED];

/* Depth-sorted 3D line segments (cannon tracers, explosion sparks), kept in their
 * own list so they never evict scene objects from the object queue;
 * renderSortedListFar merge-walks the two farthest-first. Each holds the two
 * endpoints' camera-space triples and a final palette colour. */
struct LineRec {
    int16 depthLo, depthHi;
    long baseXA, camXA, camYA;
    long baseXB, camXB, camYB;
    int16 color;
};
#define MAX_SORTED_LINES 64
static struct LineRec g_lineRecs[MAX_SORTED_LINES];
static int g_lineList[MAX_SORTED_LINES];
static int g_sortedLineCount;

/* The high word of s<<1, rounded. */
static int dirRound(long s) {
    long v = s << 1;
    return (int)(int16)(HI16(v) + LOCARRY(v));
}

/* 3x3 Q15 matrix multiply, result = matA * matB (each entry the high
 * word of the doubled dot product). The matrices are 9-element row-major. */
static void multiplyMatrix3x3(const int16 *matA, const int16 *matB, int16 *result) {
    int row, col;
    for (row = 0; row < 3; row++) {
        for (col = 0; col < 3; col++) {
            result[row * 3 + col] = q15Saturate(imul16(matA[row * 3 + 0], matB[0 * 3 + col]) +
                                                imul16(matA[row * 3 + 1], matB[1 * 3 + col]) +
                                                imul16(matA[row * 3 + 2], matB[2 * 3 + col]));
        }
    }
}

/* buildInverseRotationMatrix: like buildRotationMatrix but it
 * lays the transpose/inverse orientation into *matrix (used for per-object rotation
 * relative to the already-built view matrix). Sets the same sphere terms. */
static void buildInverseRotationMatrix(int16 *matrix, int yaw, int pitch, int roll) {
    int pitchSinRoll, pitchCosRoll;

    rotSinYaw = sineOf(yaw);
    rotCosYaw = cosineOf(yaw);
    rotSinPitch = sineOf(pitch);
    rotCosPitch = cosineOf(pitch);
    rotSinRoll = sineOf(roll);
    rotCosRoll = cosineOf(roll);
    pitchSinRoll = mulQ15(rotSinPitch, rotSinRoll);
    pitchCosRoll = mulQ15(rotSinPitch, rotCosRoll);

    matrix[0] = q15sum(rotCosYaw, rotCosRoll, pitchSinRoll, rotSinYaw, 1);
    matrix[1] = (int16)(-mulQ15(rotSinRoll, rotCosPitch));
    matrix[2] = q15sum(pitchSinRoll, rotCosYaw, rotSinYaw, rotCosRoll, 0);
    matrix[3] = q15sum(pitchCosRoll, rotSinYaw, rotCosYaw, rotSinRoll, 0);
    matrix[4] = mulQ15(rotCosRoll, rotCosPitch);
    matrix[5] = q15sum(rotSinYaw, rotSinRoll, pitchCosRoll, rotCosYaw, 1);
    matrix[6] = (int16)(-mulQ15(rotSinYaw, rotCosPitch));
    matrix[7] = rotSinPitch;
    matrix[8] = mulQ15(rotCosYaw, rotCosPitch);
}

/* transpose the 3x3 object orientation matrix in place. */
static void transposeOrientationMatrix(void) {
    int16 *m = objOrientMatrix;
    int16 t;
    t = m[1];
    m[1] = m[3];
    m[3] = t;
    t = m[2];
    m[2] = m[6];
    m[6] = t;
    t = m[5];
    m[5] = m[7];
    m[7] = t;
}

/* Widescreen frustum-cull widening (r3d_setObjCullWiden): scale the angular X/Y
 * half-extents so a wider-than-4:3 view cone fetches its peripheral models. 1:1 =
 * the original 4:3 cull (software default). */
static int g_cullWidenNumX = 1, g_cullWidenDenX = 1, g_cullWidenNumY = 1, g_cullWidenDenY = 1;

void r3d_setObjCullWiden(int numX, int denX, int numY, int denY) {
    g_cullWidenNumX = (numX > 0) ? numX : 1;
    g_cullWidenDenX = (denX > 0) ? denX : 1;
    g_cullWidenNumY = (numY > 0) ? numY : 1;
    g_cullWidenDenY = (denY > 0) ? denY : 1;
}

/* transformAndCullObject: rotate the object origin (relX/Y/Z)
 * into camera space (g_camBaseX / camTransX / camTransY) and frustum-cull.
 * Returns 0 if visible, 1 if culled. */
static int transformAndCullObject(int relY, int relZ, int relX) {
    int16 *m = viewRotMatrix;
    long camX, camY;
    int sizeClass = objSizeClass;
    int depth, absDepth, sideways, limit, distance;
    int shift = halfScaleRender ^ 1;
    /* Sub-unit viewer fraction (setViewPositionFrac, Q8): the int16 rel inputs
     * quantize the viewer to whole units, but the camera-space origin is 32-bit
     * Q16, so rotate the fraction and fold it in here. true rel = rel - frac/256,
     * and each unit of rel contributes imul16(m,rel)<<1, hence >>7. */
    int fx = g_viewPosFracX, fy = g_viewPosFracY, fz = g_viewPosFracZ;
    int hasFrac = fx | fy | fz;

    /* Most objects are behind the viewer or too far away: check that first. */
    camY = (imul16(m[8], relY) + imul16(m[5], relZ) + imul16(m[2], relX)) << 1;
    if (hasFrac) camY -= (imul16(m[8], fy) + imul16(m[5], fz) + imul16(m[2], fx)) >> 7;
    depth = HI16(camY);
    if (depth > cullDistances[0] || depth < nearClipDistances[sizeClass]) return 1;
    absDepth = depth < 0 ? -depth : depth;

    g_camBaseX = (imul16(m[6], relY) + imul16(m[3], relZ) + imul16(m[0], relX)) << 1;
    if (hasFrac) g_camBaseX -= (imul16(m[6], fy) + imul16(m[3], fz) + imul16(m[0], fx)) >> 7;
    /* the padding is how far the largest object of each kind sticks out */
    limit = (int16)(absDepth + curPaddingX[sizeClass]) >> shift;
    limit += limit >> 2;
    sideways = HI16(g_camBaseX);
    if (sideways < 0) sideways = -sideways;
    /* The widescreen widening applies to the visibility limits only, not to the
     * distance estimate. */
    if (sideways > (int)((long)limit * g_cullWidenNumX / g_cullWidenDenX)) return 1;
    distance = sideways;

    camX = (imul16(m[7], relY) + imul16(m[4], relZ) + imul16(m[1], relX)) << 1;
    if (hasFrac) camX -= (imul16(m[7], fy) + imul16(m[4], fz) + imul16(m[1], fx)) >> 7;
    limit = (int16)(absDepth + curPaddingY[sizeClass]) >> shift;
    if (cockpitVisible) limit = ((limit >> 3) + limit) >> 1;
    sideways = HI16(camX);
    if (sideways < 0) sideways = -sideways;
    if (sideways > (int)((long)limit * g_cullWidenNumY / g_cullWidenDenY)) return 1;
    distance += sideways;

    camTransXLo = (int16)camX;
    camTransXHi = HI16(camX);
    camTransYLo = (int16)camY;
    camTransYHi = HI16(camY);
    objDistance = (int16)((distance >> 2) + absDepth);
    return objDistance > cullDistances[0];
}

/* findVisiblePlanes: compute the direction to the viewer (objDir*),
 * then read the model's planes and find the ones that face the viewer
 * (visiblePlanesLo/Hi). Advances *pp
 * past the face-visibility records. */
static void findVisiblePlanes(int relZ, int relY, int relX, unsigned char far **pp) {
    unsigned char far *p = *pp;
    int planeCount, plane, hiddenCount;
    relX = -relX;
    relY = -relY;
    relZ = -relZ;
    if (objHasRotation == 0) {
        objDirX = (int16)relX;
        objDirY = (int16)relZ;
        objDirZ = (int16)relY;
    } else {
        int16 *m = objOrientMatrix;
        rotInputX = (int16)relY;
        transposeOrientationMatrix();
        objDirX = (int16)dirRound(imul16(rotInputX, m[6]) + imul16(relZ, m[3]) + imul16(relX, m[0]));
        objDirY = (int16)dirRound(imul16(rotInputX, m[7]) + imul16(relZ, m[4]) + imul16(relX, m[1]));
        objDirZ = (int16)dirRound(imul16(rotInputX, m[8]) + imul16(relZ, m[5]) + imul16(relX, m[2]));
        transposeOrientationMatrix();
    }
    planeCount = (*p++) & 0x1f;
    modelPlaneCount = (int16)planeCount;
    modelWidePlaneMasks = (planeCount > 16) ? 1 : 0;
    visiblePlanesLo = -1;
    visiblePlanesHi = -1;
    hiddenCount = 0;
    {
        unsigned long bit = 1;
        for (plane = 0; plane < planeCount; plane++) {
            int fnx, fny, fnz, thr;
            long dot;
            fnx = rdI16(p);
            p += 2;
            fny = rdI16(p);
            p += 2;
            fnz = rdI16(p);
            p += 2;
            thr = rdI16(p);
            p += 2;
            dot = imul16(fnx, objDirX) + imul16(fny, objDirZ) + imul16(fnz, objDirY);
            if (dot < (long)thr) {
                visiblePlanesLo ^= (int16)(uint16)(bit & 0xffff);
                visiblePlanesHi ^= (int16)(uint16)((bit >> 16) & 0xffff);
                hiddenCount++;
            }
            bit <<= 1;
        }
    }
    if (planeCount >= 4 && hiddenCount == planeCount) insideObjectCount++;
    *pp = p;
}

/* Apply the combined matrix to one model vertex (X,Y,Z) and write its 32-bit
 * camera-space numerators + project it to screen at slot bx (= vtx*4). */
static void emitModelVertex(int bx, int vx, int vy, int vz) {
    const int16 *cm = objCombinedMatrix;
    long sx = (imul16(cm[0], vx) + imul16(cm[3], vz) + imul16(cm[6], vy)) << 1;
    long sy = (imul16(cm[1], vx) + imul16(cm[4], vz) + imul16(cm[7], vy)) << 1;
    long sz = (imul16(cm[2], vx) + imul16(cm[5], vz) + imul16(cm[8], vy)) << 1;
    VCAMX(bx) = (int32)(sx + g_camBaseX);
    VCAMY(bx) = (int32)(sy + JOIN32(camTransXLo, camTransXHi));
    setVtxDepth(bx >> 2, (int32)(sz + JOIN32(camTransYLo, camTransYHi)));
    projectVertexToScreen(bx >> 2);
}

/* transformVertices: project this object's vertices. Three
 * encodings: MODELF_SHARED_VERTICES + precomputed shared verts (rotateSharedVerticesFar
 * filled them), MODELF_SHARED_VERTICES + on-the-fly indexed verts (offscreen render), or explicit
 * inline coords. */
static void transformVertices(unsigned char far **pp) {
    unsigned char far *p = *pp;
    int al = *p++;
    int bx;

    if (al & MODELF_SHARED_VERTICES) {
        int count = al & 0x7f;
        if (skipSharedVertices == 0) {
            /* precomputed shared vertices */
            for (bx = 0; count-- > 0; bx += 4) {
                int vis = testVisibilityMask(&p);
                int ref = (*p++) * 4;
                if (!vis) continue;
                VCAMX(bx) = (int32)(g_camBaseX + DW(4 + ref));
                VCAMY(bx) = (int32)(JOIN32(camTransXLo, camTransXHi) + DW(0x25c + ref));
                setVtxDepth(bx >> 2, (int32)(JOIN32(camTransYLo, camTransYHi) + DW(0x4b4 + ref)));
                projectVertexToScreen(bx >> 2);
            }
        } else {
            /* on-the-fly indexed transform */
            int loopEnd = count * 4;
            for (bx = 0; bx < loopEnd; bx += 4) {
                int vis = testVisibilityMask(&p);
                int ref = *p++;
                if (!vis) continue;
                emitModelVertex(bx,
                                pointVertPoolOfX[objectPointXSlots[ref] & 0xff],
                                pointVertPoolOfY[objectPointYSlots[ref] & 0xff],
                                ((int16 *)pointVertPoolOfZ)[objectPointZSlots[ref] & 0xff]);
            }
        }
    } else if ((al & 0x7f) != 0) {
        /* explicit inline coords (X,Y,Z words) */
        int loopEnd = (al & 0x7f) * 4;
        for (bx = 0; bx < loopEnd; bx += 4) {
            int vis = testVisibilityMask(&p);
            int vx = rdI16(p);
            int vy = rdI16(p + 2);
            int vz = rdI16(p + 4);
            p += 6;
            if (!vis) continue;
            emitModelVertex(bx, vx, vy, vz);
        }
    }
    *pp = p;
}

/* Rotate the shared vertex pool. The coordinates come from three small tables,
 * so multiply those by the matrix once and only add for each vertex. */
int far rotateSharedVerticesFar(void) {
    int16 *m = viewRotMatrix;
    int i;
    if (sharedVertexCount == 0) return 0;
    for (i = (int)coordCountX - 1; i >= 0; i--) {
        int c = pointVertPoolOfX[i];
        DW(0x70c + i * 4) = (int32)(imul16(m[0], c) << 1);
        DW(0x78c + i * 4) = (int32)(imul16(m[1], c) << 1);
        DW(0x80c + i * 4) = (int32)(imul16(m[2], c) << 1);
    }
    for (i = (int)coordCountZ - 1; i >= 0; i--) {
        int c = ((int16 *)pointVertPoolOfZ)[i];
        DW(0x88c + i * 4) = (int32)(imul16(m[3], c) << 1);
        DW(0x8ac + i * 4) = (int32)(imul16(m[4], c) << 1);
        DW(0x8cc + i * 4) = (int32)(imul16(m[5], c) << 1);
    }
    for (i = (int)coordCountY - 1; i >= 0; i--) {
        int c = pointVertPoolOfY[i];
        DW(0x8ec + i * 4) = (int32)(imul16(m[6], c) << 1);
        DW(0x96c + i * 4) = (int32)(imul16(m[7], c) << 1);
        DW(0x9ec + i * 4) = (int32)(imul16(m[8], c) << 1);
    }
    for (i = (int)sharedVertexCount - 1; i >= 0; i--) {
        int bx = (objectPointXSlots[i] & 0xff) * 4;
        int di = (objectPointYSlots[i] & 0xff) * 4;
        int bp = (objectPointZSlots[i] & 0xff) * 4;
        DW(0x004 + i * 4) = DW(0x70c + bx) + DW(0x88c + bp) + DW(0x8ec + di);
        DW(0x25c + i * 4) = DW(0x78c + bx) + DW(0x8ac + bp) + DW(0x96c + di);
        DW(0x4b4 + i * 4) = DW(0x80c + bx) + DW(0x8cc + bp) + DW(0x9ec + di);
    }
    return 0;
}

/* A model that is a single point (MODELTYPE_POINT). */
static void drawPointObject(unsigned char far *p) {
    if (camTransYHi < 1) return;
    setVtxDepth(0, (int32)JOIN32(camTransYLo, camTransYHi));
    VCAMX(0) = (int32)g_camBaseX;
    VCAMY(0) = (int32)JOIN32(camTransXLo, camTransXHi);
    p++; /* skip opcode */
    gfx_setColor((unsigned char)(colorLut[*p++] + objShade));
    projectVertexToScreen(0);
    lineX1 = lineX2 = (int16)vtxScratch.vproj.x.v[0];
    lineY1 = lineY2 = (int16)vtxScratch.vproj.y.v[0];
    drawClipLineGlobal();
}

/* Distance-shaded point colour for the edge-run path. */
static int edgeRunColor(int depthHi) {
    int bx;
    if (depthHi > 5000)
        bx = 8;
    else if (depthHi > 2500)
        bx = 7;
    else
        bx = 0xf;
    return colorLut[bx];
}

/* A model that is a number of shared vertices, drawn as points (MODELTYPE_POINT_CLOUD). */
static void drawPointCloud(unsigned char far *p) {
    p += 2;
    edgeRunCount = *p++;
    if (skipSharedVertices != 0) {
        do {
            int ref = *p++;
            long sz;
            emitModelVertex(0,
                            pointVertPoolOfX[objectPointXSlots[ref] & 0xff],
                            pointVertPoolOfY[objectPointYSlots[ref] & 0xff],
                            ((int16 *)pointVertPoolOfZ)[objectPointZSlots[ref] & 0xff]);
            sz = getVtxDepth(0);
            gfx_setColor((unsigned char)edgeRunColor(HI16(sz)));
            lineX1 = lineX2 = (int16)vtxScratch.vproj.x.v[0];
            lineY1 = lineY2 = (int16)vtxScratch.vproj.y.v[0];
            drawClipLineGlobal();
        } while (--edgeRunCount != 0);
    } else {
        do {
            int ref = (*p++) * 4;
            long depthV = DW(0x4b4 + ref) + JOIN32(camTransYLo, camTransYHi);
            int dHi = HI16(depthV);
            setVtxDepth(0, (int32)depthV);
            if (dHi >= 1) {
                VCAMX(0) = (int32)(DW(0x004 + ref) + g_camBaseX);
                VCAMY(0) = (int32)(DW(0x25c + ref) + JOIN32(camTransXLo, camTransXHi));
                gfx_setColor((unsigned char)edgeRunColor(dHi));
                projectVertexToScreen(0);
                lineX1 = lineX2 = (int16)vtxScratch.vproj.x.v[0];
                lineY1 = lineY2 = (int16)vtxScratch.vproj.y.v[0];
                drawClipLineGlobal();
            }
        } while (--edgeRunCount != 0);
    }
}

/* drawSceneObject: render one (depth-sorted) object: compute
 * its shade, build its combined orientation*view matrix, rotate+cull its faces,
 * project its vertices and draw its display list. */
static void drawSceneObject(void) {
    unsigned char far *p = (unsigned char far *)modelStreamPtr;
    int op;

    /* objects fade into the distance: the palette has 8 shades of each colour */
    if (dacSupported == 0) {
        objShade = 0;
    } else {
        int h = (camTransYHi >> 8) & 0xff;
        int v = (h & 0x80) ? 0 : (h >> 1);
        if (v > 7) v = 7;
        objShade = (uint8)((v << 4) + 0x80);
    }

    op = (*p) & MODELTYPE_MASK;
    if (op == MODELTYPE_POINT) {
        drawPointObject(p);
        return;
    }
    if (op == MODELTYPE_POINT_CLOUD) {
        drawPointCloud(p);
        return;
    }

    {
        int orv = objTransform[1] | objTransform[2] | objTransform[3];
        /* not zero if any of the angles isn't */
        int al = (orv | (orv >> 8)) & 0xff;
        objHasRotation = (uint8)al;
        if (al == 0) {
            int i;
            for (i = 0; i < 9; i++) objCombinedMatrix[i] = viewRotMatrix[i];
        } else {
            buildInverseRotationMatrix(objOrientMatrix,
                                       objTransform[1], objTransform[2], objTransform[3]);
            multiplyMatrix3x3(objOrientMatrix, viewRotMatrix, objCombinedMatrix);
        }
    }
    findVisiblePlanes(objTransform[0], objRelY, objRelX, &p);
    transformVertices(&p);
    projectModelEdges(&p);
    drawDisplayList(p);
}

/* queueObject: store the current object's transform state
 * into a record and insert it into the depth-sorted list (farthest first). */
static void queueObject(unsigned char far *p) {
    int slot, i, pos;
    long depth;
    int dLo, dHi, shift;
    struct QueuedObject *r;

    modelStreamPtr = (char far *)p;
    if (sortedObjCount >= MAX_QUEUED) {
        /* drop the farthest */
        slot = queueOrder[0];
        for (i = 0; i < MAX_QUEUED - 1; i++) queueOrder[i] = queueOrder[i + 1];
        sortedObjCount--;
    } else {
        slot = sortedObjCount;
    }

    depth = JOIN32(camTransYLo, camTransYHi);
    shift = 8 - 2 * mapDetailLevel; /* each LOD has its own scale */
    if (shift > 0) depth = lshr_s(depth, shift);
    dLo = (int16)depth;
    dHi = HI16(depth);
    if (mapDetailLevel == 2 && objSizeClass == 5) dHi += 0x20;

    r = &queue[slot];
    r->depthLo = (int16)dLo;
    r->depthHi = (int16)dHi;
    r->model = modelStreamPtr;
    r->relX = objRelX;
    r->relY = objRelY;
    r->transform[0] = objTransform[0];
    r->transform[1] = objTransform[1];
    r->transform[2] = objTransform[2];
    r->transform[3] = objTransform[3];
    r->baseX = g_camBaseX;
    r->camXLo = camTransXLo;
    r->camXHi = camTransXHi;
    r->camYLo = camTransYLo;
    r->camYHi = camTransYHi;
    r->shadow = (int16)g_shadowDraw;

    pos = sortedObjCount;
    while (pos > 0) {
        struct QueuedObject *e = &queue[queueOrder[pos - 1]];
        if (dHi > e->depthHi) {
            pos--;
            continue;
        }
        if (dHi < e->depthHi) break;
        if ((uint16)dLo > (uint16)e->depthLo) {
            pos--;
            continue;
        }
        break;
    }
    for (i = sortedObjCount; i > pos; i--) queueOrder[i] = queueOrder[i - 1];
    queueOrder[pos] = slot;
    sortedObjCount++;
}

/* Add an object to the scene, if it is in view. */
void far drawOrQueueObject(char far *model, int yaw, int pitch, int roll,
                            int posX, int posY, int posZ) {
    unsigned char far *p;
    int opcode, cl;

    objTransform[1] = (int16)yaw;
    objTransform[2] = (int16)pitch;
    objTransform[3] = (int16)roll;
    modelStreamPtr = model;
    p = (unsigned char far *)model;
    objSizeClass = *p++; /* render-mode byte */
    objRelY = (int16)(posY - viewPosY);
    objTransform[0] = (int16)(posZ - viewPosZ);
    objRelX = (int16)(posX - viewPosX);

    if (transformAndCullObject(objRelY, objTransform[0], objRelX)) return;

    selectLod(&p);
    opcode = *p;
    cl = opcode;
    if ((opcode & MODEL_STORE_TRANSFORM_MASK) == MODEL_STORE_TRANSFORM_MASK) {
        int idx = (*p) & MODEL_TRANSFORM_SLOT_MASK;
        p++;
        objTransform[idx] = spinAngle;
    }
    modelStreamPtr = (char far *)p;
    /* what lies flat on the ground can't cover anything, so it goes first */
    if (cl & MODELF_RAISED) {
        queueObject(p);
    } else if (-viewPosZ == objTransform[0]) {
        drawSceneObject();
    } else {
        queueObject(p);
    }
}

/* Project an aircraft ground shadow: the plane's own model drawn level (the
 * software backend does not project onto the ground) and filled flat black. The
 * shadow flag is captured per object (immediate draw here, or into the sort record
 * for the deferred path) so the colour choke points fill black. */
void far projectSceneShadow(char far *model, int yaw, int posX, int posY, int posZ) {
    g_shadowDraw = 1;
    drawOrQueueObject(model, yaw, 0, 0, posX, posY, posZ);
    g_shadowDraw = 0;
}

/* GL-backend transform bridge. A GPU backend transforms the *decoded* mesh
 * (r3dmesh) itself, but it must use the exact integer-derived object orientation
 * and camera-space origin the software path computes — so this reproduces
 * drawOrQueueObject's matrix + origin setup without walking the display list or
 * touching the depth-sort queue. Returns 1 if the object is frustum-culled (skip
 * it), 0 if visible. On success fills combined[9] (Q15 orient*view), the 32-bit
 * camera-space origin (camBase = screen-X axis, camX = screen-Y axis, camY =
 * depth) and the distance shade. The caller projects each vertex with these. */
int far r3d_objTransformFar(char far *model, int yaw, int pitch, int roll,
                            int posX, int posY, int posZ,
                            int16 *combined, long *camBase, long *camX, long *camY,
                            int *shade) {
    int i;
    unsigned char far *p;
    objSizeClass = *(unsigned char far *)model;
    objTransform[1] = (int16)yaw;
    objTransform[2] = (int16)pitch;
    objTransform[3] = (int16)roll;
    objRelY = (int16)(posY - viewPosY);
    objTransform[0] = (int16)(posZ - viewPosZ);
    objRelX = (int16)(posX - viewPosX);

    if (transformAndCullObject(objRelY, objTransform[0], objRelX)) return 1;

    /* storeObjTransform spin: if the active LOD's opcode is 0x60 the model overwrites
     * one of its own transform slots with the runtime spin angle (rotating radar
     * dishes / SAM launchers). drawOrQueueObject does this before building the
     * orientation matrix; peek the same opcode here so the GL model spins too. */
    p = (unsigned char far *)model + 1; /* past render-mode byte */
    selectLod(&p);
    if ((*p & MODEL_STORE_TRANSFORM_MASK) == MODEL_STORE_TRANSFORM_MASK) {
        objTransform[(*p) & MODEL_TRANSFORM_SLOT_MASK] = spinAngle;
        p++;
    }

    /* Distance shade — identical to drawSceneObject. */
    if (dacSupported == 0) {
        *shade = 0;
    } else {
        int h = (camTransYHi >> 8) & 0xff;
        int v = (h & 0x80) ? 0 : (h >> 1);
        if (v > 7) v = 7;
        *shade = (v << 4) + 0x80;
    }

    /* Combined orientation*view matrix — identical to drawSceneObject. */
    {
        int orv = objTransform[1] | objTransform[2] | objTransform[3];
        int al = (orv | (orv >> 8)) & 0xff;
        objHasRotation = (uint8)al;
        if (al == 0) {
            for (i = 0; i < 9; i++) objCombinedMatrix[i] = viewRotMatrix[i];
        } else {
            buildInverseRotationMatrix(objOrientMatrix,
                                       objTransform[1], objTransform[2], objTransform[3]);
            multiplyMatrix3x3(objOrientMatrix, viewRotMatrix, objCombinedMatrix);
        }
    }
    for (i = 0; i < 9; i++) combined[i] = objCombinedMatrix[i];
    *camBase = g_camBaseX;
    *camX = JOIN32(camTransXLo, camTransXHi);
    *camY = JOIN32(camTransYLo, camTransYHi);

    /* findVisiblePlanes also performs the original point-in-convex-volume test: if
     * the camera lies behind all four-or-more model planes it increments
     * insideObjectCount. Flight, missiles, and AI consume that count as collision
     * state. The GL bridge used to omit the display-list walk entirely, which
     * made rendered mountains non-solid. Point and edge-run forms have no plane
     * table, matching drawSceneObject's early returns for those opcodes. */
    if (((*p) & MODELTYPE_MASK) < MODELTYPE_POINT_CLOUD)
        findVisiblePlanes(objTransform[0], objRelY, objRelX, &p);
    return 0;
}

/* Transform one world point (already relativized to the view, args in the
 * transformAndCullObject order relY/relZ/relX) into scene camera space by the
 * bare viewRotMatrix multiply — the same dot products transformAndCullObject
 * computes, minus the frustum cull, so a line endpoint that projects off-screen
 * still yields coords (the line is viewport-clipped, not dropped). Fills the
 * (screen-X axis, screen-Y axis, depth) triple. Used by the 3D line primitive
 * (drawWorldLine -> r3d_submitLine) for cannon tracers and explosion sparks. */
void far r3d_worldPointToCameraFar(int relY, int relZ, int relX,
                                   long *baseX, long *camX, long *camY) {
    int16 *m = viewRotMatrix;
    *baseX = (imul16(m[6], relY) + imul16(m[3], relZ) + imul16(m[0], relX)) << 1;
    *camX = (imul16(m[7], relY) + imul16(m[4], relZ) + imul16(m[1], relX)) << 1;
    *camY = (imul16(m[8], relY) + imul16(m[5], relZ) + imul16(m[2], relX)) << 1;
}

/* findVisiblePlanesFar: rotate the object origin on the
 * modelStreamPtr stream (used by the tac-map nearest-tile path). */
int far findVisiblePlanesFar(void) {
    unsigned char far *p = (unsigned char far *)modelStreamPtr;
    findVisiblePlanes(objTransform[0], objRelY, objRelX, &p);
    modelStreamPtr = (char far *)p;
    return 0;
}

/* transformAndCullObjectFar: cdecl entry (relX, relY, relZ). */
int far transformAndCullObjectFar(int relX, int relY, int relZ) {
    return transformAndCullObject(relY, relZ, relX);
}

/* multiplyMatrix3x3Far: cdecl entry. matA/matB are pointers to
 * 9-element matrices. */
int far multiplyMatrix3x3Far(const int16 *matA, const int16 *matB, int16 *result) {
    multiplyMatrix3x3(matA, matB, result);
    return 0;
}

/* Draw one depth-sorted scene object (the original renderSortedListFar loop body,
 * factored so the object list and the 3D line list can be merge-walked). */
static void drawSortedObject(struct QueuedObject *r) {
    modelStreamPtr = r->model;
    objRelX = r->relX;
    objRelY = r->relY;
    objTransform[0] = r->transform[0];
    objTransform[1] = r->transform[1];
    objTransform[2] = r->transform[2];
    objTransform[3] = r->transform[3];
    g_camBaseX = r->baseX;
    camTransXLo = r->camXLo;
    camTransXHi = r->camXHi;
    camTransYLo = r->camYLo;
    camTransYHi = r->camYHi;
    g_shadowDraw = r->shadow;
    drawSceneObject();
    g_shadowDraw = 0;
}

/* Draw one depth-sorted 3D line segment: project both camera-space endpoints
 * (near-clipping the one behind the eye against the front one, exactly like a
 * model edge) and rasterize the clipped line — the same drawClipLineGlobal the
 * model "line" primitive uses. Colour is the raw palette index. */
static void drawSortedLine(struct LineRec *ln) {
    struct EdgeRec rec;
    int dA, dB;
    long x1, y1, x2, y2;

    /* Index the vertex arrays directly — VCAMX/VCAMY take a BYTE offset
     * (vtx*4), so VCAMX(1) would alias vertex 0 and leave vertex 1 holding the
     * previous model's stale numerators. */
    vtxCamX[0] = (int32)ln->baseXA;
    vtxCamY[0] = (int32)ln->camXA;
    setVtxDepth(0, (int32)ln->camYA);
    vtxCamX[1] = (int32)ln->baseXB;
    vtxCamY[1] = (int32)ln->camXB;
    setVtxDepth(1, (int32)ln->camYB);
    dA = vtxScratch.vproj.in[0].div;
    dB = vtxScratch.vproj.in[1].div;
    if (dA < 1 && dB < 1) return; /* whole segment behind the near plane */

    /* Projected coords are 32-bit and can be far outside the screen (an endpoint
     * just in front of the near plane projects huge) — carry the full value into
     * the 32-bit rect clip like projectModelEdges does; truncating to int16 first
     * would alias off-screen endpoints back into view as bogus screen-crossing
     * lines. */
    rec.flags = 0;
    if (dA >= 1) {
        projectVertexToScreen(0);
        x1 = vtxScratch.vproj.x.v[0];
        y1 = vtxScratch.vproj.y.v[0];
    } else {
        cutAtNearPlane(&rec, 0, 1); /* clip A against B -> NEAR_CUT_VTX -> rec.x1/y1 */
        x1 = JOIN32(rec.x1, rec.x1h);
        y1 = JOIN32(rec.y1, rec.y1h);
    }
    if (dB >= 1) {
        projectVertexToScreen(1);
        x2 = vtxScratch.vproj.x.v[1];
        y2 = vtxScratch.vproj.y.v[1];
    } else {
        cutAtNearPlane(&rec, 1, 0);
        x2 = JOIN32(rec.x1, rec.x1h);
        y2 = JOIN32(rec.y1, rec.y1h);
    }
    rec.x1 = (int16)x1;
    rec.x1h = HI16(x1);
    rec.y1 = (int16)y1;
    rec.y1h = HI16(y1);
    rec.x2 = (int16)x2;
    rec.x2h = HI16(x2);
    rec.y2 = (int16)y2;
    rec.y2h = HI16(y2);
    rec.flags = 0;
    clipLineSegment(&rec);
    if (rec.flags & EDGE_HIDDEN) return; /* fully outside the viewport */

    gfx_setColor((unsigned char)ln->color);
    lineX1 = rec.x1;
    lineY1 = rec.y1;
    lineX2 = rec.x2;
    lineY2 = rec.y2;
    drawClipLineGlobal();
}

/* Queue a camera-space 3D line into the depth-sorted line list (farthest first,
 * same insertion order as queueObject). */
static void insertSortedLine(long baseXA, long camXA, long camYA,
                             long baseXB, long camXB, long camYB, int color) {
    int slot, i, pos, dLo, dHi;
    long depth;
    struct LineRec *r;

    if (g_sortedLineCount >= MAX_SORTED_LINES) {
        slot = g_lineList[0];
        for (i = 0; i < MAX_SORTED_LINES - 1; i++) g_lineList[i] = g_lineList[i + 1];
        g_sortedLineCount--;
    } else {
        slot = g_sortedLineCount;
    }

    /* Sort key = midpoint depth, normalized to the object queue's common scale
     * (the curLod-1 shift drawWorldObject uses for these effects: >>6). */
    depth = lshr_s((camYA >> 1) + (camYB >> 1), 6);
    dLo = (int16)depth;
    dHi = HI16(depth);

    r = &g_lineRecs[slot];
    r->depthLo = (int16)dLo;
    r->depthHi = (int16)dHi;
    r->baseXA = baseXA;
    r->camXA = camXA;
    r->camYA = camYA;
    r->baseXB = baseXB;
    r->camXB = camXB;
    r->camYB = camYB;
    r->color = (int16)color;

    pos = g_sortedLineCount;
    while (pos > 0) {
        struct LineRec *e = &g_lineRecs[g_lineList[pos - 1]];
        if (dHi > e->depthHi) {
            pos--;
            continue;
        }
        if (dHi < e->depthHi) break;
        if ((uint16)dLo > (uint16)e->depthLo) {
            pos--;
            continue;
        }
        break;
    }
    for (i = g_sortedLineCount; i > pos; i--) g_lineList[i] = g_lineList[i - 1];
    g_lineList[pos] = slot;
    g_sortedLineCount++;
}

void far r3d_submitLineFar(long baseXA, long camXA, long camYA,
                           long baseXB, long camXB, long camYB, int color) {
    insertSortedLine(baseXA, camXA, camYA, baseXB, camXB, camYB, color);
}

/* ===================================================================== */
/* renderSortedListFar: dispatch the depth-sorted scene                     */
/* objects farthest first (painter's order); the 3D line list (tracers /    */
/* explosion sparks) is merge-walked in the same order so lines occlude and  */
/* are occluded by scene geometry.                                           */
/* ===================================================================== */
int far renderSortedListFar(void) {
    int i = 0, j = 0;
    int no = sortedObjCount, nl = g_sortedLineCount;

    while (i < no || j < nl) {
        int drawObj;
        if (j >= nl) {
            drawObj = 1;
        } else if (i >= no) {
            drawObj = 0;
        } else {
            struct QueuedObject *o = &queue[queueOrder[i]];
            struct LineRec *l = &g_lineRecs[g_lineList[j]];
            if (o->depthHi != l->depthHi)
                drawObj = o->depthHi > l->depthHi;
            else
                drawObj = (uint16)o->depthLo >= (uint16)l->depthLo;
        }
        if (drawObj)
            drawSortedObject(&queue[queueOrder[i++]]);
        else
            drawSortedLine(&g_lineRecs[g_lineList[j++]]);
    }
    sortedObjCount = 0;
    g_sortedLineCount = 0;
    return 0;
}
