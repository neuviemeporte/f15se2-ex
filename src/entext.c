/* entext.c — text rendering, compiled with /Gs /Zi */
#include "slot.h"
#include <string.h>
#include "offsets.h"
#include "pointers.h"
#include "log.h"
#include "shared/common.h"
#include "entext.h"

void drawWrappedText(int16 *page, char *str, uint16 maxWidth, int16 x, int16 y, int16 lineHeight) {
    int16 fontId;
    char *lineStart;
    char *strStart;
    int16 unusedC, charCount;
#ifdef BUGFIX
    char *scanPos;
#else
    uint8 *scanPos;
#endif
    uint16 lineWidth;
    int8 moreText;
    char buf[1000];

    (void)unusedC;

    strStart = str;
    lineStart = str;
    scanPos = str;
    fontId = page[6];
    page[5] = y;
    moreText = 1;
    do {
        if (moreText == 0) {
            return;
        }
        lineWidth = charCount = 0;
        while (lineWidth < maxWidth && *scanPos != '\0' && *scanPos != '\r' && *scanPos != '\n') {
            lineWidth += gfx_setFont(*scanPos++, fontId);
            charCount++;
        }
        if (lineWidth >= maxWidth) {
            scanPos--;
            charCount--;
        }
        while (*scanPos != ' ' && *scanPos != '\0' &&
               *scanPos != '\r' && *scanPos != '\n' && *scanPos != '-' &&
               scanPos > strStart) {
            scanPos--;
            charCount--;
        }
        if (*scanPos == '-') {
            charCount++;
        }
        if (*scanPos == '\0') {
            moreText = 0;
        }
        if (charCount != 0) {
            memcpy(buf, lineStart, charCount);
            buf[charCount] = 0;
            page[4] = x;
            gfx_drawString(page, buf);
            page[5] += lineHeight;
            if (*scanPos == '\r') {
                page[5] += 2;
            }
        }
        scanPos++;
        lineStart = scanPos;
    } while (1);
}
