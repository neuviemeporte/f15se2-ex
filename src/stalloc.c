/* Memory allocation */
#include "stalloc.h"
#include "stcode.h"
#include "stdata.h"
#include "sttypes.h"
#include "shared/common.h"
#include "log.h"

#include <dos.h>

uint16 allocBuffer(int16 size) {
    uint16 segment;
    Log(("allocBuffer(): Allocating buffer of size %u", size));
    if ((segment = dos_alloc(size)) < DOS_ERROR_RMDIR) {
        cleanup();
        dos_printstring("Insufficient system memory - AllocBuffer$");
        exit(0);
    }
    Log(("allocBuffer(): Allocated @ 0x%x", segment));
    return segment;
}
