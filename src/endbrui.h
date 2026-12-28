#ifndef F15_SE2_ENDBRUI
#define F15_SE2_ENDBRUI
/* debrief briefing/scoring/menu (endbrui.c) */
#include "inttype.h"
#include "endtypes.h"

void replayToNextEvent(struct PageDesc *gfxPage);
void debriefPresent(void); /* compose+present the debrief map (HD-aware map, path, markers) */
void menuLabelsReset(void);
long calcMissionScore(int lastRecord);
void initMenu(MenuItem *items, int itemCount, int cursorStartX, int cursorStartY, struct PageDesc *gfxPage);
int selectMenuItem(MenuItem *items, int itemCount, const struct CursorBounds *cursorBounds, struct PageDesc *gfxPage);

#endif /* F15_SE2_ENDBRUI */
