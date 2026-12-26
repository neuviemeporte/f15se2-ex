#ifndef F15_SE2_STGEN
#define F15_SE2_STGEN
/* mission generator (stgen.c) */
#include "inttype.h"

int16 mystrlen(const char *str);
/* Returns false, after telling the player, when the theater files are damaged. */
bool missionGenerate(void);
char *getItemCoordStr(int16);
void buildTargetLabel(int16 idx);

#endif /* F15_SE2_STGEN */
