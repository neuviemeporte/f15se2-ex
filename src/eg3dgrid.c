// seg000 debug code (/Zi)
#include "eg3dgrid.h"
#include "egdata.h"
#include "egtypes.h"
#include "offsets.h"

/* g_lodGridDim: per-LOD grid dimension (cells per side) used as the process3dg
   bounds check, indexed by LOD level (0..4). */
extern const int16 g_lodGridDim[5] = {0x400, 0x100, 0x40, 0x10, 8};

int16 process3dg(int16 lod, int16 col, int16 row) {
    if (lod == 4) {
        col += 2;
        row += 2;
    }
    if (col < 0 || row < 0 || col >= g_lodGridDim[lod] || row >= g_lodGridDim[lod]) {
        return 0;
    }
    switch (lod) {
    case 4:
        return gridResWorld[col + (row << 3)];
    case 3:
        return gridRes3[col + (row << 4)];
    case 2:
        return gridRes2[(col & 3) + ((row & 3) << 2) + (process3dg(3, col >> 2, row >> 2) << 4)];
    case 1:
        return gridRes1[(col & 3) + ((row & 3) << 2) + (process3dg(2, col >> 2, row >> 2) << 4)];
    case 0:
        return gridRes0[(col & 3) + ((row & 3) << 2) + (process3dg(1, col >> 2, row >> 2) << 4)];
    }
}
