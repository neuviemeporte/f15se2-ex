/* egtacmap.c - the cockpit displays around the 3D view: radar panel, tactical map, and which panel is active */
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
int mapXToScreen(int mapX);
int mapYToScreen(int mapY);
void drawMapLine(int x1, int y1, int x2, int y2);

int16 scopeClipBoundXMin;
int16 scopeClipBoundYMin;
int16 scopeClipBoundXMax;
int16 scopeLimitBoundYMax;

/* X position of the ammo count for each of the three weapons. The original has the same values again in
 * egcombat.c, as ammoCountX2. */
int16 ammoCountX[3] = {65, 26, 101};
/* The lamps on the panel, see LAMP_*. Only the first four are used. */
struct PanelIndicator panelIndicators[20] = {
    {163, 191, 169, 197, 3},
    {180, 191, 186, 197, 3},
    {214, 191, 220, 197, 3},
    {197, 191, 203, 197, 3},
    {2, 133, 16, 138, 0},
    {287, 133, 297, 138, 0},
    {287, 144, 297, 149, 0},
    {287, 155, 297, 160, 0},
    {152, 114, 168, 117, 3},
    {152, 180, 168, 183, 3},
    {10, 116, 16, 120, 10},
    {19, 116, 25, 120, 10},
    {28, 116, 35, 120, 10},
    {10, 121, 16, 124, 10},
    {19, 121, 25, 124, 10},
    {28, 121, 35, 124, 10},
    {10, 125, 16, 128, 10},
    {19, 125, 25, 128, 10},
    {28, 125, 35, 128, 10},
    {4, 2, 30, 21, 13}};
/* The page that is drawn on, and the views in the panels. The code only uses the pointers. */
struct PageDesc pageDescFront = {0, TEXTMODE_VIEW, 2, 0, 0, 0, 1, 0, VIEW_BOTTOM, 0, SCREEN_MAXX};
struct PageDesc *pageFront = &pageDescFront;
struct PageDesc viewParamsMap = {0, TEXTMODE_VIEW, 2, 0, 0, 0, 1, MAP_PANEL_Y1, MAP_PANEL_Y2, MAP_PANEL_X1, MAP_PANEL_X2};
struct PageDesc *mapViewParams = &viewParamsMap;
struct PageDesc viewParamsTarget = {0, TEXTMODE_VIEW, 2, 0, 0, 0, 1, TARGET_PANEL_Y1, TARGET_PANEL_Y2, TARGET_PANEL_X1, TARGET_PANEL_X2};
struct PageDesc *targetViewParams = &viewParamsTarget;

/* blitScopeSymbol() sprite descriptor. */
struct SpriteParams gaugeSpriteParams = {
    0, 0, 0, 0, 0, 0, 7, 7, /* bufPtr,srcX,srcY,page,dstX,dstY,width,height */
    {0x68, 0},
    0xAF,
    {0, 0x78, 0},
    0xC7,
    0x00,        /* +0x10..0x17 config bytes */
    0x10,        /* flags */
    0x01,        /* transparent */
    {0x01, 0x00} /* pad1A */
};

/* blitSprite() sprite descriptor. */
struct SpriteParams blitSpriteParams = {
    0, 0, 0, 0, 0, 0, 0, 0, /* bufPtr,srcX,srcY,page,dstX,dstY,width,height */
    {0, 0},
    0x61,
    {0, 0, 0},
    0x3F,
    0x01,        /* +0x10..0x17 config bytes */
    0x01,        /* flags */
    0x01,        /* transparent */
    {0x01, 0x00} /* pad1A */
};

/* mapZoomLevel: tactical-map zoom level (declared dw, used as a small int). */
int16 mapZoomLevel = 8;

/* The range of the radar scope: 0 long, 1 medium, 2 short */
int16 radarScopeRange = 1;
/* The map position in the middle of the tactical map */
int16 mapCenterX = 0;
int16 mapCenterY = 0;

void clearRadarPanel(void) {
    drawPanelText(SCOPE_PANEL, "", COLOR_BLACK);
}

void renderHudFrame(void) {
    int pointX, wayIconX, rawBearing, climbMarkerY, pointY, stepAngle, speedBarLen, prevX, prevY, markerX, markerY, seekerDx, seekerDy;
    char seekerShift;
    seekerDx = waypoints[waypointIndex].mapX - jetCoarsePosX;
    seekerDy = waypoints[waypointIndex].mapY - jetCoarsePosY;
    navBearingAngle = computeBearing((int16)seekerDx, (int16)(-seekerDy));
    if (cockpitVisible != 0) {
        if (playerHitReceivedFlag != 0) {
            playerHitReceivedFlag = 0;
            if (!(curViewNo & VIEWF_EXTERNAL)) {
                setDrawColor(COLOR_FLAMING);
                /* Immediate on GL: the flash colour (COLOR_FLAMING = 0x0d) is a
                 * fire-cycled DAC entry, so baking it into the page would keep the
                 * cached backdrop texture perpetually dirty. Software bakes it and
                 * the DAC cycle animates it in place over the countdown. */
                fillSpanRectImmediate(pageFront, 0, 0, SCREEN_MAXX, VIEW_BOTTOM);
                gfx_setDacAnimCount(60);
            }
        }
        hudDrawnFlag = 1;
        if (curViewNo == VIEW_COCKPIT && halfScaleRender == 0) {
            // draw stick position indicator
            setDrawColor(COLOR_BLACK);
            drawViewportLine(277, 83, 293, 83);
            drawViewportLine(293, 83, 293, 95);
            drawViewportLine(293, 95, 277, 95);
            drawViewportLine(277, 95, 277, 83);
            drawViewportLine(285, 89, 285, 89);
            setDrawColor(COLOR_WHITE);
            markerX = ((int16)(joyAxes[0] - 120) >> 4) + 285;
            markerY = ((int16)((joyAxes[1] * 3) - 360) >> 6) + 89;
            drawViewportLine(markerX - 1, markerY, markerX + 1, markerY);
            drawViewportLine(markerX, markerY + 1, markerX, markerY - 1);
            if (ownAircraftFlags & 0x200) {
                setDrawColor(COLOR_WHITE);
                drawViewportLine(156, 89, 164, 89);
                drawViewportLine(160, 86, 160, 92);
            }
            setDrawColor(nightMode != 0 ? COLOR_RED : COLOR_BLACK);
            speedBarLen = clampRange((int16)((((slowestLevelAirspeed - currentSpeedKnots) * 2) / 5) + 29), 0, 61);
            if (speedBarLen) drawViewportLine(72, 85 - speedBarLen, 72, 85);
            drawViewportLine(247, 56, 247, clampRange(56 - (climbRateY >> 4), 20, 85));
            if ((ownAircraftFlags & PLAYERF_GEAR_UP) == 0 && (frameTick & 1) != 0 && gameVars->flightRealism != 0 && climbRateY < 0) {
                climbMarkerY = (((targetObjectTable[landingBaseIndex].flags & TARGETF_CARRIER ? MAX_SINK_RATE_CARRIER : MAX_SINK_RATE_RUNWAY) / gameVars->flightRealism) >> 4) + 56;
                setDrawColor(COLOR_WHITE);
                drawViewportLine(242, climbMarkerY - 2, 244, climbMarkerY);
                drawViewportLine(242, climbMarkerY + 2, 244, climbMarkerY);
            }
            // stall warning display
            if (currentSpeedKnots < slowestLevelAirspeed && surfaceGroundHeight != scaledAltitude && frameTick & 1) {
                drawStringActivePage("stall warning", 132, 30, COLOR_WHITE);
            }
            if (curCombatMode == WEAPONTYPE_UNUSED || curCombatMode == WEAPONTYPE_AIR_TO_GROUND) {
                setDrawColor(COLOR_LIGHTGRAY);
                flightPathCueRow = (flightPathPitchOffset >> 6) + 56;
                if (flightPathCueRow > 10 && flightPathCueRow < 111) {
                    /* Fractional Y (the >>6 dropped) so the marker glides sub-pixel. */
                    float ry = flightPathPitchOffset / 64.0f + 56.0f;
                    if (!hdsprite_drawHudGunReticle(154.0f, ry - 4.0f)) {
                        blitSprite(154, flightPathCueRow - 4, 0x94, 21, 11, 7, 0xf);
                    }
                }
            }
            if (curCombatMode == WEAPONTYPE_AIR_TO_AIR) {
                seekerShift = (char)(halfScaleRender + 4);
                markerX = (missileSeekerCirclePosX >> seekerShift) + 159;
                markerY = (missileSeekerCirclePosY >> seekerShift) + 56;
                if (markerX > 10 && markerX < 309 && markerY > 8 && markerY < 91) {
                    /* Fractional position (the >>seekerShift dropped) for sub-pixel glide. */
                    float scale = 1.0f / (float)(1 << seekerShift);
                    float sx = missileSeekerCirclePosX * scale + 159.0f;
                    float sy = missileSeekerCirclePosY * scale + 56.0f;
                    if (!hdsprite_drawHudAamSeeker(sx - 6.0f, sy - 5.0f)) {
                        blitSprite(markerX - 6, markerY - 5, 0x91, 0x4, 0xd, 0xb, 0xe);
                    }
                }
                // 7 = air to air? Only Sidewinder and Amraam have it
                if (weaponSpecs[playerWeapons[weaponSlots[weaponSlotIndex].weaponIdx].specIndex].weaponClass == WCLASS_AIR_TO_AIR) {
                    setDrawColor(COLOR_LIGHTGRAY);
                    for (stepAngle = 0; stepAngle <= 0x100; stepAngle += 0x10) {
                        rawBearing = stepAngle << 8;
                        /* X radius 42 (not the original 40) so the A2A ring reads as
                         * a true circle on the non-square-pixel display: 84 wide x 70
                         * tall x the 1.2 present aspect = round. */
                        pointX = sinMul((int16)rawBearing, 42) + 159;
                        pointY = 56 - cosMul((int16)rawBearing, 35);
                        if (stepAngle != 0) drawViewportLine(pointX, pointY, prevX, prevY);
                        prevX = pointX;
                        prevY = pointY;
                    }
                }
            }
            drawNumber(currentSpeedKnots, 80, 54, COLOR_WHITE);
            if (altitude <= 20000) {
                drawNumber(altitude < 100 ? altitude : (altitude / 5) * 5, 228, 54, COLOR_WHITE);
            }
            if (timeAccelMode > 1) {
                drawStringBothPages("ACCEL", 150, 4, COLOR_WHITE);
            }
            if (ownAircraftFlags & PLAYERF_TRAINING) {
                drawStringBothPages("TRAINING", 234, 16, COLOR_WHITE);
            }
            if (autopilotAltitude != 0) {
                drawStringBothPages("AUTOPILOT", 236, 90, COLOR_WHITE);
            }
            wayIconX = clampRange((((int16)(navBearingAngle - ourHeading) >> 6) / 3) + 159, 89, 229);
            setDrawColor(COLOR_LIGHTCYAN);
            drawViewportLine(wayIconX - 2, 15, wayIconX, 17);
            drawViewportLine(wayIconX, 17, wayIconX + 2, 15);
            drawViewportLine(wayIconX - 2, 15, wayIconX + 2, 15);
        }
        drawRadarScope(0);
    }
    if (topMessageTimer != 0 && ((curViewNo == VIEW_COCKPIT && halfScaleRender == 0) || (directorMode != 0))) {
        drawStringActivePage(viewMessageText, (40 - ((int16)strlen(viewMessageText) >> 1)) * 4, 24, COLOR_WHITE);
        topMessageTimer--;
        if (topMessageTimer == 0) { // cancel pending eject on message disappear
            g_ejectPending = 0;
        }
        if (demoMode == 1) {
            drawStringActivePage("Press any key to play", 120, 1, nightMode != 0 ? COLOR_YELLOW : COLOR_BLACK);
        }
    }
    if (bottomMessageTimer != 0 && curViewNo == VIEW_COCKPIT && halfScaleRender == 0) {
        drawStringActivePage(hudMsgShown, (40 - ((int16)strlen(hudMsgShown) >> 1)) * 4, 90, COLOR_WHITE);
        bottomMessageTimer--;
    }
}

void setActivePanel(int panelId) {
    if (cockpitVisible == 0) {
        return;
    }
    switch (panelId) {
    case PANEL_TRACKCAM:
        msgSet("TrackCam ");
        switch (eyeDirectionDelta) {
        case BEARING_NORTH:
            msgAdd("Ahead");
            break;
        case (int16)BEARING_SOUTH:
            msgAdd("Rear");
            break;
        case BEARING_EAST:
            msgAdd("Right");
            break;
        case (int16)BEARING_WEST:
            msgAdd("Left");
            break;
        }
        drawPanelText(SCOPE_PANEL, stringBuffer, COLOR_CYAN);
        break;
    }
    rightPanelState = (int16)panelId;
}

void refreshActivePanel(int panelId) {
    if (panelId == rightPanelState) {
        setActivePanel(panelId);
    }
}

void initTacMapView(void) {
    leftScreenDisplayState = MAPMODE_MAP;
    scopeClipBoundXMin = MAP_PANEL_X1;
    scopeClipBoundXMax = MAP_PANEL_X2;
    scopeClipBoundYMin = MAP_PANEL_Y1;
    scopeLimitBoundYMax = MAP_PANEL_Y2;
    zoomIn();
}

/* Recompute the map centre and render the terrain + plane/waypoint markers into
 * the left-MFD region. Shared by redrawTacMap (which then caches the region to
 * g_eg2dBacking) and renderTacMapOverlay (the per-frame GL vector path). */
static void renderTacMapContent(int centerX, int centerY) {
    int16 screenX, screenY, targetIdx;

    drawPanelText(MAP_PANEL, "Map", COLOR_BLACK);
    targetIdx = (int16)(72 << (9 - mapZoomLevel));
    mapCenterX = clampRange((int16)(sinMul(ourHeading, 0x4000 >> mapZoomLevel) + centerX), targetIdx, MAP_SIZE - 1 - targetIdx);
    targetIdx = (int16)((56 << (9 - mapZoomLevel)) / 3 * 4);
    mapCenterY = clampRange((int16)(centerY - cosMul(ourHeading, 0x4000 >> mapZoomLevel)), targetIdx, MAP_SIZE - 1 - targetIdx);
    selectColorLut(0);
    gfx_setFadeSteps(19);
    renderMapTerrain(mapViewParams, mapCenterX / 2, (int16)(0x4000 - mapCenterY / 2), 9 - mapZoomLevel);
    if (gameVars->theater < THEATER_VIETNAM) {
        gfx_setFadeSteps(12);
    } else {
        gfx_setFadeSteps(16);
    }
    for (targetIdx = 1; targetIdx < mapObjTotal; targetIdx++) {
        if (targetObjectTable[targetIdx].threatType != 0 && !(targetObjectTable[targetIdx].flags & TARGETF_DESTROYED) &&
            objectToScreen(targetObjectTable[targetIdx].mapX, targetObjectTable[targetIdx].mapY, &screenX, &screenY)) {
            blitSprite(screenX - 1, screenY - 1, 0xa4, 0, 4, 4, 0);
        }
        if (((targetObjectTable[targetIdx].flags & (TARGETF_AIRFIELD | TARGETF_DESTROYED | TARGETF_FRIENDLY)) == (TARGETF_AIRFIELD | TARGETF_FRIENDLY) || (targetObjectTable[targetIdx].flags & TARGETF_CARRIER)) &&
            objectToScreen(targetObjectTable[targetIdx].mapX, targetObjectTable[targetIdx].mapY, &screenX, &screenY)) {
            blitSprite(screenX - 1, screenY - 1, 0xb0, 0, 4, 4, 0);
        }
    }
    for (targetIdx = 0; targetIdx < 2; targetIdx++) {
        if (!(ownAircraftFlags & (PLAYERF_PRIMARY_DONE >> targetIdx)) &&
            objectToScreen(waypoints[targetIdx + WAYPT_PRIMARY].mapX, waypoints[targetIdx + WAYPT_PRIMARY].mapY, &screenX, &screenY)) {
            blitSprite(screenX - 1, screenY - 1, 0xa8, 0, 4, 4, 0);
        }
    }
}

void redrawTacMap(int centerX, int centerY) {
    leftScreenDisplayState = MAPMODE_MAP;
    if (cockpitVisible == 0) {
        return;
    }
    renderTacMapContent(centerX, centerY);
    gfx_captureToImage(g_eg2dBacking, pageFront->page, MAP_PANEL_X1, MAP_PANEL_Y1, MAP_PANEL_X1, MAP_PANEL_Y1, MAP_PANEL_WIDTH - 1, MAP_PANEL_HEIGHT - 1);
    restoreMapPanelBothPages();
}

/* Per-frame tac-map render for renderers that do NOT retain the 2D overlay
 * (the GL backend rebuilds its native vector/quad stream every present). The
 * software backend keeps the cached-into-backing model instead (redrawTacMap +
 * the per-frame marker patch in updateMission); this path re-emits the whole map —
 * terrain fills/lines as native polygons/vectors, all markers as textured quads —
 * into the current frame's stream, so it stays crisp at the window resolution
 * without touching g_eg2dBacking. Called from renderView inside the vector
 * frame; the player marker is drawn here (no restore-from-backing patch). */
void renderTacMapOverlay(void) {
    int16 sx, sy;
    if (cockpitVisible == 0 || leftScreenDisplayState != MAPMODE_MAP) {
        return;
    }
    renderTacMapContent(jetCoarsePosX, jetCoarsePosY);
    if (objectToScreen(jetCoarsePosX, jetCoarsePosY, &sx, &sy)) {
        blitSprite(sx - 1, sy - 1, ((ourHeading + 0x1000) >> 0xd & 7) * 4 + 164, 4, 4, 4, 0);
    }
}

void zoomIn(void) {
    if (curViewNo & VIEWF_EXTERNAL) {
        externalCamDist--;
    } else {
        if (leftScreenDisplayState == MAPMODE_MAP && mapZoomLevel < 9) {
            mapZoomLevel++;
            redrawTacMap(jetCoarsePosX, jetCoarsePosY);
        }
        if (leftScreenDisplayState == MAPMODE_RADAR) {
            radarScopeRange++;
        }
    }
}

void zoomOut(void) {
    if (curViewNo & VIEWF_EXTERNAL) {
        externalCamDist++;
    } else {
        if (leftScreenDisplayState == MAPMODE_MAP && mapZoomLevel > 2) {
            mapZoomLevel--;
            redrawTacMap(jetCoarsePosX, jetCoarsePosY);
        }
        if (leftScreenDisplayState == MAPMODE_RADAR && radarScopeRange != 0) {
            radarScopeRange--;
        }
    }
}

int mapXToScreen(int mapX) {
    return ((mapX - mapCenterX) >> (10 - mapZoomLevel)) + 60;
}

int mapYToScreen(int mapY) {
    return (((mapY - mapCenterY) >> (10 - mapZoomLevel)) * 3 >> 2) + 140;
}

int plotMapObject(int mapX, int mapY, int color, int big) {
    int screenX, screenY;
    if (leftScreenDisplayState != MAPMODE_MAP || cockpitVisible == 0) {
        return 0;
    }
    screenX = mapXToScreen(mapX);
    screenY = mapYToScreen(mapY);
    if (color != -1 && screenX >= scopeClipBoundXMin && screenX < scopeClipBoundXMax - 1 && screenY >= scopeClipBoundYMin && screenY < scopeLimitBoundYMax - 1) {
        drawColorPoint(screenX, screenY, color);
        if (big != 0) {
            drawColorPoint(screenX + 1, screenY, color);
            drawColorPoint(screenX, screenY + 1, color);
            drawColorPoint(screenX + 1, screenY + 1, color);
        }
        return 0;
    } else {
        return 1;
    }
}

int objectToScreen(int mapX, int mapY, int16 *outScreenX, int16 *outScreenY) {
    if (cockpitVisible == 0) {
        return 0;
    }
    *outScreenX = (int16)mapXToScreen(mapX);
    *outScreenY = (int16)mapYToScreen(mapY);
    if (scopeClipBoundXMin < *outScreenX && scopeClipBoundXMax - 1 > *outScreenX &&
        scopeClipBoundYMin < *outScreenY && scopeLimitBoundYMax - 1 > *outScreenY) {
        return 1;
    } else {
        return 0;
    }
}

int readMapPixelColor(int mapX, int mapY) {
    int screenX, screenY, color;
    if (leftScreenDisplayState != MAPMODE_MAP) return 0;
    screenX = mapXToScreen(mapX);
    screenY = mapYToScreen(mapY);
    screenX = clampRange((int16)screenX, scopeClipBoundXMin, scopeClipBoundXMax);
    screenY = clampRange((int16)screenY, scopeClipBoundYMin, scopeLimitBoundYMax);
    color = -1;
    if (screenX > scopeClipBoundXMin && screenX < scopeClipBoundXMax && screenY > scopeClipBoundYMin && screenY < scopeLimitBoundYMax) {
        color = readScreenPixel(screenX, screenY);
    }
    return color;
}

void drawMapRangeArc(int centerX, int centerY, int radius, int color, int connectLines, int startAngle, int endAngle) {
    int angleFixed, dashX = 0, dashBearing, x, dashY = 0, y;

    if (endAngle < startAngle) {
        startAngle += 0x100;
    }
    setDrawColor(color);
    for (dashBearing = startAngle; dashBearing <= endAngle; dashBearing += 0x10) {
        angleFixed = dashBearing << 8;
        x = sinMul((int16)angleFixed, (int16)radius) + centerX;
        y = centerY - cosMul((int16)angleFixed, (int16)radius);
        if ((unsigned)x > 0xC000u) {
            x = 0;
        }
        if ((unsigned)y > 0xC000u) {
            y = 0;
        }
        if (dashBearing != startAngle && connectLines != 0) {
            drawMapLine(x, y, dashX, dashY);
        } else {
            plotMapObject(x, y, color, 0);
        }
        dashX = x;
        dashY = y;
    }
}

void drawMapLine(int x1, int y1, int x2, int y2) {
    drawClippedLineRegion(mapXToScreen(x1), mapYToScreen(y1), mapXToScreen(x2), mapYToScreen(y2), scopeClipBoundXMin, scopeClipBoundXMax, scopeClipBoundYMin, scopeLimitBoundYMax, 1);
}

void drawScreenLineBothPages(int x1, int y1, int x2, int y2) {
    drawClippedLineRegion(x1, y1, x2, y2, 0, SCREEN_MAXX, 0, SCREEN_MAXY, 1);
}

void drawViewportLine(int x1, int y1, int x2, int y2) {
    int viewHeight, viewWidth;

    viewWidth = pageFront->clipRight - pageFront->clipLeft + 1;
    viewHeight = pageFront->clipBottom - pageFront->clipTop + 1;
    gfx_setBlitOffset(gfx_calcRowAddr(pageFront->clipLeft, pageFront->clipTop));
    clipMaxX = (int16)(viewWidth - 1);
    clipMaxY = (int16)(viewHeight - 1);
    gfx_setColor(pageFront->color);
    lineX1 = (int16)x1;
    lineY1 = (int16)y1;
    lineX2 = (int16)x2;
    lineY2 = (int16)y2;
    drawClipLineGlobal();
}
