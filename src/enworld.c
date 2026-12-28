/* enworld.c — world data reading */
#include "endata.h"
#include "enworld.h"

/* The world is what egame left in shared/globals.h. Only the names are looked up again, as egame adds one of its own. */
void loadWorld(void) {
    int nameIdx, i;
    placeNames[0] = worldStrBuf;
    nameIdx = 1;
    for (i = 0; i < WORLD_BUFSZ - 1; i++) {
        if (worldStrBuf[i] == '\0' && nameIdx < PLACE_NAME_COUNT) {
            placeNames[nameIdx++] = &worldStrBuf[i + 1];
        }
    }
    while (nameIdx < PLACE_NAME_COUNT) placeNames[nameIdx++] = &worldStrBuf[WORLD_BUFSZ - 1]; /* empty */
}
