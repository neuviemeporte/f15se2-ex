#ifndef F15_SE2_EGUI
#define F15_SE2_EGUI
#include "inttype.h"
/* public interface of egui.c */

void drawTacticalMap(char page);
void blitSprite(int destX, int destY, int srcX, int srcY, int spriteWidth, int spriteHeight, int transparent);
void restoreScopePanel();
void captureScopePanel();

#endif /* F15_SE2_EGUI */
