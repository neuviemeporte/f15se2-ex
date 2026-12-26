#include "inttype.h"
#include "offsets.h"
#include "comm.h"
#include "shared/common.h"
#include "gfx.h"
#include "slot.h"
#include "const.h"

#include "log.h"
#include "stdata.h"
#include "stinit.h"
#include "strand.h"

#include <stdio.h>
#include <dos.h>

void initGraphics() {
    seedRandom();
    misc_clearKeyFlags();
}
