#ifndef F15_SE2_STGEN
#define F15_SE2_STGEN
/* mission generator (stgen.c) */
#include "inttype.h"

/* Returns false, after telling the player, when the theater files are damaged. */
bool loadWorldAndGenerateMission(void);
char *getTargetCoordStr(int16);
void stBuildTargetLabel(int16 idx);

#endif /* F15_SE2_STGEN */
