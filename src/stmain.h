#ifndef F15_SE2_STMAIN
#define F15_SE2_STMAIN
/* start-up, keyboard and picture helpers (stmain.c) */
#include "inttype.h"
#include "struct.h"

void initGraphics(void);
void clearKeybuf(void);
void stWaitForKeyOrJoy(void);
int pollKeyOrJoy(void);
void waitRetraces(int16 iter);
void showPic640(const char *filename);

#endif /* F15_SE2_STMAIN */
