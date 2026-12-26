#include "eg3dvp.h"
#include "egdata.h"
#include "egtypes.h"
#include "slot.h"

int16 g_overlayBaseX[16] = {2, 44, 172, 344, 685, 1368, 2736, 5472,
                            2, 30, 117, 233, 465, 929, 1857, 3714};
int16 g_overlayBaseY[32] = {3, 50, 197, 394, 786, 1570, 3139, 6278,
                            2, 26, 101, 202, 403, 805, 1609, 3217,
                            4, 83, 325, 650, 1297, 2590, 5179, 10358,
                            2, 31, 120, 240, 478, 955, 1910, 3820};

// ==== seg000:0x39c0 ====
void setupViewport(const int16 *rect) {
    int16 viewHeight, viewWidth;
    viewWidth = rect[10] - rect[9] + 1;
    viewHeight = rect[8] - rect[7] + 1;
    g_viewCenterX = ((viewWidth + 1) >> 1) - 1;
    g_viewCenterY = ((viewHeight + 1) >> 1) - 1;
    if (rect[7] == 0) {
        g_viewCenterY = rect[8] == 199 ? 100 : 56;
    }
    gfx_setOvlVal2(viewWidth - 1);
    gfx_setBlitOffset(gfx_calcRowAddr(rect[9], rect[7]));
    g_clipMaxX = viewWidth - 1;
    g_clipMaxY = viewHeight - 1;
    g_drawBoundsX = g_overlayBaseX;
    g_viewLimitY = g_overlayBaseY;
    if (g_halfScaleRender != 0) {
        g_drawBoundsX += 8;
        g_viewLimitY += 8;
    }
    if ((char)g_hudVisible != 0) {
        g_viewLimitY += 16;
    }
}
