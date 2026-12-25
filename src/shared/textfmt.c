/*
 * textfmt.c - centered text, string width, and integer-to-string (my_ltoa/my_itoa)
 */

#include "common.h"

#include "../pointers.h"
#include <dos.h>

extern int16 FAR gfx_setFont(uint16 ch, uint16 font);

void drawStringCentered(int16 *page, const char *str, int16 startx, int16 y, int16 endx) {
    int16 width;
    width = stringWidth(page, str);
    drawStringAt(page, str, (endx - width) / 2 + startx, y);
}

int16 stringWidth(int16 *page, const char *str) {
    int16 n;
#ifdef BUGFIX
    const char *l; // clang errors due to wrong type but char does change the binary
#else
    const uint8 *l;
#endif
    int16 j;
    l = str;
    j = page[6];
    n = 0;
    while (*l != '\0') {
        n += gfx_setFont(*(l++), j);
    }
    return n;
}

void my_ltoa(int32 value, char *buf) {
    int8 i, k;
#ifdef BUGFIX
    char *out;
#else
    int8 *out;
#endif
    int8 digits[6];
    out = buf;
    if (value < 0) {
        value = -value;
        *out = '-';
        out++;
    }
    digits[0] = value % 0xa;
    value /= 0xa;
    digits[1] = value % 0xa;
    value /= 0xa;
    digits[2] = value % 0xa;
    value /= 0xa;
    digits[3] = value % 0xa;
    value /= 0xa;
    digits[4] = value % 0xa;
    value /= 0xa;
    digits[5] = value % 0xa;
    i = 0;
    for (k = 5; k > 0; k--) {
        if (digits[k] != 0) break;
    }
    do {
        if (k == 2 && i == 1) {
            *out = ',';
            out++;
        }
        *out = digits[k] + '0';
        i = 1;
        out++;
    } while (--k >= 0);
    *out = '\0';
}

void my_itoa(int16 value, char *buf) {
    int8 digits[6];
    int8 i, k;
    char *out;
    out = buf;
    if (value < 0) {
        value = -value;
        *out = 0x2d;
        out++;
    }
    digits[0] = value % 0xa;
    value /= 0xa;
    digits[1] = value % 0xa;
    value /= 0xa;
    digits[2] = value % 0xa;
    value /= 0xa;
    digits[3] = value % 0xa;
    value /= 0xa;
    digits[4] = value % 0xa;
    value /= 0xa;
    digits[5] = value % 0xa;
    i = 0;
    for (k = 5; k > 0; k--) {
        if (digits[k] != 0) break;
    }
    do {
        if (k == 2 && i == 1) {
            *out = 0x2c;
            out++;
        }
        *out = digits[k] + 0x30;
        i = 1;
        out++;
    } while (--k >= 0);
    *out = 0;
}
