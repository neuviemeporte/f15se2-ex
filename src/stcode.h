#ifndef F15_SE2_STCODE
#define F15_SE2_STCODE
/* assembly routines in stcode.asm called from C */
#include "inttype.h"
#include "pointers.h"
#include <dos.h>
#include <string.h>

/* the rest is in shared/common.h */
void picBlit(int16 handle, int16 page);
int16 doFcbSearch(void);
void doNothing2(const char *msg, int16 a, int16 b, int16 c);

#endif /* F15_SE2_STCODE */
