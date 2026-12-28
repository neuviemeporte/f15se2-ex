#ifndef F15_SE2_STMISSN
#define F15_SE2_STMISSN
/* mission select/decode (stmissn.c) */
#include "inttype.h"

void selectMission(void);
int16 askRepeatMission(void);
void checkDiskA(void);
void showDecodingMessage(void);
/* Show a load error on the briefing board and wait for a key. */
void showMissionError(const char *msg);
void showMissionBriefing(void);
int16 readMenuInput();

/* End the HD briefing scene: stop recording text, drop the recorder + repaint hook.
 * Call once the briefing board is no longer shown (START handing off to EGAME). */
void briefingSceneEnd(void);

#endif /* F15_SE2_STMISSN */
