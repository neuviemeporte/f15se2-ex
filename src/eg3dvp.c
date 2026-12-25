#include "eg3dvp.h"
#include "egdata.h"
#include "egtypes.h"
#include "slot.h"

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
    g_overlayCenterX = g_overlayBaseX;
    g_overlayCenterY = g_overlayBaseY;
    if (g_halfScaleRender != 0) {
        g_overlayCenterX += 8;
        g_overlayCenterY += 8;
    }
    if ((char)g_hudVisible != 0) {
        g_overlayCenterY += 16;
    }
}
