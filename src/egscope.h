#ifndef F15_SE2_EGSCOPE
#define F15_SE2_EGSCOPE
#include "inttype.h"
/* public interface of egscope.c */

void drawRadarScope(char page);
void blitSprite(int destX, int destY, int srcX, int srcY, int spriteWidth, int spriteHeight, int transparent);
void restoreMapPanelBothPages();
void restoreMapPanelActivePage();

#endif /* F15_SE2_EGSCOPE */
