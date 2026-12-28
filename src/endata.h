#ifndef F15_SE2_ENDATA
#define F15_SE2_ENDATA
/* The globals that more than one file of end uses. Uninitialised ones are in endata.c, others in one of those files,
 * or with start and egame, which end has these in common with. */
#include "inttype.h"
#include "struct.h"
#include "comm.h"
#include "shared/globals.h"
#include "endtypes.h"

extern uint8 timerCounter;
extern int16 lineX1;
extern int16 lineY1;
extern int16 lineX2;
extern int16 lineY2;
extern int16 clipMaxX;
extern int16 clipMaxY;
extern int32 totalPoints;
extern const int mapViewX1;
extern const int mapViewY1;
extern const int mapViewX2;
extern const int mapViewY2;
extern uint8 cbreakHit;
extern uint8 joyRepeatFlag;
extern uint8 timerCounter3;
extern uint8 timerCounter4;
extern uint16 colorStyleTable[][7];
extern struct SpriteParams *spriteTargetBlink;
extern struct SpriteParams *spriteAircraftBlink;
extern struct SpriteParams *spriteObjectBlink;
extern struct SpriteParams *spriteDotBlink;
extern int trackReplayPosition;
extern char doReplayRestart;
extern struct SpriteParams *spriteTarget;
extern struct SpriteParams *spriteAircraft;
extern struct SpriteParams *spriteObject;
extern struct SpriteParams *spriteDot;
extern struct SpriteParams *spriteMapArea;
extern struct AircraftType aircraftTypes[];
extern struct WeaponSpec weaponSpecs[];
/* Nonzero if the mission was at night, for the clock in the report. egame picks its own nightMode */
extern int16 enNightMode;
extern int totalEvents;
extern uint8 joyAxes[];
extern int spriteSheetBufPtr;
extern int endSide;
extern char enStringBuffer[];

/* What debriefPresent() draws */
extern struct PageDesc *debriefPage;
extern const char *debriefMenuStrings[];
extern MenuItem debriefMenuItems[];
extern char eventPopupShown;
extern char blinkMarker; /* the current event's map marker blinks */
/* How far the debrief flight path currently extends: the highest missionTrackRecords
 * index revealed (review), ALL_RECORDS for the full mission-summary path, or 0
 * when the map holds no path. debriefPresent redraws the map, path and markers
 * up to this record every frame. */
extern int pathExtent;
extern int g_dbiconsBuf; /* sprite buffer holding the decoded dbicons.spr popup icon sheet */

#endif /* F15_SE2_ENDATA */
