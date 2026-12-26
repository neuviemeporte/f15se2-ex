#ifndef F15_SE2_ENDCODE
#define F15_SE2_ENDCODE
#include "inttype.h"
#include <dos.h>
/* routines that were assembly in the original */

typedef struct SDL_IOStream SDL_IOStream;

void decodePic(SDL_IOStream *handle, int segment);
void dos_printstring(const char *str);
SDL_IOStream *createFile(const char *name, int mode);
extern void far pollJoystick(void);
void drawLineWrapper(void);
void clearRect(int16 *page, int16 y1, int16 x1, int16 x2, int16 y2);
void mystrcat(char *dst, const char *src);
void decodePicRaw(SDL_IOStream *handle, int segment);
extern void far copyJoystickData(uint8 far *data);

#endif /* F15_SE2_ENDCODE */
