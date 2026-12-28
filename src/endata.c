/* endata.c - the data that no single file of END owns */
#include "inttype.h"
#include "struct.h"
#include "endata.h"

/* For putting texts together */
char enStringBuffer[100];
/* Which entry of missionTrackRecords is shown */
int trackReplayPosition;
int totalEvents;
/* Whose territory an ejected pilot came down in: 0 for the enemy's, see mapCellSides. 3 if the pilot didn't eject */
int endSide;
/* The next event to show is the first one again */
char doReplayRestart;
int32 totalPoints;
int spriteSheetBufPtr;
int16 enNightMode;

/* What debriefPresent() draws, see endata.h */
char blinkMarker;
int pathExtent;
int g_dbiconsBuf;
