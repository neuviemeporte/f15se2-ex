/* Display-list -> Mesh decoder.
 *
 * Parses the raw DOS display-list byte stream (the format the software
 * rasterizer walks every frame in eg3drast.c) into the structured geometry in
 * r3dmesh.h. The byte layout, distilled from the rasterizer:
 *
 *   model := renderModeByte , lodChain
 *   lodChain := { lodHeader , lodBody }* , terminalBody     ; headers have 0x80
 *   lodHeader := (0x80|bits) , skipOffsetLo , skipOffsetHi  ; next header = p+skip
 *   lodBody := [storeXformByte(0x60)] , opcodeByte , ...
 *
 *   opcodeByte & 0x3f == 0x3f  -> POINT   : color (2 bytes total from opcode)
 *   opcodeByte & 0x3f == 0x3e  -> EDGERUN : 2 skip, count, count*ref
 *   otherwise                  -> MODEL   : low 5 bits = face-normal count
 *
 *   MODEL := normalCount(low5 of opcode) , normalCount*{nx,ny,nz,thr int16}
 *            , vertexSection , edgeSection , primitiveSection
 *   vertexSection := al ; if al&0x80 -> (al&0x7f) shared verts [mask, refByte]
 *                         elif al&0x7f -> that many explicit verts [mask, x,y,z]
 *   edgeSection := count , count*[mask, va, vb]
 *   primitiveSection := n ; n==0 none ; n!=0xff -> n commands
 *                          ; n==0xff -> reordered grouped commands (RLE path)
 *   command := opc ; (opc&3)==1 -> face [countByte, count*edgeIdx, color]
 *                    else        -> line [mask, edgeIdx, color]
 *
 * `mask` is 2 bytes, or 4 when the face-normal count exceeds 16 (the original's
 * modelWidePlaneMasks). Command byte-lengths are fully determined by the opcode +
 * wide flag, independent of visibility.
 *
 * Note: the LOD skip offset is SIGNED and points to a sibling header (often far
 * forward, or backward to a shared coarse LOD) -- it is NOT the body length, so
 * a body can be followed by an unread padding byte before the next header. The
 * decoder extracts the finest LOD (descend-only) and the self-test anchors the
 * body end on the next header / shape boundary rather than the skip offset.
 */
#include "r3dmesh.h"
#include "egdata.h"
#include "egtypes.h"
#include "log.h"

#include <stdlib.h>
#include <string.h>

/* Decode one primitive command (filled face or line), advancing *pp. Extracts
 * geometry into *out (clamped to capacity) and always consumes the exact byte
 * length the rasterizer would. Returns 0, or -1 on a bounds error. */
static int decodePrimitiveCommand(const uint8 **pp, const uint8 *limit,
                                  int wide, MeshLod *out) {
    const uint8 *p = *pp;
    if (p >= limit) return -1;
    int opc = *p++;
    if ((opc & 3) == 1) { /* filled face */
        if (p >= limit) return -1;
        int countByte = *p++;
        if (p + countByte + 1 > limit) return -1;
        if (out->nFaces < R3DMESH_MAX_FACES) {
            MeshFace *f = &out->faces[out->nFaces++];
            int store = countByte < R3DMESH_MAX_FACE_EDGES ? countByte
                                                           : R3DMESH_MAX_FACE_EDGES;
            f->nEdges = (uint8)store;
            for (int i = 0; i < store; i++) f->edge[i] = p[i];
            f->colorByte = p[countByte];
            f->cullNormal = (uint8)(((opc >> 3) & 0xf) | ((opc & 0x80) ? 16 : 0));
        }
        p += countByte + 1;
    } else { /* line */
        int maskBytes = wide ? 4 : 2;
        if (p + maskBytes + 2 > limit) return -1;
        uint32 mask = wide ? (uint32)rdU16(p) | ((uint32)rdU16(p + 2) << 16)
                           : (uint32)rdU16(p);
        p += maskBytes;
        if (out->nLines < R3DMESH_MAX_LINES) {
            MeshLine *l = &out->lines[out->nLines++];
            l->edge = p[0];
            l->colorByte = p[1];
            l->visMask = mask;
        }
        p += 2;
    }
    *pp = p;
    return 0;
}

int r3dmesh_decodeLod(const uint8 *body, const uint8 *limit,
                      const MeshVtxPools *pools, MeshLod *out) {
    const uint8 *p = body;
    memset(out, 0, sizeof *out);
    out->gateDistance = -1;

    /* storeObjTransform opcode (both 0x40 and 0x20 set) consumes one byte before
     * the real opcode; its only effect is a runtime spin-angle write — no
     * geometry, but the byte must be skipped. */
    if (p < limit && (p[0] & 0x60) == 0x60) p++;

    if (p >= limit) return -1;
    int opByte = p[0];
    int form = opByte & 0x3f;
    out->sortFlag = (opByte & 0x40) ? 1 : 0;

    if (form == 0x3f) { /* POINT */
        out->form = MESH_FORM_POINT;
        if (p + 2 > limit) return -1;
        out->pointColor = p[1];
        p += 2;
        out->consumed = (int)(p - body);
        return out->consumed;
    }
    if (form == 0x3e) { /* EDGERUN */
        out->form = MESH_FORM_EDGERUN;
        if (p + 3 > limit) return -1;
        int count = p[2];
        const uint8 *refs = p + 3;
        if (refs + count > limit) return -1;
        int store = count < R3DMESH_MAX_RUNREFS ? count : R3DMESH_MAX_RUNREFS;
        for (int i = 0; i < store; i++) out->runRefs[i] = refs[i];
        out->nRunRefs = store;
        p = refs + count;
        out->consumed = (int)(p - body);
        return out->consumed;
    }

    /* MODEL */
    out->form = MESH_FORM_MODEL;
    int nNormals = (*p++) & 0x1f;
    int wide = nNormals > 16;
    int maskBytes = wide ? 4 : 2;
    for (int i = 0; i < nNormals; i++) {
        if (p + 8 > limit) return -1;
        if (i < R3DMESH_MAX_NORMALS) {
            out->normals[i].nx = rdI16(p);
            out->normals[i].ny = rdI16(p + 2);
            out->normals[i].nz = rdI16(p + 4);
            out->normals[i].threshold = rdI16(p + 6);
        }
        p += 8;
    }
    out->nNormals = nNormals < R3DMESH_MAX_NORMALS ? nNormals : R3DMESH_MAX_NORMALS;

    /* vertices */
    if (p >= limit) return -1;
    int al = *p++;
    if (al & 0x80) { /* shared / indexed pool */
        int count = al & 0x7f;
        out->explicitVerts = 0;
        for (int i = 0; i < count; i++) {
            if (p + maskBytes + 1 > limit) return -1;
            p += maskBytes; /* visibility mask (geometry-irrelevant) */
            int ref = *p++;
            if (i < R3DMESH_MAX_VERTS) {
                if (pools && pools->idxX && ref < pools->nRefs) {
                    int ix = pools->idxX[ref], iy = pools->idxY[ref], iz = pools->idxZ[ref];
                    out->verts[i].x = (ix < pools->nX) ? pools->coordX[ix] : 0;
                    out->verts[i].y = (iy < pools->nY) ? pools->coordY[iy] : 0;
                    out->verts[i].z = (iz < pools->nZ) ? pools->coordZ[iz] : 0;
                } else {
                    out->verts[i].x = out->verts[i].y = out->verts[i].z = 0;
                }
            }
        }
        out->nVerts = count < R3DMESH_MAX_VERTS ? count : R3DMESH_MAX_VERTS;
    } else if (al & 0x7f) { /* explicit inline coords */
        int count = al & 0x7f;
        out->explicitVerts = 1;
        for (int i = 0; i < count; i++) {
            if (p + maskBytes + 6 > limit) return -1;
            p += maskBytes;
            if (i < R3DMESH_MAX_VERTS) {
                out->verts[i].x = rdI16(p);
                out->verts[i].y = rdI16(p + 2);
                out->verts[i].z = rdI16(p + 4);
            }
            p += 6;
        }
        out->nVerts = count < R3DMESH_MAX_VERTS ? count : R3DMESH_MAX_VERTS;
    }

    /* edges */
    if (p >= limit) return -1;
    int nEdges = *p++;
    for (int i = 0; i < nEdges; i++) {
        if (p + maskBytes + 2 > limit) return -1;
        uint32 mask = wide ? (uint32)rdU16(p) | ((uint32)rdU16(p + 2) << 16)
                           : (uint32)rdU16(p);
        p += maskBytes;
        if (i < R3DMESH_MAX_EDGES) {
            out->edges[i].va = p[0];
            out->edges[i].vb = p[1];
            out->edges[i].visMask = mask;
        }
        p += 2;
    }
    out->nEdges = nEdges < R3DMESH_MAX_EDGES ? nEdges : R3DMESH_MAX_EDGES;

    /* primitives */
    if (p >= limit) return -1;
    int cnt = *p++;
    if (cnt == 0) {
        out->consumed = (int)(p - body);
        return out->consumed;
    }
    if (cnt != 0xff) {
        for (int c = 0; c < cnt; c++) {
            if (decodePrimitiveCommand(&p, limit, wide, out) < 0) return -1;
        }
        out->consumed = (int)(p - body);
        return out->consumed;
    }

    /* 0xff: reordered grouped commands. Groups can share command runs, so this
     * may over-collect faces; harmless for a z-buffered GPU draw. The exact body
     * length is the farthest command end across all groups. */
    out->usedRle = 1;
    {
        const uint8 *q = p;    /* just past the 0xff byte */
        int groups = nNormals; /* modelPlaneCount in the original */
        const uint8 *coord = q + groups * 2 + 1;
        const uint8 *cnts = coord + groups * 2;
        const uint8 *dataBase = cnts + groups;
        const uint8 *maxEnd = dataBase;
        if (dataBase > limit) return -1;
        for (int g = 0; g < groups; g++) {
            int runCount = cnts[g];
            const uint8 *cp = dataBase + (uint16)rdU16(coord + g * 2);
            for (int r = 0; r < runCount; r++) {
                if (decodePrimitiveCommand(&cp, limit, wide, out) < 0) return -1;
            }
            if (cp > maxEnd) maxEnd = cp;
        }
        p = maxEnd;
    }
    out->consumed = (int)(p - body);
    return out->consumed;
}

int r3dmesh_decode(const uint8 *model, const uint8 *limit,
                   const MeshVtxPools *pools, const int16 *lodDistances,
                   Mesh *out) {
    const uint8 *p = model;
    out->nLods = 0;
    if (p >= limit) return -1;
    p++; /* render-mode byte */

    /* Descend the LOD chain to the finest level. Each header offers a near
     * branch (p+=3, descend = more detail) and a far branch (p+=signed skip,
     * to a sibling/shared header, possibly forward or backward). The finest LOD
     * is the near branch at every header, so we never follow a skip here -- which
     * sidesteps the signed/shared-skip graph entirely. The GPU backend uses the
     * finest LOD always. */
    int bits = -1;
    while (p < limit && (p[0] & 0x80)) {
        bits = p[0] & 7; /* innermost header's distance gate */
        p += 3;
    }
    if (p >= limit) return -1;

    MeshLod *lod = &out->lods[0];
    int consumed = r3dmesh_decodeLod(p, limit, pools, lod);
    if (consumed < 0) return -1;
    lod->gateDistance = (lodDistances && bits >= 0) ? lodDistances[bits] : -1;
    out->nLods = 1;
    return consumed;
}

/* ---- model checker ------------------------------------------------------ */

/* The renderers trust the stream: their limits are fixed arrays. */
enum {
    MAX_RENDER_MODE = 7,   /* curPaddingX/Y */
    MAX_MODEL_VERTS = 120, /* vtxCamX; its last slot is the near-clip vertex */
    MAX_MODEL_EDGES = 160, /* edge records in scratchBuf */
    MAX_LOD_DEPTH = 8
};

/* Reads that remember running past the end instead of doing it. */
struct ModelReader {
    const uint8 *p;
    const uint8 *end;
    bool ok;
};

static void skipBytes(ModelReader *r, int count) {
    if (r->end - r->p < count) {
        r->ok = false;
        r->p = r->end;
    } else {
        r->p += count;
    }
}

static int readByte(ModelReader *r) {
    const uint8 *at = r->p;
    skipBytes(r, 1);
    return r->ok ? *at : 0;
}

/* Reads `count` bytes that must all be below `bound`. */
static bool indicesBelow(ModelReader *r, int count, int bound) {
    while (count-- > 0) {
        if (readByte(r) >= bound) return false;
    }
    return r->ok;
}

static bool checkCommands(ModelReader *r, int count, int maskBytes, int nEdges) {
    while (count-- > 0) {
        if ((readByte(r) & 3) == 1) {
            const int edges = readByte(r);
            if (edges == 0 || edges > R3DMESH_MAX_FACE_EDGES) return false;
            if (!indicesBelow(r, edges, nEdges)) return false;
        } else {
            skipBytes(r, maskBytes);
            if (!indicesBelow(r, 1, nEdges)) return false;
        }
        skipBytes(r, 1); /* colour */
        if (!r->ok) return false;
    }
    return true;
}

/* The 0xff form: a tree giving the order of the command groups, then the offset and
 * length of each group. A group may be reached once, or the walk would not end. */
static bool checkCommandGroups(ModelReader *r, int groups, int maskBytes, int nEdges) {
    const uint8 *tree = r->p;
    const uint8 *offsets = tree + 1 + groups * 2;
    const uint8 *counts = offsets + groups * 2;
    const uint8 *data = counts + groups;
    uint8 pending[R3DMESH_MAX_NORMALS + 2];
    uint32 seen = 0;
    int nPending = 0;

    if (groups == 0) return true; /* draws nothing */
    skipBytes(r, 1 + groups * 5);
    if (!r->ok) return false;
    pending[nPending++] = tree[0];
    while (nPending > 0) {
        const int group = pending[--nPending];
        if (group >= groups || (seen >> group & 1)) return false;
        seen |= (uint32)1 << group;
        if (counts[group] == 0) return false;
        for (int side = 0; side < 2; side++) {
            const uint8 child = tree[1 + group * 2 + side];
            if (child != 0xff) pending[nPending++] = child;
        }
    }
    for (int group = 0; group < groups; group++) {
        const int offset = rdI16(offsets + group * 2);
        ModelReader commands = {data, r->end, true};
        if (offset < 0) return false;
        skipBytes(&commands, offset);
        if (!checkCommands(&commands, counts[group], maskBytes, nEdges)) return false;
    }
    return true;
}

static bool checkBody(ModelReader *r, int nRefs) {
    int op = readByte(r);
    if ((op & 0x60) == 0x60) op = readByte(r); /* spin marker */
    if ((op & 0x3f) == 0x3f) {
        skipBytes(r, 1);
        return r->ok;
    }
    if ((op & 0x3f) == 0x3e) {
        skipBytes(r, 1);
        const int points = readByte(r);
        return points != 0 && indicesBelow(r, points, nRefs);
    }

    const int nNormals = op & 0x1f;
    const int maskBytes = nNormals > 16 ? 4 : 2;
    skipBytes(r, nNormals * 8);

    const int vertexByte = readByte(r);
    const int nVerts = vertexByte & 0x7f;
    if (nVerts > MAX_MODEL_VERTS) return false;
    for (int i = 0; i < nVerts; i++) {
        skipBytes(r, maskBytes);
        if (vertexByte & 0x80) {
            if (!indicesBelow(r, 1, nRefs)) return false;
        } else {
            skipBytes(r, 6);
        }
    }

    const int nEdges = readByte(r);
    if (nEdges > MAX_MODEL_EDGES) return false;
    for (int i = 0; i < nEdges; i++) {
        skipBytes(r, maskBytes);
        if (!indicesBelow(r, 2, nVerts)) return false;
    }

    const int commands = readByte(r);
    if (!r->ok) return false;
    if (commands == 0xff) return checkCommandGroups(r, nNormals, maskBytes, nEdges);
    return checkCommands(r, commands, maskBytes, nEdges);
}

/* Both branches of every LOD header. The depth limit also catches a chain that
 * leads back to itself. */
static bool checkLods(const uint8 *data, int size, int pos, int nRefs, int depth) {
    if (pos < 0 || pos >= size) return false;
    if (!(data[pos] & 0x80)) {
        ModelReader r = {data + pos, data + size, true};
        return checkBody(&r, nRefs);
    }
    if (depth == MAX_LOD_DEPTH || size - pos < 3) return false;
    return checkLods(data, size, pos + 3, nRefs, depth + 1) &&
           checkLods(data, size, pos + rdI16(data + pos + 1), nRefs, depth + 1);
}

bool r3dmesh_check(const uint8 *data, int size, int offset, int nRefs) {
    return offset >= 0 && offset < size && data[offset] <= MAX_RENDER_MODE &&
           checkLods(data, size, offset + 1, nRefs, 0);
}

/* ---- game-pool binding + bounding size ---------------------------------- */

static Mesh s_meshScratch; /* large; keep off the stack */

void r3dmesh_gamePools(MeshVtxPools *pools) {
    pools->idxX = objectPointXSlots;
    pools->idxY = objectPointYSlots;
    pools->idxZ = objectPointZSlots;
    pools->coordX = pointVertPoolOfX;
    pools->coordY = pointVertPoolOfY;
    pools->coordZ = (const int16 *)pointVertPoolOfZ;
    pools->nRefs = (int)sharedVertexCount;
    pools->nX = (int)coordCountX;
    pools->nY = (int)coordCountY;
    pools->nZ = (int)coordCountZ;
}

int r3dmesh_boundRadius(const uint8 *model, const uint8 *limit) {
    MeshVtxPools pools;
    r3dmesh_gamePools(&pools);
    if (r3dmesh_decode(model, limit, &pools, NULL, &s_meshScratch) < 0) return 0;
    MeshLod *l = &s_meshScratch.lods[0];
    if (l->form != MESH_FORM_MODEL) return 0; /* point/edgerun: no polygon body */
    int r = 0;
    for (int v = 0; v < l->nVerts; v++) {
        int ax = abs(l->verts[v].x), ay = abs(l->verts[v].y), az = abs(l->verts[v].z);
        if (ax > r) r = ax;
        if (ay > r) r = ay;
        if (az > r) r = az;
    }
    return r; /* model-space half-extent (bounding-cube), max over x/y/z */
}

int r3dmesh_selfTest(void) {
    MeshVtxPools pools;
    r3dmesh_gamePools(&pools);

    const uint8 *base = (const uint8 *)world3dData;
    const uint8 *limit = base + AIRCRAFT_MODELS_OFFSET; /* main + appended photo models */
    int shapes = (int)regionShapeCount;

    int failed = 0, badIndex = 0, badAnchor = 0;
    int pointShapes = 0, edgerunShapes = 0, modelShapes = 0, rleShapes = 0;
    int totalVerts = 0, totalFaces = 0, totalLines = 0;

    for (int s = 0; s < shapes; s++) {
        const uint8 *model = base + regionShapeOffsets[s];
        if (model < base || model >= limit) {
            LogWarn(("r3dmesh: shape %d offset %u out of region (size %u)",
                     s, (unsigned)regionShapeOffsets[s], (unsigned)shapeDataSize));
            failed++;
            continue;
        }
        if (r3dmesh_decode(model, limit, &pools, lodDistances, &s_meshScratch) < 0) {
            LogWarn(("r3dmesh: shape %d (off %u) decode error", s, (unsigned)regionShapeOffsets[s]));
            failed++;
            continue;
        }
        MeshLod *l = &s_meshScratch.lods[0]; /* finest LOD */
        if (l->form == MESH_FORM_POINT)
            pointShapes++;
        else if (l->form == MESH_FORM_EDGERUN)
            edgerunShapes++;
        else
            modelShapes++;
        if (l->usedRle) rleShapes++;
        totalVerts += l->nVerts;
        totalFaces += l->nFaces;
        totalLines += l->nLines;

        /* Correctness: every topology reference must be in range. A misaligned
         * parse produces garbage indices, so this is a strong content check. */
        int idxOk = 1;
        for (int e = 0; e < l->nEdges; e++)
            if (l->edges[e].va >= l->nVerts || l->edges[e].vb >= l->nVerts) idxOk = 0;
        for (int f = 0; f < l->nFaces; f++)
            for (int k = 0; k < l->faces[f].nEdges; k++)
                if (l->faces[f].edge[k] >= l->nEdges) idxOk = 0;
        for (int ln = 0; ln < l->nLines; ln++)
            if (l->lines[ln].edge >= l->nEdges) idxOk = 0;
        if (!idxOk) {
            badIndex++;
            LogWarn(("r3dmesh: shape %d out-of-range index", s));
        }

        /* Structural anchor: the finest body must end where the renderer would
         * stop -- on the next LOD header (0x80) or the next shape's data. Shapes
         * are packed in one ascending offset sequence (main .3D3 models then the
         * appended photo/target models), so the next shape's offset is the body
         * boundary; allow up to 1 unread padding byte the renderer never touches.
         * The last shape has no following offset, so it's bounds-checked only. */
        const uint8 *bp = model + 1;
        while (bp < limit && (bp[0] & 0x80)) bp += 3; /* descend to body start */
        const uint8 *end = bp + l->consumed;
        int anchorOk;
        if (s + 1 < shapes && regionShapeOffsets[s + 1] > regionShapeOffsets[s]) {
            const uint8 *nextShape = base + regionShapeOffsets[s + 1];
            anchorOk = (end < limit && (end[0] & 0x80))             /* a LOD header */
                       || end == nextShape || end + 1 == nextShape; /* shape boundary (+pad) */
            if (!anchorOk)
                LogWarn(("r3dmesh: shape %d body end +%d off-anchor (next +%d)",
                         s, l->consumed, (int)(nextShape - bp)));
        } else {
            anchorOk = (end <= limit); /* last/shared shape: in-bounds */
        }
        if (!anchorOk) badAnchor++;
    }

    LogInfo(("r3dmesh self-test: %d shapes (model %d, point %d, edgerun %d, rle %d)",
             shapes, modelShapes, pointShapes, edgerunShapes, rleShapes));
    LogInfo(("  failures: decode %d, out-of-range %d, off-anchor %d",
             failed, badIndex, badAnchor));
    LogInfo(("  geometry totals: verts=%d faces=%d lines=%d",
             totalVerts, totalFaces, totalLines));
    return failed + badIndex + badAnchor;
}
