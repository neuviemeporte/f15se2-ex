/*
 * memory.c - allocate buffers or give up; shared between start.exe and end.exe
 */

#include "common.h"
#include "../log.h"

#include <stdlib.h>

uint16 allocBuffer(int16 size) {
    uint16 segment;
    Log(("allocBuffer(): Allocating buffer of size %u", size));
    if ((segment = dos_alloc(size)) < 0x10) {
        cleanup();
        dos_printstring("Insufficient system memory - AllocBuffer$");
        exit(0);
    }
    Log(("allocBuffer(): Allocated @ 0x%x", segment));
    return segment;
}

/* only end.exe uses this */
void freeBuffer(uint16 segment) {
    if (dos_free(segment) != 0) {
        cleanup();
        dos_printstring("Buffer dealloc error$");
        exit(0);
    }
}
