#ifndef F15_SE2_STCODE
#define F15_SE2_STCODE
/* what only start uses of the shared routines, the rest is in shared/common.h */
#include "inttype.h"

typedef struct SDL_IOStream SDL_IOStream;

void picBlit(SDL_IOStream *handle, int page);
int16 checkDiskALabel(void);

#endif /* F15_SE2_STCODE */
