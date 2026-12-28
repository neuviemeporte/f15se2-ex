/*
 * text.c - drawing text, formatting numbers and random numbers; shared between start and end
 */
#include "common.h"
#include "gfx.h"
#include "struct.h"

#include <dos.h>
#include <stdlib.h>
#include <string.h>

void (*g_textRecorder)(const char *str, int x, int y, int color, int font) = 0;

void drawStringAt(struct PageDesc *page, const char *str, int16 x, int16 y) {
    page->x = x;
    page->y = y;
    if (g_textRecorder) g_textRecorder(str, x, y, page->color, page->font);
    gfx_drawString(page, str);
}

void drawWrappedText(struct PageDesc *page, char *str, uint16 maxWidth, int16 x, int16 y, int16 lineHeight) {
    int16 fontId;
    char *lineStart;
    char *strStart;
    int charCount;
    char *scanPos;
    uint16 lineWidth;
    int8 moreText;
    char buf[1000];

    strStart = str;
    lineStart = str;
    scanPos = str;
    fontId = page->font;
    page->y = y;
    moreText = 1;
    while (moreText != 0) {
        charCount = 0;
        lineWidth = 0;
        while (lineWidth < maxWidth && *scanPos != '\0' && *scanPos != '\r' && *scanPos != '\n') {
            lineWidth = (uint16)(lineWidth + gfx_charWidth(*scanPos++, fontId));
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
            page->x = x;
            gfx_drawString(page, buf);
            page->y += lineHeight;
            if (*scanPos == '\r') {
                page->y += 2;
            }
        }
        scanPos++;
        lineStart = scanPos;
    }
}

void drawStringCentered(struct PageDesc *page, const char *str, int16 startx, int16 y, int16 endx) {
    int16 width;
    width = stringWidth(page, str);
    drawStringAt(page, str, (int16)((endx - width) / 2 + startx), y);
}

int16 stringWidth(struct PageDesc *page, const char *str) {
    int16 strWidth;
    const char *ptr;
    int16 fontId;
    ptr = str;
    fontId = page->font;
    strWidth = 0;
    while (*ptr != '\0') {
        strWidth = (int16)(strWidth + gfx_charWidth(*(ptr++), fontId));
    }
    return strWidth;
}

void formatLong(int32 value, char *buf) {
    int8 hasDigit, digitNo;
    char *out;
    int8 digits[6];
    out = buf;
    if (value < 0) {
        value = -value;
        *out = '-';
        out++;
    }
    digits[0] = (int8)(value % 10);
    value /= 10;
    digits[1] = (int8)(value % 10);
    value /= 10;
    digits[2] = (int8)(value % 10);
    value /= 10;
    digits[3] = (int8)(value % 10);
    value /= 10;
    digits[4] = (int8)(value % 10);
    value /= 10;
    digits[5] = (int8)(value % 10);
    hasDigit = 0;
    for (digitNo = 5; digitNo > 0; digitNo--) {
        if (digits[digitNo] != 0) break;
    }
    do {
        if (digitNo == 2 && hasDigit == 1) {
            *out = ',';
            out++;
        }
        *out = digits[digitNo] + '0';
        hasDigit = 1;
        out++;
    } while (--digitNo >= 0);
    *out = '\0';
}

void formatInt(int16 value, char *buf) {
    int8 digits[6];
    int8 hasDigit, digitNo;
    char *out;
    out = buf;
    if (value < 0) {
        value = (int16)(-value);
        *out = '-';
        out++;
    }
    digits[0] = (int8)(value % 10);
    value /= 10;
    digits[1] = (int8)(value % 10);
    value /= 10;
    digits[2] = (int8)(value % 10);
    value /= 10;
    digits[3] = (int8)(value % 10);
    value /= 10;
    digits[4] = (int8)(value % 10);
    value /= 10;
    digits[5] = (int8)(value % 10);
    hasDigit = 0;
    for (digitNo = 5; digitNo > 0; digitNo--) {
        if (digits[digitNo] != 0) break;
    }
    do {
        if (digitNo == 2 && hasDigit == 1) {
            *out = ',';
            out++;
        }
        *out = digits[digitNo] + '0';
        hasDigit = 1;
        out++;
    } while (--digitNo >= 0);
    *out = '\0';
}

void seedRandom() {
    srand(getTimeOfDay());
}

/* A random number from 0 to limit - 1 */
int16 randomBelow(uint16 limit) {
    /* The scaling needs a rand() of 15 bits, as it was on DOS. */
    return (int16)(((rand() & 0x7fff) * (int32)limit) >> 0xf);
}
