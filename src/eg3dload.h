#ifndef F15_SE2_EG3DLOAD
#define F15_SE2_EG3DLOAD
/* public interface of eg3dload.c */
#include "egtypes.h"

/* The loaders show a message and return false when a file is damaged. */
bool load3DAll();
void printBadModel(const char *fileName, int shape);
void printError(const char *);
void strcpyFromDot(char *dst, const char *src);

#endif /* F15_SE2_EG3DLOAD */
