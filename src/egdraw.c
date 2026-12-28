/* egdraw.c - lines, boxes, text and messages on the cockpit screen, and how well a weapon works on a target */
#include "eg3dmap.h"
#include "eg3dview.h"
#include "egcode.h"
#include "egcombat.h"
#include "egdata.h"
#include "egframe.h"
#include "egmath.h"
#include "egmsg.h"
#include "egdraw.h"
#include "egtacmap.h"
#include "egthreat.h"
#include "egtypes.h"
#include "egscope.h"
#include "log.h"
#include "gfx.h"
#include "r2d.h"
#include "hdsprite.h"
#include "const.h"
#include "comm.h"
#include <dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Private helpers for this translation unit. */
void drawStringOnPage(struct PageDesc *page, const char *text, int screenX, int screenY, int color);

void drawClippedLineRegion(int x1, int y1, int x2, int y2, int clipLeft, int clipRight, int clipTop, int clipBottom, int drawBothPages) {
    int clipHeight, clipWidth;

    clipWidth = clipRight - clipLeft + 1;
    clipHeight = clipBottom - clipTop + 1;
    gfx_setBlitOffset(gfx_calcRowAddr(clipLeft, clipTop));
    clipMaxX = (int16)(clipWidth - 1);
    clipMaxY = (int16)(clipHeight - 1);
    gfx_setColor(pageFront->color);
    lineX1 = (int16)(x1 - clipLeft);
    lineY1 = (int16)(y1 - clipTop);
    lineX2 = (int16)(x2 - clipLeft);
    lineY2 = (int16)(y2 - clipTop);
    drawClipLineGlobal();
    (void)drawBothPages; /* single back buffer, so there is no second page */
    clipMaxX = SCREEN_MAXX;
    clipMaxY = SCREEN_MAXY;
    gfx_setBlitOffset(0);
}

void drawHudViewLine(int x1, int y1, int x2, int y2) {
    if (halfScaleRender != 0) {
        if (gameVars->flightRealism < 2) {
            drawViewportLine(x1, y1, x2, y2);
        } else {
            drawClippedLineRegion(x1, y1, x2, y2, 104, 216, 62, 96, 0);
        }
    } else if (difficulty != DIFFICULTY_ROOKIE) {
        drawClippedLineRegion(x1, y1, x2, y2, 48, 271, 15, 96, 0);
    } else {
        drawViewportLine(x1, y1, x2, y2);
    }
}

/* Fractional-endpoint counterpart of drawHudViewLine for the GL native-res overlay.
 * Picks the same clip region drawHudViewLine would (as a half-open scissor rect) and
 * submits the segment with float 320-space endpoints via r2d_submitScopeLine, so HUD
 * geometry (the target box) keeps its sub-pixel position instead of snapping to the
 * 320x200 grid. Only meaningful while a GL vector frame is active; the software
 * backend stays on the integer drawHudViewLine path (see drawTargetBoxF). */
void drawHudViewLineF(float x1, float y1, float x2, float y2) {
    int l, t, r, b;
    if (halfScaleRender != 0) {
        if (gameVars->flightRealism < 2) {
            l = pageFront->clipLeft;
            t = pageFront->clipTop;
            r = pageFront->clipRight + 1;
            b = pageFront->clipBottom + 1;
        } else {
            l = 104;
            t = 62;
            r = 217;
            b = 97;
        }
    } else if (difficulty != 0) {
        l = 48;
        t = 15;
        r = 272;
        b = 97;
    } else {
        l = pageFront->clipLeft;
        t = pageFront->clipTop;
        r = pageFront->clipRight + 1;
        b = pageFront->clipBottom + 1;
    }
    r2d_submitScopeLine(x1, y1, x2, y2, pageFront->color, l, t, r, b, 1.0f);
}

void setDrawColor(int color) {
    pageFront->color = (int16)color;
}

void fillRectBoth(int x1, int y1, int x2, int y2) {
    fillSpanRect(pageFront, (int16)x1, (int16)y1, (int16)x2, (int16)y2);
}

void drawColorPoint(int screenX, int screenY, int color) {
    setDrawColor(color);
    drawScreenLineBothPages(screenX, screenY, screenX, screenY);
}

void switchIndicatorColor(int indicatorIdx, int color) {
    if (cockpitVisible == 0) return;
    if (panelIndicators[indicatorIdx].color != color) {
        gfx_switchColor(pageFront, panelIndicators[indicatorIdx].x1, panelIndicators[indicatorIdx].y1, panelIndicators[indicatorIdx].x2, panelIndicators[indicatorIdx].y2, panelIndicators[indicatorIdx].color, color);
        panelIndicators[indicatorIdx].color = (int16)color;
    }
}

void drawPanelText(int panel, const char *text, int color) {
    fillPanelBox(panel, color);
    drawCenteredLabelBox(panel, text);
}

void fillPanelBox(int panelId, int color) {
    setDrawColor(color);
    if (panelId == MAP_PANEL) {
        fillRectBoth(MAP_PANEL_X1, MAP_PANEL_Y1, MAP_PANEL_X2, MAP_PANEL_Y2);
    }
    if (panelId == SCOPE_PANEL) {
        fillRectBoth(SCOPE_PANEL_X1, SCOPE_PANEL_Y1, SCOPE_PANEL_X2, SCOPE_PANEL_Y2);
    }
    if (panelId == TARGET_PANEL) {
        fillRectBoth(TARGET_PANEL_X1, TARGET_PANEL_Y1, TARGET_PANEL_X2, TARGET_PANEL_Y2);
    }
}

/* Turned off in the original, which jumps over the code */
int drawCenteredLabelBox(int panel, const char *text) { return 0; }

void drawStringBothPages(const char *text, int screenX, int screenY, int color) {
    drawStringOnPage(pageFront, text, screenX, screenY, color);
}

void drawStringActivePage(const char *text, int screenX, int screenY, int color) {
    drawStringOnPage(pageFront, text, screenX, screenY, color);
}

void drawStringOnPage(struct PageDesc *page, const char *text, int screenX, int screenY, int color) {
    char buf[256];
    page->font = 0;
    page->x = (int16)screenX;
    page->y = (int16)screenY;
    page->color = (int16)color;
    strncpy(buf, text, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    gfx_drawString(page, strupr(buf));
}

void drawNumber(int value, int x, int y, int color) {
    char buf[20];
    itoa(value, buf, 10);
    drawStringBothPages(buf, x, y, color);
}

/* Recover the tac-scope terrain colour under a moving blip so callers can erase
 * the blip by re-plotting it (see plotMapObject). The DOS original read
 * the live VGA page via INT 10h AH=0Dh; we sample g_eg2dBacking, the clean cached
 * scope image (redrawTacMap captures it before per-frame blips are drawn), whose
 * 320x200 pixels sit at their screen coords over the scope-clip region (24..96,
 * 112..168). Backend-agnostic: on GL this erase-plot is never presented, but the
 * sample stays valid. */
int readScreenPixel(int screenX, int screenY) {
    return gfx_readImagePixel(g_eg2dBacking, screenX, screenY);
}

void showTopMessage(const char *src) {
    SDL_strlcpy(viewMessageText, src, sizeof(viewMessageText));
    topMessageTimer = framesPerSecond * 3;
}

void showBottomMessage(char *message) {
    SDL_strlcpy(hudMsgShown, message, sizeof(hudMsgShown));
    bottomMessageTimer = framesPerSecond * 3;
}

int weaponEffectOnTarget(int weaponIdx, int targetIdx) {
    return targetCompatTable[weaponIdx][unitSideTable[targetObjectTable[targetIdx].objectIdx & OBJECT_ID_MASK] & UNITSIDE_KIND_MASK];
}
