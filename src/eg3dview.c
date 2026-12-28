/* eg3dview.c - the 3D view of the world, waiting for the timer, and colour palettes */
#include "eg3dload.h"
#include "eg3dmap.h"
#include "eg3dproj.h"
#include "eg3dview.h"
#include "egcode.h"
#include "egdata.h"
#include "egtarget.h"
#include "gfx_impl.h"
#include "const.h"
#include "r3d.h"

#include <memory.h>

/* The main view. mapViewParams and targetViewParams are the ones of the panels. */
struct PageDesc viewParamsMain = {0, TEXTMODE_VIEW, 2, 0, 0, 0, 1, 0, 111, 0, SCREEN_MAXX};
struct PageDesc *viewParams = &viewParamsMain;

/* Colour-remap palettes, selectColorLut() copies one of them into colorLut */
extern const uint8 colorPalettes[4][16] = {
    {0x0, 0x1, 0x2, 0x3, 0x4, 0x0, 0x6, 0x7, 0x8, 0x9, 0xA, 0xB, 0xC, 0xD, 0xE, 0xF},
    {0xF, 0x1, 0x8, 0x0, 0x0, 0x3, 0x0, 0x8, 0x8, 0x9, 0x7, 0x7, 0x7, 0xD, 0x7, 0x3},
    {0xC, 0x0, 0x6, 0x0, 0x4, 0x0, 0x4, 0x6, 0x6, 0x0, 0xC, 0xC, 0xC, 0xD, 0xC, 0xC},
    {0x4, 0x3, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x3, 0x4, 0x4, 0x4, 0x4, 0x4}};

bool loadRegion3D() {
    return load3DAll();
}

void render3DView(int16 heading, int16 pitch, int16 bank, int32 worldX, int32 worldY, int32 worldZ, int16 clipLeft, int16 clipTop, int16 clipWidth, int16 clipHeight) {
    viewParams->clipTop = clipTop;
    viewParams->clipBottom = (int16)(clipTop + clipHeight - 1);
    viewParams->clipLeft = clipLeft;
    viewParams->clipRight = (int16)(clipLeft + clipWidth - 1);
    /* The view descriptor's page field is inert — all 3D composites into the
     * single hidden back buffer. */
    viewParams->page = 0;
    viewParams->color = colorLut[skyFillNo];
    {
        R3DScene scene = {viewParams, heading, pitch, bank, 0, 0, (int)worldZ, 1};
        r3d_beginScene(&scene);
    }
    drawTerrainObjects(heading, pitch, worldX, worldY, worldZ);
    updateTargetsAndDrawObjects();
    drawWorldEffects(); /* 3D tracers + explosion sparks: inside the scene so they sort/occlude/fog */
    r3d_endScene();
    drawHudAndResolveGunfire();
}

void waitTimerTicks(int16 frames) {
    uint8 targetTick;
    if (frames > 0) {
        targetTick = (uint8)frames + timerTickByte;
        while (targetTick != timerTickByte) timerYield();
    }
}

void selectColorLut(int16 idx) {
    memcpy(colorLut, colorPalettes[idx], 16);
}
