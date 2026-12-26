#ifndef F15_SE2_EGTACMAP
#define F15_SE2_EGTACMAP
/* public interface of egtacmap.c */
#include "egtypes.h"

void clearStatusPanel();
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
void drawFullscreenLine(int x1, int y1, int x2, int y2);
void drawViewportLine(int x1, int y1, int x2, int y2);
void drawClippedLineRegion(int x1, int y1, int x2, int y2, int clipLeft, int clipRight, int clipTop, int clipBottom, int drawBothPages);
void drawHudViewLine(int, int, int, int);
void drawHudViewLineF(float x1, float y1, float x2, float y2);
void setDrawColor(int);
void fillRectBoth(int x1, int y1, int x2, int y2);
void switchIndicatorColor(int indicatorIdx, int color);
void fillPanelBox(int, int);
void drawStringBothPages(const char *, int, int, int);
void drawStringActivePage(const char *, int, int, int);
void drawNumber(int, int, int, int);
void hudMessage(const char *src);
void setTimedMessage(char *message);

#endif /* F15_SE2_EGTACMAP */
