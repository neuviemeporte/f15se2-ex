/*
 * egfarbuf.c - Runtime buffer for 3D world/model data.
 *
 * world3dData is one contiguous buffer split into two regions:
 *   - [0 .. AIRCRAFT_MODELS_OFFSET-1]  3D region/object data  (world3dData region)
 *   - [AIRCRAFT_MODELS_OFFSET .. end]  15FLT.3D3 aircraft models (aircraftModels region)
 *
 * aircraftModels is defined in egdata.h as a view into this buffer at the fixed offset,
 * so the +AIRCRAFT_MODELS_OFFSET spacing that shapeDataOffset() depends on is
 * guaranteed by construction rather than by linker placement.
 */

#include "egtypes.h"
#include "egdata.h"

char far world3dData[WORLD3D_DATA_SIZE];
