#ifndef F15_SE2_EGDRAW
#define F15_SE2_EGDRAW
/* lines, boxes, text and messages (egdraw.c) */
#include "inttype.h"

void drawClippedLineRegion(int x1, int y1, int x2, int y2, int clipLeft, int clipRight, int clipTop, int clipBottom, int drawBothPages);
void drawHudViewLine(int, int, int, int);
void drawHudViewLineF(float x1, float y1, float x2, float y2);
void setDrawColor(int);
void fillRectBoth(int x1, int y1, int x2, int y2);
void drawColorPoint(int, int, int);
void switchIndicatorColor(int indicatorIdx, int color);
void drawPanelText(int, const char *, int);
void fillPanelBox(int, int);
void drawStringBothPages(const char *, int, int, int);
void drawStringActivePage(const char *, int, int, int);
void drawNumber(int, int, int, int);
int readScreenPixel(int screenX, int screenY);
void showTopMessage(const char *src);
void showBottomMessage(char *message);
int weaponEffectOnTarget(int weaponIdx, int targetIdx);

#endif /* F15_SE2_EGDRAW */
