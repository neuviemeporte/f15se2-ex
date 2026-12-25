// seg000 optimized code (/Ot)
#include "egcode.h"
#include "egdata.h"
#include "egmath.h"
#include "egtacmap.h"
#include "egthreat.h"
#include "egtypes.h"
#include "egui.h"
#include "offsets.h"
#include "pointers.h"
#include "log.h"
#include "slot.h"
#include "const.h"

#include "comm.h"

#include <dos.h>
#include <conio.h>
#include <bios.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <memory.h>

/* Private helpers for this translation unit. */
void drawMapMarkerBox(int16 centerX, int16 centerY, int16 color);
void projectMapPoint(int16 mapX, int16 mapY);
void blitGaugeSprite(int16 srcCol, int16 srcRow, int16 destX, int16 destY);

void drawTacticalMap(char page) {
    int16 symbolNum, startX, altClass, startY, altDiff, n, gridX, gridCount, minLo, scopeZoom, gridY;
    scopeZoom = g_radarScopeRange + 1;
    setDrawColor(0);
    fillSpanRect(page == 0 ? g_pageFront : g_pageBack, 120, 104, 199, 175);
    setDrawColor(8);
    gridCount = 1;
    if (g_radarScopeRange < 2 && g_detailLevel != 0) {
        gridCount = (1 << (2 - (uint8)g_radarScopeRange)) + 1;
    }
    minLo = 1 - gridCount;
    gridX = g_playerMapX & 0xf800;
    gridY = g_playerMapY & 0xf800;
    n = minLo * 2;
    while (gridCount * 2 >= n) {
        projectMapPoint(n * 0x400 + gridX, gridY + 0x1c00);
        startX = vtxScratch.vproj.x.lo;
        startY = vtxScratch.vproj.y.lo;
        projectMapPoint(n * 0x400 + gridX, gridY - 0x1800);
        drawClippedLineRegion(startX, startY, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, 120, 199, 104, 175, 0);
        n += 2;
    }
    n = minLo * 2;
    while (gridCount * 2 >= n) {
        projectMapPoint(gridX + 0x1c00, n * 0x400 + gridY);
        startX = vtxScratch.vproj.x.lo;
        startY = vtxScratch.vproj.y.lo;
        projectMapPoint(gridX - 0x1800, n * 0x400 + gridY);
        drawClippedLineRegion(startX, startY, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, 120, 199, 104, 175, 0);
        n += 2;
    }
    for (n = 0; n < g_groundUnitCount; n++) {
        if ((g_simObjects[n].flags.b[0] & AIRCRAFTF_PRESENT) && g_simObjects[n].speed != 0) {
            projectMapPoint(g_simObjects[n].posX, g_simObjects[n].posY);
            if (g_projDepth != -1) {
                if (g_currentWeaponType == WEAPONTYPE_AIR_TO_AIR && n == g_airTargetLock) {
                    drawMapMarkerBox(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, 7);
                }
                if (g_scopeSweepTimer > 0 && n == 0xffff - g_threatLabelTarget) {
                    drawMapMarkerBox(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, g_scopeArcColor);
                }
                symbolNum = g_simObjects[n].heading.w - g_ourHead + 0x800;
                altDiff = g_simObjects[n].alt - g_playerViewAlt;
                altClass = 0;
                if (altDiff < -1000) {
                    altClass = 1;
                }
                if (altDiff > 1000) {
                    altClass = 2;
                }
                blitGaugeSprite((symbolNum >> 12) & 0xf, altClass, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
            }
        }
    }
    for (n = 0; n < 12; n++) {
        if (g_projectiles[n].ttl != 0) {
            projectMapPoint(g_projectiles[n].mapX, g_projectiles[n].mapY);
            if (g_projDepth != -1) {
                if (sams[g_projectiles[n].specIdx].weaponClass <= WCLASS_HEAT_REAR) {
                    setDrawColor(0x0c);
                } else {
                    setDrawColor(0x0e);
                }
                if (sams[g_projectiles[n].specIdx].weaponClass == WCLASS_RADAR_3) {
                    setDrawColor(*(char *)&gfxModeUnset != 0 ? 8 : 0x0d);
                }
                if (!(g_projectiles[n].alt & 1)) {
                    setDrawColor(7);
                }
                if (n >= 8) {
                    setDrawColor(0x0f);
                }
                symbolNum = g_projectiles[n].heading - g_ourHead;
                drawScreenLineOnePage(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, vtxScratch.vproj.x.lo - sinMul(symbolNum, scopeZoom), cosMul(symbolNum, scopeZoom) + vtxScratch.vproj.y.lo);
            }
        }
    }
    for (n = 0; n < g_mapTargetCount; n++) {
        if (!(g_mapTargets.targets[n].flags & TARGETF_DESTROYED)) {
            projectMapPoint(g_mapTargets.targets[n].mapX, g_mapTargets.targets[n].mapY);
            if (g_projDepth != -1) {
                if (g_currentWeaponType == WEAPONTYPE_AIR_TO_GROUND && n == g_groundTargetLock) {
                    drawMapMarkerBox(vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo, 7);
                }
                symbolNum = 5;
                if (g_mapTargets.targets[n].flags & (TARGETF_AIRFIELD | TARGETF_CARRIER)) {
                    symbolNum = (((-g_ourHead + 0x1000) >> 13) & 3) + 8;
                }
                if (g_mapTargets.targets[n].active != 0) {
                    symbolNum = 1;
                }
                if (g_mapTargets.targets[n].flags & TARGETF_BOAT) {
                    symbolNum = 7;
                }
                if (n == g_targetSlots[0].targetIndex || n == g_targetSlots[1].targetIndex) {
                    symbolNum = 6;
                }
                blitGaugeSprite(symbolNum, 3, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
            }
        }
    }
    projectMapPoint(g_playerMapX, g_playerMapY);
    if (g_projDepth != -1) {
        blitGaugeSprite(0, 3, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
    }
    for (n = 0; n < 4; n++) {
        if (mapEvents[n].ttl != 0) {
            projectMapPoint(mapEvents[n].mapX, mapEvents[n].mapY);
            if (g_projDepth != -1) {
                switch (mapEvents[n].type) {
                case DECOY_FLARE:
                    blitGaugeSprite(2, 3, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
                    break;
                case DECOY_CHAFF:
                    blitGaugeSprite(3, 3, vtxScratch.vproj.x.lo, vtxScratch.vproj.y.lo);
                    break;
                }
            }
        }
    }
}

// ==== seg000:0xa740 ====
void drawMapMarkerBox(int16 centerX, int16 centerY, int16 color) {
    setDrawColor(color);
    drawScreenLineOnePage(vtxScratch.vproj.x.lo - 4, vtxScratch.vproj.y.lo - 3, vtxScratch.vproj.x.lo + 4, vtxScratch.vproj.y.lo - 3);
    drawScreenLineOnePage(vtxScratch.vproj.x.lo + 4, vtxScratch.vproj.y.lo - 3, vtxScratch.vproj.x.lo + 4, vtxScratch.vproj.y.lo + 3);
    drawScreenLineOnePage(vtxScratch.vproj.x.lo + 4, vtxScratch.vproj.y.lo + 3, vtxScratch.vproj.x.lo - 4, vtxScratch.vproj.y.lo + 3);
    drawScreenLineOnePage(vtxScratch.vproj.x.lo - 4, vtxScratch.vproj.y.lo + 3, vtxScratch.vproj.x.lo - 4, vtxScratch.vproj.y.lo - 3);
}

// ==== seg000:0xa7c4 ====

void projectMapPoint(int16 mapX, int16 mapY) {
    int16 scaledX, scaledY;
    char shift;
    g_projDepth = 0;
    shift = 7 - (char)g_radarScopeRange;
    scaledX = (mapX - g_playerMapX) >> shift;
    scaledY = (g_playerMapY - mapY) >> shift;
    vtxScratch.vproj.x.lo = cosMul(g_ourHead, scaledX) - sinMul(g_ourHead, scaledY);
    vtxScratch.vproj.y.lo = cosMul(g_ourHead, scaledY) + sinMul(g_ourHead, scaledX);
    vtxScratch.vproj.x.lo += 160;
    vtxScratch.vproj.y.lo = -vtxScratch.vproj.y.lo + 152;
    if (vtxScratch.vproj.x.lo < 124 || vtxScratch.vproj.x.lo > 195) {
        g_projDepth = -1;
    }
    if (vtxScratch.vproj.y.lo < 107 || vtxScratch.vproj.y.lo > 172) {
        g_projDepth = -1;
    }
}

// ==== seg000:0xa872 ====
void blitGaugeSprite(int16 srcCol, int16 srcRow, int16 destX, int16 destY) {
    gaugeSpriteParams.bufPtr = gfxBufPtr;
    gaugeSpriteParams.srcX = srcCol * 8 + 1;
    gaugeSpriteParams.srcY = srcRow * 8 + 31;
    gaugeSpriteParams.page = (g_drawPage != 0);
    gaugeSpriteParams.dstX = destX - 3;
    gaugeSpriteParams.dstY = destY - 3;
    gaugeSpriteParams.width = 7;
    gaugeSpriteParams.height = 7;
    gfx_blitSpriteClipped((int16 *)&gaugeSpriteParams);
}

// ==== seg000:0xa8c8 ====
void blitSprite(int16 destX, int16 destY, int16 srcX, int16 srcY, int16 spriteWidth, int16 spriteHeight, int16 transparent) {
    blitSpriteParams.bufPtr = gfxBufPtr;
    blitSpriteParams.srcX = srcX;
    blitSpriteParams.srcY = srcY;
    blitSpriteParams.page = (g_drawPage != 0);
    blitSpriteParams.dstX = destX;
    blitSpriteParams.dstY = destY;
    blitSpriteParams.width = spriteWidth;
    blitSpriteParams.height = spriteHeight;
    blitSpriteParams.pad19[0] = (char)transparent;
    if (transparent != 0) {
        blitSpriteParams.flags = 1;
        gfx_blitSpriteClipped((int16 *)&blitSpriteParams);
        return;
    }
    blitSpriteParams.flags = 0x10;
    gfx_blitSpriteOpaque((int16 *)&blitSpriteParams);
}

// ==== seg000:0xa934 ====
void cacheScopePanel(void) {
    gfx_copyRect(*g_pageFront, 24, 112, *g_pageOffscreen, 24, 112, 73, 57);
}

// ==== seg000:0xa962 ====
void restoreScopePanel(void) {
    gfx_copyRect(*g_pageOffscreen, 24, 112, *g_pageFront, 24, 112, 73, 57);
    gfx_copyRect(*g_pageFront, 24, 112, *g_pageBack, 24, 112, 73, 57);
}

// ==== seg000:0xa9bc ====
void captureScopePanel(void) {
    gfx_copyRect(*g_pageOffscreen, 24, 112, g_drawPage ? *g_pageBack : *g_pageFront, 24, 112, 73, 57);
}
