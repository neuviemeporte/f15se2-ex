// Runs the software renderer (eg3drast.c) on fixed input and compares everything it draws with
// the f15se2-re renderer: sine and matrices, culling, line and polygon clipping, the horizon,
// and scenes of queued models.
//
// Based on src/test/render.c of f15se2-re. The reference, goldens/render_reference.txt, has a
// checksum for each case. It comes from this same file, built against the C renderer of
// f15se2-re by update_render_reference.sh, NOT from the renderer that is tested here. After a
// failure, run both with --print and compare the text to see what was drawn differently.
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "egtypes.h"
#include "egcode.h"
#include "egdata.h"

#ifdef F15SE2_RE
#include "slot.h"
#define WORD_OF(variable) (variable).word
typedef int16 SlotInt;
int16 nightMode = 0;
int16 cockpitVisible = 0;
int16 objColorBase = 0;
char halfScaleRender = 0;
#else
#include "egmission.h"
#include "gfx.h"
#include "r2d.h"
#define WORD_OF(variable) (variable)
typedef int SlotInt;
uint8 halfScaleRender = 0;
int16 cullPaddingTableX[16] = {};
int16 cullPaddingTableY[32] = {};
char aRegn_xxx[] = "regn.xxx";
#endif

/* Variables that belong to files of the game that aren't linked */
uint8 dacSupported = 0;
int16 viewCenterX = 160;
int16 viewCenterY = 56;
uint8 extraScaleShift = 0;
size_t coordCountX = 0;
size_t coordCountY = 0;
size_t coordCountZ = 0;
size_t sharedVertexCount = 0;

/* ===================================================================== */
/* Output                                                                  */
/* ===================================================================== */

/* What each case of each test printed */
static std::vector<std::string> testOrder;
static std::map<std::string, std::vector<std::string>> results;
static std::vector<std::string> *cases;

static void beginTest(const char *name) {
    testOrder.push_back(name);
    cases = &results[name];
}

static void beginCase(void) {
    cases->emplace_back();
}

static void out(const char *format, ...) {
    char text[256];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    cases->back() += text;
}

static void label(const char *what) {
    out("%s", what);
}

static void printWords(const char *what, const int16 *values, int16 count) {
    label(what);
    while (count-- > 0) out(" %d", *values++);
    out("\n");
}

/* Instead of drawing, the graphics slots print their arguments */

void FAR CDECL gfx_drawLine(uint16 x1, uint16 y1, uint16 x2, uint16 y2) {
    label("line");
    out(" %d,%d %d,%d\n", (int16)x1, (int16)y1, (int16)x2, (int16)y2);
}

void FAR CDECL gfx_setColor(SlotInt color) {
    label("color");
    out(" %d\n", color);
}

/* Rows with the same span as the one above are only counted */
void FAR CDECL gfx_dirtyRect(int16 *spans, SlotInt top, SlotInt bottom) {
    int row, same = 0;
    const int16 *maxX = spans + 220;
    label("spans");
    out(" %d-%d:", top, bottom);
    if (top >= 0 && bottom < 220) {
        for (row = top; row <= bottom; row++) {
            if (row > top && spans[row] == spans[row - 1] && maxX[row] == maxX[row - 1]) {
                same++;
                continue;
            }
            if (same) out("*%d", same + 1);
            same = 0;
            out(" %d-%d", spans[row], maxX[row]);
        }
        if (same) out("*%d", same + 1);
    }
    out("\n");
}

#ifdef F15SE2_RE
void FAR CDECL gfx_setPage1() {}
void FAR CDECL gfx_setPageN(uint16) {}
void FAR CDECL gfx_nop22() {}

static void fillPolygonPoints(int16 count, int16 *points, int16 color) {
    fillPolygon(0, count, points, color);
}
#else
int r2d_vectorActive(void) { return 0; }
void r2d_submitPoly(const short *, int, int, int, int, int, int) {}
int FAR CDECL gfx_getBlitOffset() { return 0; }

/* As in eghudr.c, which needs the rest of the HUD */
int FAR drawClipLineGlobal(void) {
    if (clipLineToWindow())
        gfx_drawLine((uint16)lineX1, (uint16)lineY1, (uint16)lineX2, (uint16)lineY2);
    return 0;
}

static void fillPolygonPoints(int16 count, int16 *points, int16 color) {
    int intPoints[16];
    for (int i = 0; i < count * 2; i++) intPoints[i] = points[i];
    fillPolygon(count, intPoints, color);
}
#endif

/* ===================================================================== */
/* Input                                                                   */
/* ===================================================================== */

static uint32 randomState;

static uint16 randomWord(void) {
    randomState = randomState * 1103515245u + 12345;
    return (uint16)(randomState >> 16);
}

/* From -limit to limit */
static int16 randomAround(int16 limit) {
    return (int16)(randomWord() % (2 * (uint16)limit + 1)) - limit;
}

static int16 randomBelowLimit(int16 limit) {
    return (int16)(randomWord() % (uint16)limit);
}

/* In separate statements, as the order in which arguments are evaluated depends on the compiler */
static void randomRotation(int16 *matrix) {
    int16 yaw = (int16)randomWord();
    int16 pitch = (int16)randomWord();
    int16 roll = (int16)randomWord();
    buildRotationMatrixFar(matrix, yaw, pitch, roll);
}

/* Values where a calculation is likely to go wrong */
static const int16 edgeValues[] = {0, 1, -1, 2, 255, 256, -256, 0x3fff, 0x4000, -0x4000, -0x4001, 0x7ffe, 0x7fff, -0x7fff, -0x7fff - 1};
#define EDGE_VALUES (sizeof(edgeValues) / sizeof(edgeValues[0]))

/* Now and then an extreme value, else one near the window, or any */
static int16 randomCoordinate(void) {
    switch (randomBelowLimit(8)) {
    case 0:
        return edgeValues[randomBelowLimit(EDGE_VALUES)];
    case 1:
        return (int16)randomWord();
    case 2:
        return randomAround(5000);
    default:
        return randomAround(500);
    }
}

/* The windows of the cockpit view, the full screen and one of the small displays */
static void setWindow(int16 number) {
    static const int16 windows[3][2] = {{319, 111}, {319, 199}, {87, 63}};
    clipMaxX = windows[number][0];
    clipMaxY = windows[number][1];
    viewCenterX = (clipMaxX + 1) / 2;
    viewCenterY = (clipMaxY + 1) / 2;
}

/* ===================================================================== */
/* Calculations                                                            */
/* ===================================================================== */

static void testTrigonometry(void) {
    int16 i, angle, line[8];
    beginTest("sine");
    for (i = 0; i < 512; i++) {
        beginCase();
        /* all entries of the table, with different fractions */
        angle = (i << 7) + (i * 37 & 0x7f);
        line[0] = angle;
        line[1] = sine(angle);
        line[2] = cosine(angle);
        printWords("angle, sine, cosine", line, 3);
    }

    beginTest("multiply");
    for (i = 0; i < EDGE_VALUES * EDGE_VALUES; i++) {
        beginCase();
        line[0] = edgeValues[i / EDGE_VALUES];
        line[1] = edgeValues[i % EDGE_VALUES];
        line[2] = fixedMulQ15Round(line[0], line[1]);
        line[3] = randomWord();
        line[4] = randomWord();
        line[5] = fixedMulQ15Round(line[3], line[4]);
        printWords("a, b, product", line, 6);
    }
}

static void testMatrices(void) {
    int16 i, a[9], b[9], result[9], terms[4];
    beginTest("matrix");
    for (i = 0; i < 200; i++) {
        beginCase();
        if (i < 64) { /* quarter turns */
            buildRotationMatrixFar(a, i << 14, (i >> 2) << 14, (i >> 4) << 14);
        } else {
            randomRotation(a);
        }
        terms[0] = rotSinPitch;
        terms[1] = rotCosPitch;
        terms[2] = rotSinRoll;
        terms[3] = rotCosRoll;
        printWords("terms", terms, 4);
        printWords("matrix", a, 9);
        randomRotation(b);
        multiplyMatrix3x3Far(a, b, result);
        printWords("product", result, 9);
    }
}

static int16 paddingX[8] = {0, 10, 40, 90, 180, 360, 720, 1450};
static int16 paddingY[8] = {0, 8, 30, 70, 150, 300, 600, 1200};

static void testCulling(void) {
    int16 i, result, x, y, z;
    beginTest("cull");
    curPaddingX = paddingX;
    curPaddingY = paddingY;
    for (i = 0; i < 600; i++) {
        beginCase();
        randomRotation(viewRotMatrix);
        WORD_OF(objSizeClass) = randomBelowLimit(8);
        halfScaleRender = (char)(i & 1);
        cockpitVisible = i >> 1 & 1;
        x = randomAround(i < 300 ? 3000 : 32767);
        y = randomAround(3000);
        z = randomAround(3000);
        result = (int16)transformAndCullObjectFar(x, y, z);
        label("hidden");
        out(" %d", result);
        if (!result) out(" distance %d", objDistance);
        out("\n");
    }
    halfScaleRender = 0;
    cockpitVisible = 0;
}

/* ===================================================================== */
/* Clipping, polygons and the horizon                                      */
/* ===================================================================== */

static void randomLine(void) {
    lineX1 = randomCoordinate();
    lineY1 = randomCoordinate();
    lineX2 = randomCoordinate();
    lineY2 = randomCoordinate();
    label("from");
    out(" %d,%d %d,%d\n", lineX1, lineY1, lineX2, lineY2);
}

static void testLines(void) {
    int16 i;
    beginTest("line");
    for (i = 0; i < 1500; i++) {
        beginCase();
        setWindow(i % 3);
        randomLine();
        drawClipLineGlobal();
    }

    beginTest("edge");
    for (i = 0; i < 1500; i++) {
        beginCase();
        setWindow(i % 3);
        randomLine();
        resetScanlineSpans();
        clipAndRasterizeEdge();
        fillScanlineSpans();
    }
}

static void testPolygons(void) {
    int16 i, j, count, points[16];
    beginTest("polygon");
    for (i = 0; i < 300; i++) {
        beginCase();
        setWindow(i % 3);
        count = 3 + randomBelowLimit(6);
        for (j = 0; j < count * 2; j++) points[j] = i < 150 ? randomAround(400) : randomCoordinate();
        printWords("points", points, count * 2);
        fillPolygonPoints(count, points, i & 0xff);
    }
}

static void testHorizon(void) {
    int16 i, yaw, pitch, roll;
    beginTest("horizon");
    for (i = 0; i < 700; i++) {
        beginCase();
        setWindow(i % 3);
        if (i < 64) {
            /* exactly level or upright, and close to it */
            buildRotationMatrixFar(viewRotMatrix, 0, ((i & 7) - 4) * 0x300, ((i >> 3) << 13) + (i & 1));
        } else {
            yaw = (int16)randomWord();
            pitch = i & 1 ? (int16)randomWord() : randomAround(0x1000);
            roll = (int16)randomWord();
            buildRotationMatrixFar(viewRotMatrix, yaw, pitch, roll);
        }
        graphicsDetails = i % 5 % 3;
        extraScaleShift = (uint8)(randomBelowLimit(4) == 0 ? randomBelowLimit(4) : 0);
        halfScaleRender = (char)(randomBelowLimit(4) == 0);
        horizonGroundColor = (uint8)(i & 7);
        viewPosZ = randomWord();
        drawFlatHorizon(i & 15);
    }
    extraScaleShift = 0;
    halfScaleRender = 0;
    horizonGroundColor = 6;
}

/* ===================================================================== */
/* Models                                                                  */
/* ===================================================================== */

/*
 * A model starts with its size and the levels of detail. Then come the planes of its faces, the vertices, the edges
 * and the display list, see transformVertices, projectModelEdges and drawDisplayList in eg3drast.c.
 */
static uint8 modelBytes[4096];
static uint8 *modelEnd;

static void putByte(int16 value) {
    *modelEnd++ = (uint8)value;
}

static void putWord(int16 value) {
    putByte(value);
    putByte(value >> 8);
}

/* The planes that something belongs to. Above 16 planes the mask has 32 bits. */
static int16 planeCount;

static void putMask(uint32 mask) {
    putWord((int16)mask);
    if (planeCount > 16) putWord((int16)(mask >> 16));
}

#define SHARED_VERTICES 0x80
#define LOD_ENTRY 0x80
#define NO_NODE 0xff
#define DISPLAY_TREE 0xff

/* Corner n of a box has the x, y and z of side bit 0, 1 and 2 of n. Plane n is that of axis n / 2, on side n & 1. */
#define PLANE_OF(axis, side) (firstPlane + (axis) * 2 + (side))

/* A box, as a list or a tree of faces. The faces have a hole: a line instead, on one edge. */
static void putBox(int16 sizeX, int16 sizeY, int16 sizeZ, int16 firstPlane, int16 withTree, int16 shared, int16 flags) {
    int16 i, j, axis, side, edgeCount = 0;
    int16 edgeOf[8][3]; /* the edge from a corner along an axis */
    int16 size[3];
    int16 normal[3];
    int16 offsets[32];
    uint8 *offsetTable, *start;

    size[0] = sizeX;
    size[1] = sizeY;
    size[2] = sizeZ;
    planeCount = firstPlane + 6;
    putByte(planeCount | flags);
    for (i = 0; i < planeCount; i++) {
        normal[0] = normal[1] = normal[2] = 0;
        if (i < firstPlane) {
            /* a plane that nothing uses, but that is counted: visible or not */
            normal[i % 3] = 100 - i * 9;
            for (j = 0; j < 3; j++) putWord(normal[j]);
            putWord(50);
        } else {
            axis = (i - firstPlane) / 2;
            j = size[axis] > 127 ? 16 : 256;
            putWord(axis == 0 ? (i & 1) == (firstPlane & 1) ? -j : j : 0);
            putWord(axis == 1 ? (i & 1) == (firstPlane & 1) ? -j : j : 0);
            putWord(axis == 2 ? (i & 1) == (firstPlane & 1) ? -j : j : 0);
            putWord(size[axis] * j);
        }
    }

    putByte(8 | (shared ? SHARED_VERTICES : 0));
    for (i = 0; i < 8; i++) {
        putMask((1L << PLANE_OF(0, i & 1)) | (1L << PLANE_OF(1, i >> 1 & 1)) | (1L << PLANE_OF(2, i >> 2 & 1)));
        if (shared) {
            putByte(i + shared - 1);
        } else {
            for (axis = 0; axis < 3; axis++) putWord(i >> axis & 1 ? size[axis] : -size[axis]);
        }
    }

    putByte(12);
    for (axis = 0; axis < 3; axis++) {
        for (i = 0; i < 8; i++) {
            uint32 mask = 0;
            if (i >> axis & 1) continue;
            for (j = 0; j < 3; j++) {
                if (j != axis) mask |= 1L << PLANE_OF(j, i >> j & 1);
            }
            putMask(mask);
            putByte(i);
            putByte(i | 1 << axis);
            edgeOf[i][axis] = edgeOf[i | 1 << axis][axis] = edgeCount++;
        }
    }

    offsetTable = 0;
    if (withTree) {
        putByte(DISPLAY_TREE);
        putByte(firstPlane + 2); /* the root, with nodes on both sides */
        for (i = 0; i < planeCount; i++) {
            int16 front = NO_NODE, behind = NO_NODE;
            if (i == firstPlane + 2) {
                front = firstPlane;
                behind = firstPlane + 3;
            } else if (i == firstPlane || i == firstPlane + 3) {
                behind = i + 1;
            } else if (i == firstPlane + 4) {
                front = i + 1;
            }
            putByte(front);
            putByte(behind);
        }
        offsetTable = modelEnd;
        modelEnd += planeCount * 2;
        for (i = 0; i < planeCount; i++) putByte(i < firstPlane ? 0 : 2);
    } else {
        putByte(12);
    }

    start = modelEnd;
    for (i = 0; i < planeCount; i++) offsets[i] = 0;
    for (axis = 0; axis < 3; axis++) {
        int16 u = (axis + 1) % 3, v = (axis + 2) % 3;
        for (side = 0; side < 2; side++) {
            int16 corner = side << axis;
            offsets[PLANE_OF(axis, side)] = (int16)(modelEnd - start);
            putByte(1 | PLANE_OF(axis, side) << 3);
            putByte(4);
            putByte(edgeOf[corner][u]);
            putByte(edgeOf[corner | 1 << u][v]);
            putByte(edgeOf[corner | 1 << v][u]);
            putByte(edgeOf[corner][v]);
            /* one of the faces is not drawn */
            putByte(sizeX == 33 && axis == 1 ? 0xff : axis * 2 + side + 1);
            /* and a line on it */
            putByte(0);
            putMask(1L << PLANE_OF(axis, side));
            putByte(edgeOf[corner][u]);
            putByte(8 + axis);
        }
    }
    if (offsetTable) {
        for (i = 0; i < planeCount; i++) {
            offsetTable[i * 2] = (uint8)offsets[i];
            offsetTable[i * 2 + 1] = (uint8)(offsets[i] >> 8);
        }
    }
}

/* Where each of the models starts */
#define MODEL_COUNT 13
static uint8 *models[MODEL_COUNT];

static void startModel(int16 number, int16 sizeClass) {
    models[number] = modelEnd;
    putByte(sizeClass);
}

static void buildModels(void) {
    uint8 *lodStart;
    int16 i;
    modelEnd = modelBytes;

    startModel(0, 2);
    putBox(50, 50, 50, 0, 0, 0, MODELF_RAISED);
    startModel(1, 3);
    putBox(100, 40, 20, 0, 1, 0, MODELF_RAISED);
    startModel(2, 3); /* with a wide mask */
    putBox(33, 100, 60, 14, 0, 0, MODELF_RAISED);
    startModel(3, 4);
    putBox(120, 120, 10, 20, 1, 0, MODELF_RAISED);
    startModel(4, 3); /* on the ground */
    putBox(90, 90, 5, 0, 0, 0, 0);
    startModel(5, 1); /* shared vertices */
    putBox(80, 80, 80, 0, 0, 1, MODELF_RAISED);
    startModel(6, 2);
    putBox(60, 40, 90, 16, 1, 9, MODELF_RAISED);

    startModel(7, 1); /* two levels of detail: a box, and a point further away */
    lodStart = modelEnd;
    putByte(LOD_ENTRY | 2);
    putWord(0);
    putBox(30, 60, 60, 0, 0, 0, MODELF_RAISED);
    lodStart[1] = (uint8)(modelEnd - lodStart);
    lodStart[2] = (uint8)((modelEnd - lodStart) >> 8);
    putByte(MODELTYPE_POINT); /* no MODELF_RAISED, together those are a model that spins */
    putByte(11);

    startModel(8, 0); /* a point on the ground */
    putByte(MODELTYPE_POINT);
    putByte(5);
    startModel(9, 3);
    putByte(MODELTYPE_POINT_CLOUD);
    putByte(0);
    putByte(20);
    for (i = 0; i < 20; i++) putByte(i);

    /* the ones that spin: 0x60 and the axis, then the type of the model */
    startModel(10, 2);
    putByte(0x61);
    putBox(70, 10, 30, 0, 0, 0, MODELF_RAISED);
    startModel(11, 2);
    putByte(0x63);
    putBox(20, 100, 20, 0, 1, 0, MODELF_RAISED);

    startModel(12, 5); /* so large that parts of it are far to the side of a viewer next to it */
    putBox(1500, 900, 700, 0, 0, 0, MODELF_RAISED);

    if (modelEnd > modelBytes + sizeof(modelBytes)) {
        out("modelBytes is too small\n");
    }
}

/* The shared vertices: 16 for the corners of two boxes, and some more for the points */
#define POOL_VERTICES 20
#define POOL_COORDS 8
static void buildVertexPool(void) {
    static const int16 values[POOL_COORDS] = {-80, 80, -60, 60, 0, 300, -200, 150};
    int16 i;
    for (i = 0; i < POOL_COORDS; i++) {
        pointVertPoolOfX[i] = values[i];
        ((int16 *)pointVertPoolOfY)[i] = values[i];
        ((int16 *)pointVertPoolOfZ)[i] = values[i];
    }
    for (i = 0; i < POOL_VERTICES; i++) {
        objectPointXSlots[i] = (uint8)(i < 8 ? i & 1 : i < 16 ? 2 + (i & 1)
                                                              : i - 12);
        objectPointYSlots[i] = (uint8)(i < 8 ? i >> 1 & 1 : i < 16 ? 2 + (i >> 1 & 1)
                                                                   : 19 - i);
        objectPointZSlots[i] = (uint8)(i < 8 ? i >> 2 & 1 : i < 16 ? 2 + (i >> 2 & 1)
                                                                   : i & 7);
    }
    coordCountX = coordCountY = coordCountZ = POOL_COORDS;
    sharedVertexCount = POOL_VERTICES;
}

/* Random objects in front of the camera, with every setting that the game changes. minDepth below 0 puts the viewer
 * between them. */
static void testScenes(const char *name, int16 scenes, int16 objects, int16 nearest, int16 farthest) {
    int16 i, j, number, distance, yaw, pitch, roll, view[9], away[3];
    beginTest(name);
    curPaddingX = paddingX;
    curPaddingY = paddingY;
    for (i = 0; i < scenes; i++) {
        beginCase();
        setWindow(i % 3);
        graphicsDetails = randomBelowLimit(3);
        mapDetailLevel = randomBelowLimit(5);
        dacSupported = (uint8)(i & 1);
        cockpitVisible = i >> 1 & 1;
        halfScaleRender = (char)(randomBelowLimit(4) == 0);
        extraScaleShift = (uint8)(randomBelowLimit(4) == 0 ? randomBelowLimit(4) : 0);
        skipSharedVertices = (uint8)(randomBelowLimit(3) == 0);
        objColorBase = randomBelowLimit(8) == 0 ? 0x400 : 0;
        spinAngle = randomWord();
        WORD_OF(insideObjectCount) = 0;
        viewPosX = randomAround(8000);
        viewPosY = randomAround(8000);
        viewPosZ = i % 7 == 0 ? 0 : randomBelowLimit(600);
        yaw = (int16)randomWord();
        pitch = i & 1 ? randomAround(0x800) : (int16)randomWord();
        roll = i & 2 ? 0 : (int16)randomWord();
        buildRotationMatrixFar(viewRotMatrix, yaw, pitch, roll);
        memcpy(view, viewRotMatrix, sizeof(view));
        if (!skipSharedVertices) rotateSharedVerticesFar();

        for (j = 0; j < objects; j++) {
            /* somewhere along the direction of the view, in the order x, z, y */
            distance = nearest + randomBelowLimit(farthest - nearest);
            away[0] = (int16)((int32)view[2] * distance >> 15) + randomAround(distance / 4 + 20);
            away[1] = (int16)((int32)view[5] * distance >> 15) + randomAround(distance / 4 + 20);
            away[2] = (int16)((int32)view[8] * distance >> 15) + randomAround(distance / 4 + 20);
            number = randomBelowLimit(MODEL_COUNT);
            if (number == 4 || number == 8) away[1] = -viewPosZ;
            yaw = j % 3 == 0 ? 0 : (int16)randomWord();
            pitch = j % 3 == 1 ? (int16)randomWord() : 0;
            roll = j % 5 == 2 ? (int16)randomWord() : 0;
            drawOrQueueObject((char FAR *)models[number], yaw, pitch, roll,
                              viewPosX + away[0], viewPosY + away[2], viewPosZ + away[1]);
        }
        if (i % 4 == 0) {
            /* two in the same place: the order in the queue decides */
            for (j = 0; j < 3; j++) {
                drawOrQueueObject((char FAR *)models[j], 0, 0, 0, viewPosX + away[0], viewPosY + away[2], viewPosZ + away[1]);
            }
        }
        label("queued");
        out(" %d\n", sortedObjCount);
        renderSortedListFar();
        label("inside");
        out(" %d\n", WORD_OF(insideObjectCount));
    }
    graphicsDetails = 2;
    dacSupported = 0;
    halfScaleRender = 0;
    extraScaleShift = 0;
    skipSharedVertices = 0;
    objColorBase = 0;
}

/* At which distance a model changes to the next level of detail */
static void testLod(void) {
    int16 i;
    beginTest("lod");
    for (i = 0; i < 24; i++) {
        beginCase();
        extraScaleShift = (uint8)(i / 8);
        objDistance = (512 - 4 + (i & 7)) << extraScaleShift;
        modelStreamPtr = (char FAR *)(models[7] + 1);
        advanceModelPointerLod();
        label("skipped");
        out(" %d\n", (int16)(modelStreamPtr - (char FAR *)models[7]));
    }
    extraScaleShift = 0;
}

/* The way that the map draws models, see drawMapTileObject(): it projects the vertices itself */
static void testMapModels(void) {
    static const int16 number[7] = {0, 1, 2, 3, 4, 10, 11};
    int16 i, vtx, maskSize, planes[2];
    beginTest("map");
    objHasRotation = 0;
    objShade = 0;
    WORD_OF(objSizeClass) = 0;
    for (i = 0; i < 280; i++) {
        beginCase();
        setWindow(i % 3);
        modelStreamPtr = (char FAR *)(models[number[i % 7]] + (i % 7 < 5 ? 1 : 2));
        objRelX = randomAround(600);
        objRelY = randomAround(600);
        objTransform[0] = randomAround(600);
        findVisiblePlanesFar();
        planes[0] = visiblePlanesLo;
        planes[1] = visiblePlanesHi;
        printWords("planes", planes, 2);

        maskSize = modelWidePlaneMasks ? 4 : 2;
        for (vtx = 0; vtx < 8; vtx++) {
            vtxScratch.vproj.in[vtx].div = 1000;
            vtxScratch.vproj.x.v[vtx] = viewCenterX + randomAround(i < 140 ? 100 : 800);
            vtxScratch.vproj.y.v[vtx] = viewCenterY + randomAround(i < 140 ? 100 : 800);
            if (i >= 210) vtxScratch.vproj.x.v[vtx] *= 1000L;
        }
        modelStreamPtr += 1 + 8 * (maskSize + 6);
        projectModelEdgesFar();
        drawModelDisplayList();
    }
}

/* ===================================================================== */
/* Comparison                                                              */
/* ===================================================================== */

static unsigned checksum(const std::string &text) {
    uint32 hash = 2166136261u;
    for (char c : text) hash = (hash ^ (uint8)c) * 16777619u;
    return hash;
}

static bool writeReference(const char *path) {
    FILE *file = fopen(path, "wb");
    if (!file) return false;
    for (const std::string &name : testOrder) {
        const std::vector<std::string> &list = results[name];
        for (size_t i = 0; i < list.size(); i++) {
            if (i % 10 == 0) fprintf(file, "%s%s %u", i ? "\n" : "", name.c_str(), (unsigned)i + 1);
            fprintf(file, " %08x", checksum(list[i]));
        }
        fprintf(file, "\n");
    }
    return fclose(file) == 0;
}

static bool readReference(const char *path, std::map<std::string, std::vector<unsigned>> &reference) {
    char line[256], name[32];
    unsigned first, value;
    int used, length;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    while (fgets(line, sizeof(line), file)) {
        if (sscanf(line, "%31s %u%n", name, &first, &used) != 2) continue;
        for (const char *p = line + used; sscanf(p, " %x%n", &value, &length) == 1; p += length)
            reference[name].push_back(value);
    }
    fclose(file);
    return true;
}

static int compareWithReference(const char *path) {
    std::map<std::string, std::vector<unsigned>> reference;
    int failed = 0;
    if (!readReference(path, reference)) {
        fprintf(stderr, "can't read %s\n", path);
        return 1;
    }
    for (const std::string &name : testOrder) {
        const std::vector<std::string> &list = results[name];
        const std::vector<unsigned> &expected = reference[name];
        int different = 0;
        if (list.size() != expected.size()) {
            fprintf(stderr, "%s: %u cases, but %u in the reference\n", name.c_str(), (unsigned)list.size(),
                    (unsigned)expected.size());
            failed = 1;
            continue;
        }
        for (size_t i = 0; i < list.size(); i++) {
            if (checksum(list[i]) == expected[i]) continue;
            if (different++ == 0) fprintf(stderr, "%s %u differs:\n%s", name.c_str(), (unsigned)i + 1, list[i].c_str());
        }
        if (different) {
            fprintf(stderr, "%s: %d of %u cases differ from f15se2-re\n", name.c_str(), different, (unsigned)list.size());
            failed = 1;
        }
    }
    return failed;
}

int main(int argc, char **argv) {
    randomState = 1;
    testTrigonometry();
    testMatrices();
    testCulling();
    testLines();
    testPolygons();
    testHorizon();
    buildModels();
    buildVertexPool();
    testScenes("far", 150, 6, 200, 4000);
    testScenes("near", 250, 6, 20, 400);
    testScenes("inside", 150, 4, -100, 100);
    testLod();
    testMapModels();
    testScenes("crowd", 10, 60, 200, 6000);

    if (argc == 2 && !strcmp(argv[1], "--print")) {
        for (const std::string &name : testOrder)
            for (size_t i = 0; i < results[name].size(); i++)
                printf("%s %u\n%s", name.c_str(), (unsigned)i + 1, results[name][i].c_str());
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "--write")) return writeReference(argv[2]) ? 0 : 1;
    return compareWithReference(F15_GOLDEN_DIR "/render_reference.txt");
}
