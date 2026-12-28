/* egscope.c - the radar scope, and copying sprites and the map panel */
#include "egcode.h"
#include "egdata.h"
#include "egmath.h"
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
#include <memory.h>

/* Private helpers for this translation unit. */
void drawScopeMarkerBox(int color);
void projectScopePoint(int mapX, int mapY);
void blitScopeSymbol(int srcCol, int srcRow, int destX, int destY);
static int drawRotatedGaugeSprite(int srcCol, int srcRow, float cx, float cy, int angle16);

/* Sub-pixel projected position of the most recent projectScopePoint(), in absolute
 * 320-space (fractional). The integer vtxScratch.vproj.x.lo/y.lo (whole 320-space)
 * still drives blip-icon placement and the on-scope visibility test; the radar's
 * *lines* draw from these floats so they glide instead of snapping to whole pixels
 * as the plane moves/turns. */
static float g_scopeFx, g_scopeFy;

/* The 1.2 vertical stretch the GL backend presents the 320x200 overlay with (the
 * authentic non-square-pixel CRT look). A top-down radar must read isotropic, so
 * the projection pre-divides its vertical offset by this factor and the present's
 * x1.2 restores it to square. The software backend presents square pixels (no
 * vector replay), so the scope is already isotropic there — return 1. */
static float scopeAspectY(void) {
    return 5.0f / 6.0f;
}

static int scopeRound(float v) {
    return (int)(v < 0.0f ? v - 0.5f : v + 0.5f);
}

/* One radar/MFD line, drawn from the current fill colour and cut at the middle-MFD
 * box (the fillSpanRect region above, as a half-open scissor rect). widthScale is
 * the GL line weight relative to the HUD's full-weight lines (grid: thin 0.5;
 * missile ticks: thicker, so they read apart from the grid at a glance). */
static void scopeLine(float x1, float y1, float x2, float y2, float widthScale) {
    r2d_submitScopeLine(x1, y1, x2, y2, pageFront->color, SCOPE_PANEL_X1, SCOPE_PANEL_Y1, SCOPE_PANEL_X2 + 1, SCOPE_PANEL_Y2 + 1, widthScale);
}

void drawRadarScope(char page) {
    float startX, startY;
    int symbolNum, altClass, altDiff, n, gridX, gridCount, minLo, scopeZoom, gridY;

    /* The scope's grid/marker/projectile lines and its blip icon sprites draw in
     * submission order (icons, submitted last, land over the lines) — the crisp
     * vector scope. The black backdrop draws immediately behind them on GL (and
     * bakes into the page on software), so it never dirties the retained page. The
     * interior is a plain rectangle (all content is rect-clipped at submit), not a
     * round mask, so no scissor is needed. */
    scopeZoom = radarScopeRange + 1;
    setDrawColor(COLOR_BLACK);
    fillSpanRectImmediate(pageFront, SCOPE_PANEL_X1, SCOPE_PANEL_Y1, SCOPE_PANEL_X2, SCOPE_PANEL_Y2);
    setDrawColor(COLOR_DARKGRAY);
    gridCount = 1;
    if (radarScopeRange < 2 && graphicsDetails != DETAIL_LOW) {
        gridCount = (1 << (2 - radarScopeRange)) + 1;
    }
    minLo = 1 - gridCount;
    gridX = jetCoarsePosX & 0xf800;
    gridY = jetCoarsePosY & 0xf800;
    /* ±0x2c00 spans the whole scope at long range: past the corner scopeZoom
     * (~0x2312 at shift 7) + grid alignment (0x7ff); submit clip trims to box. */
    for (n = minLo * 2; n <= gridCount * 2; n += 2) {
        projectScopePoint(n * 0x400 + gridX, gridY + 0x2c00);
        startX = g_scopeFx;
        startY = g_scopeFy;
        projectScopePoint(n * 0x400 + gridX, gridY - 0x2c00);
        scopeLine(startX, startY, g_scopeFx, g_scopeFy, 0.5f);
    }
    for (n = minLo * 2; n <= gridCount * 2; n += 2) {
        projectScopePoint(gridX + 0x2c00, n * 0x400 + gridY);
        startX = g_scopeFx;
        startY = g_scopeFy;
        projectScopePoint(gridX - 0x2c00, n * 0x400 + gridY);
        scopeLine(startX, startY, g_scopeFx, g_scopeFy, 0.5f);
    }
    for (n = 0; n < mapPlanesNumber; n++) {
        if ((mapPlaneList[n].flags & AIRCRAFTF_PRESENT) && mapPlaneList[n].speed != 0) {
            projectScopePoint(mapPlaneList[n].mapX, mapPlaneList[n].mapY);
            if (screenProjectedDist != -1) {
                if (curCombatMode == WEAPONTYPE_AIR_TO_AIR && n == airTargetLock) {
                    drawScopeMarkerBox(COLOR_LIGHTGRAY);
                }
                /* The original stores the threat label as a 16-bit encoded
                 * complement; keep the subtraction unsigned so labels like
                 * 0xfffe still identify object index 1 instead of promoting
                 * to signed -2 and making the branch unreachable. */
                if (scopeSweepTimer > 0 && n == 0xffff - (uint16)arcLabelTarget) {
                    drawScopeMarkerBox(arcLineColor);
                }
                altDiff = mapPlaneList[n].alt - scaledAltitude;
                altClass = 0;
                if (altDiff < -1000) {
                    altClass = 1;
                }
                if (altDiff > 1000) {
                    altClass = 2;
                }
                /* HD plane icon (spun to relative heading) if present, else GL spins
                 * the base atlas icon, else software's 16 hand-drawn rotation frames. */
                if (!hdsprite_drawRadarContact(altClass, g_scopeFx, g_scopeFy,
                                               mapPlaneList[n].heading - ourHeading) &&
                    !drawRotatedGaugeSprite(0, altClass, g_scopeFx, g_scopeFy,
                                            mapPlaneList[n].heading - ourHeading)) {
                    symbolNum = mapPlaneList[n].heading - ourHeading + 0x800;
                    blitScopeSymbol((symbolNum >> 12) & 0xf, altClass, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
                }
            }
        }
    }
    for (n = 0; n < mapObjTotal; n++) {
        if (!(targetObjectTable[n].flags & TARGETF_DESTROYED)) {
            projectScopePoint(targetObjectTable[n].mapX, targetObjectTable[n].mapY);
            if (screenProjectedDist != -1) {
                if (curCombatMode == WEAPONTYPE_AIR_TO_GROUND && n == groundTargetLock) {
                    drawScopeMarkerBox(COLOR_LIGHTGRAY);
                }
                symbolNum = 5;
                if (targetObjectTable[n].flags & (TARGETF_AIRFIELD | TARGETF_CARRIER)) {
                    symbolNum = (((-ourHeading + 0x1000) >> 13) & 3) + 8;
                }
                if (targetObjectTable[n].threatType != 0) {
                    symbolNum = 1;
                }
                if (targetObjectTable[n].flags & TARGETF_BOAT) {
                    symbolNum = 7;
                }
                if (n == targetData[0].targetIdx || n == targetData[1].targetIdx) {
                    symbolNum = 6;
                }
                /* Landing-field runway (cols 8-11, no status override): GL spins the
                 * base runway icon to the ownship heading; software uses the 4
                 * hand-drawn frames. Status blips (1/6/7) never rotate. */
                if (symbolNum < 8 || symbolNum > 11 ||
                    !drawRotatedGaugeSprite(8, 3, g_scopeFx, g_scopeFy, -ourHeading)) {
                    if (!hdsprite_drawRadarBlip(symbolNum, g_scopeFx, g_scopeFy))
                        blitScopeSymbol(symbolNum, 3, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
                }
            }
        }
    }
    projectScopePoint(jetCoarsePosX, jetCoarsePosY);
    if (screenProjectedDist != -1) {
        if (!hdsprite_drawRadarOwnship(g_scopeFx, g_scopeFy)) {
            blitScopeSymbol(0, 3, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
        }
    }
    for (n = 0; n < 4; n++) {
        if (decoys[n].ttl != 0) {
            projectScopePoint(decoys[n].mapX, decoys[n].mapY);
            if (screenProjectedDist != -1) {
                switch (decoys[n].type) {
                case DECOY_FLARE:
                    blitScopeSymbol(2, 3, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
                    break;
                case DECOY_CHAFF:
                    blitScopeSymbol(3, 3, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
                    break;
                }
            }
        }
    }
    /* Missiles draw last so their heading ticks sit on top of every other blip —
     * an inbound weapon is the most important threat and must stay visible. */
    for (n = 0; n < PROJECTILE_COUNT; n++) {
        if (projectiles[n].ttl != 0) {
            projectScopePoint(projectiles[n].mapX, projectiles[n].mapY);
            if (screenProjectedDist != -1) {
                if (weaponSpecs[projectiles[n].specIdx].weaponClass <= WCLASS_HEAT_REAR) {
                    setDrawColor(COLOR_LIGHTRED);
                } else {
                    setDrawColor(COLOR_YELLOW);
                }
                if (weaponSpecs[projectiles[n].specIdx].weaponClass == WCLASS_RADAR_3) {
                    setDrawColor(COLOR_FLAMING);
                }
                if (!(projectiles[n].alt & 1)) {
                    setDrawColor(COLOR_LIGHTGRAY);
                }
                if (n >= PROJECTILE_ENEMY_COUNT) {
                    setDrawColor(COLOR_WHITE);
                }
                /* Missile heading tick. scopeZoom (the zoom index, 1-3) is a tiny
                 * magnitude, so the original's integer sinMul/cosMul rounded the
                 * offset to a handful of whole-pixel pairs — the blip snapped to ~8
                 * compass directions with uneven lengths. Build the offset in float
                 * (sine/cosine over 32768, matching sinMul/cosMul without the Q15
                 * truncation) so the tick points in the true heading at a consistent
                 * length, like the scope's grid lines. */
                symbolNum = projectiles[n].heading - ourHeading;
                /* Full weight (1.0), not the grid's thin 0.5 — an inbound weapon
                 * must read apart from the grid lines it overlays at a glance. */
                scopeLine(g_scopeFx, g_scopeFy,
                          g_scopeFx - (float)sine((int16)symbolNum) * ((float)scopeZoom / 32768.0f),
                          g_scopeFy + (float)cosine((int16)symbolNum) * ((float)scopeZoom / 32768.0f) * scopeAspectY(),
                          1.0f);
            }
        }
    }
}

void drawScopeMarkerBox(int color) {
    /* Centre on the sub-pixel projected blip (g_scopeFx/y, set by the immediately
     * preceding projectScopePoint); the ±4×±3 box reads square after the 1.2 stretch. */
    float x = g_scopeFx, y = g_scopeFy;
    setDrawColor(color);
    scopeLine(x - 4, y - 3, x + 4, y - 3, 0.5f);
    scopeLine(x + 4, y - 3, x + 4, y + 3, 0.5f);
    scopeLine(x + 4, y + 3, x - 4, y + 3, 0.5f);
    scopeLine(x - 4, y + 3, x - 4, y - 3, 0.5f);
}

void projectScopePoint(int mapX, int mapY) {
    int shift = 7 - radarScopeRange;
    /* Carry the fraction the original's `>> shift` dropped: scale the 16-bit world
     * delta (kept as int16 so it wraps exactly as the original word math did) by 1/2^shift
     * in float, then rotate by heading with the shared sine table. cosMul/sinMul are
     * fixedMulQ15Round(sine, v) = sine*v/32768, so cosine()/sine() over 32768 reproduce
     * them without the whole-unit truncation that made the scope wobble. */
    float inv = 1.0f / (float)(1 << shift);
    float fsx = (float)(int16)(mapX - jetCoarsePosX) * inv;
    float fsy = (float)(int16)(jetCoarsePosY - mapY) * inv;
    float c = (float)cosine(ourHeading) * (1.0f / 32768.0f);
    float s = (float)sine(ourHeading) * (1.0f / 32768.0f);
    float rx = c * fsx - s * fsy;
    float ry = c * fsy + s * fsx;
    screenProjectedDist = 0;
    g_scopeFx = 160.0f + rx;
    g_scopeFy = 152.0f - ry * scopeAspectY();
    vtxScratch.vproj.x.lo = (int16)scopeRound(g_scopeFx);
    vtxScratch.vproj.y.lo = (int16)scopeRound(g_scopeFy);
    if (vtxScratch.vproj.x.lo < 124 || vtxScratch.vproj.x.lo > 195) {
        screenProjectedDist = -1;
    }
    if (vtxScratch.vproj.y.lo < 107 || vtxScratch.vproj.y.lo > 172) {
        screenProjectedDist = -1;
    }
}

void blitScopeSymbol(int srcCol, int srcRow, int destX, int destY) {
    int srcX = srcCol * 8 + 1;
    int srcY = srcRow * 8 + 31;
    /* On the GL scope, centre the 7x7 icon on the sub-pixel projected blip
     * (g_scopeFx/y, the floats the scope's lines already use) so it glides with the
     * grid instead of stepping a whole 320-space pixel at a time. destX/destY equal
     * round(g_scopeFx/y); the software backend (no float blit) uses them below. */
    if (r2d_submitImageF(gfx_spriteBufImage((int)gfxBufSeg), srcX, srcY, 7, 7,
                         g_scopeFx - 3.0f, g_scopeFy - 3.0f, 7, 7, 0)) {
        return;
    }
    gaugeSpriteParams.bufPtr = gfxBufSeg;
    gaugeSpriteParams.srcX = (int16)srcX;
    gaugeSpriteParams.srcY = (int16)srcY;
    gaugeSpriteParams.page = 0;
    gaugeSpriteParams.dstX = (int16)(destX - 3);
    gaugeSpriteParams.dstY = (int16)(destY - 3);
    gaugeSpriteParams.width = 7;
    gaugeSpriteParams.height = 7;
    gfx_blitSpriteClipped((int16 *)&gaugeSpriteParams);
}

/* GL-only radar rotation: draw the base atlas frame (srcCol,srcRow) spun to angle16
 * (the game's 16-bit heading units, clockwise) about the sub-pixel blip centre —
 * the HD path spins one icon smoothly rather than snapping to a hand-drawn frame.
 * Returns 0 on the software backend so the caller keeps the pre-rotated atlas frame. */
static int drawRotatedGaugeSprite(int srcCol, int srcRow, float cx, float cy, int angle16) {
    int srcX = srcCol * 8 + 1;
    int srcY = srcRow * 8 + 31;
    float rad = (float)(int16)angle16 * (float)(6.283185307179586 / 65536.0);
    return r2d_submitImageRot(gfx_spriteBufImage((int)gfxBufSeg), srcX, srcY, 7, 7,
                              cx, cy, 7.0f, 7.0f, rad, 0);
}

void blitSprite(int destX, int destY, int srcX, int srcY, int spriteWidth, int spriteHeight, int transparent) {
    blitSpriteParams.bufPtr = gfxBufSeg;
    blitSpriteParams.srcX = (int16)srcX;
    blitSpriteParams.srcY = (int16)srcY;
    blitSpriteParams.page = 0;
    blitSpriteParams.dstX = (int16)destX;
    blitSpriteParams.dstY = (int16)destY;
    blitSpriteParams.width = (int16)spriteWidth;
    blitSpriteParams.height = (int16)spriteHeight;
    blitSpriteParams.transparent = (uint8)transparent;
    if (transparent != 0) {
        blitSpriteParams.flags = 1;
        gfx_blitSpriteClipped((int16 *)&blitSpriteParams);
    } else {
        blitSpriteParams.flags = 0x10;
        gfx_blitSpriteOpaque((int16 *)&blitSpriteParams);
    }
}

void restoreMapPanelBothPages(void) {
    gfx_restoreFromImage(g_eg2dBacking, pageFront->page, MAP_PANEL_X1, MAP_PANEL_Y1, MAP_PANEL_X1, MAP_PANEL_Y1, MAP_PANEL_WIDTH, MAP_PANEL_HEIGHT);
}

void restoreMapPanelActivePage(void) {
    gfx_restoreFromImage(g_eg2dBacking, pageFront->page, MAP_PANEL_X1, MAP_PANEL_Y1, MAP_PANEL_X1, MAP_PANEL_Y1, MAP_PANEL_WIDTH, MAP_PANEL_HEIGHT);
}
