#ifndef F15_SE2_STMISSN
#define F15_SE2_STMISSN
/* mission select/decode (stmissn.c) */
#include "inttype.h"

void clearKeybuf(void);
void waitMdaCgaStatus(int16 iter);
void showPic640(const char *filename);
void missionSelect(void);
int16 askRepeatMission(void);
void checkDiskA(void);
void missionDecode(void);
/* Show a load error on the briefing board and wait for a key. */
void showMissionError(const char *msg);
void printMission(void);
int16 pollMenuInput();

/* End the HD briefing scene: stop recording text, drop the recorder + repaint hook.
 * Call once the briefing board is no longer shown (START handing off to EGAME). */
void briefingSceneEnd(void);

#endif /* F15_SE2_STMISSN */
