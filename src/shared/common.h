/*
 * common.h - Declarations for functions shared between start, egame and end
 */
#ifndef COMMON_H
#define COMMON_H

#include "../inttype.h"
#include "../const.h"
#include "../struct.h"
#include <dos.h>
#include <stddef.h>

typedef struct SDL_IOStream SDL_IOStream;

/* program teardown - cleanup.c */
void cleanup(void);

/* text, numbers, random - text.c */
void drawStringAt(struct PageDesc *page, const char *str, int16 x, int16 y);
void drawWrappedText(struct PageDesc *page, char *str, uint16 maxWidth, int16 x, int16 y, int16 lineHeight);
void drawStringCentered(struct PageDesc *page, const char *str, int16 startx, int16 y, int16 endx);
int16 stringWidth(struct PageDesc *page, const char *str);
void formatLong(int32 value, char *buf);
void formatInt(int16 value, char *buf);
void seedRandom(void);
int16 randomBelow(uint16 limit);

/* Optional per-string recorder: when non-NULL, drawStringAt reports every string it
 * draws (final position + current colour/font) so a screen can rebuild its text as a
 * per-frame overlay scene rather than have it bake once into the page. Only the START
 * briefing sets this (to layer live text over the HD room); NULL everywhere else, so
 * END/flight text bakes as before. */
extern void (*g_textRecorder)(const char *str, int x, int y, int color, int font);

/* rectangles and lines - gfx_impl.c */
void clearRect(struct PageDesc *page, int16 x1, int16 y1, int16 x2, int16 y2);
void drawClipLine(void);

/* joystick - joystick.c */
void far pollJoystick(void);

/* files - files.c, and file_io.c, which finds the assets whatever the case of their name */
SDL_IOStream *openFileWrapper(const char *filename, int mode);
void closeFileWrapper(SDL_IOStream *handle);
SDL_IOStream *openFile(const char *filename, int mode);
void closeFile(SDL_IOStream *handle);
size_t fileRead(void *ptr, size_t size, size_t count, SDL_IOStream *handle);
/* SDL-backed raw read; a negative count reads the rest of the stream. */
int fileReadRaw(SDL_IOStream *handle, void *dst, int count);
void setSavePath(const char *path);
bool readSaveFile(const char *filename, void *dst, size_t size, bool fromGameDir);
bool writeSaveFile(const char *filename, const void *data, size_t size);

/* pictures - pictures.c, picimpl.c */
void openShowPic(const char *filename, int page);
void showPicFile(SDL_IOStream *handle, int pageNum);
void loadPic(const char *filename, int segment);
void decodePic(SDL_IOStream *handle, int segment);
extern uint8 picDecodedRowBuf[320];

/* timer - timer.c, miscimpl.c */
extern uint8 timerCounter;
extern uint8 timerCounter2;
extern uint8 timerCounter3;
extern uint8 timerCounter4;
extern uint8 timerHandlerInstalled;
void setTimerIrqHandler(void);
void restoreTimerIrqHandler(void);
/* Advance the 60 Hz tick counters from the monotonic clock (call while polling
 * a timerCounter); timerYield also sleeps a touch so the wait doesn't peg a core. */
void timerPump(void);
void timerYield(void);
int getTimeOfDay(void);

#endif /* COMMON_H */
