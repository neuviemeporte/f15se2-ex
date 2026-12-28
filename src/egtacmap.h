#ifndef F15_SE2_EGTACMAP
#define F15_SE2_EGTACMAP
#include "inttype.h"
#include "egtypes.h"
/* public interface of egtacmap.c */

void renderHudFrame(void);
void clearRadarPanel();
void setActivePanel(int);
void refreshActivePanel(int panelId);
void initTacMapView(void);
void redrawTacMap(int, int);
void renderTacMapOverlay(void);
void zoomIn(void);
void zoomOut(void);
int plotMapObject(int mapX, int mapY, int color, int big);
int readMapPixelColor(int mapX, int mapY);
void drawMapRangeArc(int, int, int, int, int, int, int);
void drawScreenLineBothPages(int x1, int y1, int x2, int y2);
void drawViewportLine(int x1, int y1, int x2, int y2);
int objectToScreen(int mapX, int mapY, int16 *outScreenX, int16 *outScreenY);

#endif /* F15_SE2_EGTACMAP */
