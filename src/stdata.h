#ifndef F15_SE2_STDATA
#define F15_SE2_STDATA
/* The globals that more than one file of start uses. Uninitialised ones are in stdata.c, others in one of those files,
 * or with egame, which start has these in common with. */
#include "inttype.h"
#include "struct.h"
#include "comm.h"
#include "shared/globals.h"
#include <dos.h>
#include <stdio.h>

extern struct PageDesc *bufPtr;
extern int16 missionPick;
extern uint8 timerCounter;
extern uint8 timerCounter3;
extern uint8 joyAxes[];
extern int16 lineX1;
extern int16 lineX2;
extern int16 lineY1;
extern int16 lineY2;
extern uint8 cbreakHit;
extern uint16 stTileObjectCounts[5][32];
extern int16 difficulty;
extern char *regionFileName;
extern char stStringBuffer[];
/* The clean briefing, which is put back where the arm was */
struct R2DImage;
extern struct R2DImage *g_stBacking;
extern uint8 stGridResWorld[];
extern char objTargetKind[];
extern uint16 menuSpritesSeg;
extern int16 stNightMode;
extern int16 exitCode;

/* What stgen.c uses of the tables */
extern struct Waypoint waypoints[4];
extern struct AircraftType aircraftTypes[];
extern const struct UnitTypeRemap unitTypeRemapTable[UNIT_REMAP_COUNT];
extern struct PlayerWeapon playerWeapons[];
extern const struct MissionTableEntry missionTable[];
extern const char *theaterFiles[];

#endif /* F15_SE2_STDATA */
