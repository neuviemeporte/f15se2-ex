#ifndef F15_SE2_STCODE
#define F15_SE2_STCODE
/* routines that were assembly in the original */
#include "inttype.h"
#include <dos.h>

typedef struct SDL_IOStream SDL_IOStream;

int checkQuitFlag();
void picBlit(SDL_IOStream *handle, int unk);
void mystrcat(char *dst, const char *src);
void nearmemset(void *dst, char value, int16 count);
void dos_printstring(const char *str);
int16 loadOverlay(const char *filename);
void clearRect(int16 *buf, int16 x, int16 y, int16 maxx, int16 maxy);
void drawLineWrapper();
void decodePic(SDL_IOStream *handle, int segment);
void doNothing2(const char *msg, int a, int b, int c);
void far pollJoystick();
void far copyJoystickData(uint8 FAR *ptr);

#endif /* F15_SE2_STCODE */
