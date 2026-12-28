/*
 * miscimpl.c - small routines that were assembly in the original; shared between start, egame and end
 */

#include "../inttype.h"
#include <time.h>

int getTimeOfDay(void) {
    return (int)((unsigned long)((double)time(NULL) * 18.2065) & 0xFFFF);
}

int16 checkDiskALabel(void) {
    return -1;
}
