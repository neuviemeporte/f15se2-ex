/* enmisc.c — split from enmain.c (loadWorldStrings + helpers), compiled with /Gs */
#include "gfx.h"
#include <dos.h>
#include "offsets.h"
#include "log.h"
#include "shared/common.h"
#include <stdlib.h>
#include "endata.h"
#include "enmisc.h"

void loadWorldStrings(void) {
    int strIdx;
    int pos;
    /* World data is already in the END globals (worldExportToEnd, at mission end);
     * just (re)build the place-name pointer table over worldStringBuf. */
    worldStrings[0] = worldStringBuf;
    strIdx = 1;
    pos = 0;
    while (pos < 749) {
        if (worldStringBuf[pos] == '\0' && strIdx < 100) {
            worldStrings[strIdx++] = &worldStringBuf[pos + 1];
        }
        pos++;
    }
    while (strIdx < 100) worldStrings[strIdx++] = &worldStringBuf[749]; /* empty */
}
