/*
 * common.h - Declarations for functions shared between start.exe and end.exe
 */
#ifndef COMMON_H
#define COMMON_H

#include "../inttype.h"
#include "../const.h"
#include <stddef.h>

typedef struct SDL_IOStream SDL_IOStream;

/* program teardown - cleanup.c */
void cleanup(void);

/* string drawing - drawstr.c */
void drawStringAt(int16 *pageNum, const char *string, int16 x, int16 y);

/* Optional per-string recorder: when non-NULL, drawStringAt reports every string it
 * draws (final position + current colour/font) so a screen can rebuild its text as a
 * per-frame overlay scene rather than have it bake once into the page. Only the START
 * briefing sets this (to layer live text over the HD room); NULL everywhere else, so
 * END/flight text bakes as before. */
extern void (*g_textRecorder)(const char *str, int x, int y, int color, int font);

/* text layout & number formatting - textfmt.c */
void drawStringCentered(int16 *page, const char *str, int16 startx, int16 y, int16 endx);
int16 stringWidth(int16 *page, const char *str);
void my_ltoa(int32 value, char *buf);
void my_itoa(int16 value, char *buf);

/* file/picture wrappers & strcpy - filepic.c */
SDL_IOStream *openFileWrapper(const char *filename, int mode);
void closeFileWrapper(SDL_IOStream *handle);
void mystrcpy(char *dest, const char *source);
void loadPic(const char *filename, int segment);
void openShowPic(const char *filename, int page);
void showPicFile(SDL_IOStream *handle, int pageNum);

/* functions provided by file_io.c - case-insensitive asset I/O */
SDL_IOStream *openFile(const char *filename, int mode);
void fileClose(SDL_IOStream *handle);
size_t fileRead(void *ptr, size_t size, size_t count, SDL_IOStream *handle);
void setSavePath(const char *path);
bool readSaveFile(const char *filename, void *dst, size_t size, bool fromGameDir);
bool writeSaveFile(const char *filename, const void *data, size_t size);
/* SDL-backed raw read; a negative count reads the rest of the stream. */
int fileReadRaw(SDL_IOStream *handle, void *dst, int count);

/* picimpl.c work data */
extern uint8 picDecodedRowBuf[320];

/* functions provided by miscimpl.c */
void intDispatch(int16 intNum, uint8 *inRegs, uint8 *outRegs);
void restoreCbreakHandler(void);
void installCBreakHandler(void);
int getTimeOfDay(void);

/* functions provided by timer.c */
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

#endif /* COMMON_H */
