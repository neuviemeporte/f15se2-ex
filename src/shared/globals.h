/*
 * globals.h - the uninitialised globals that more than one of the programs has
 *
 * START loads the world and places the mission in it, EGAME plays it, and END reports on what is left. All three use the
 * same copy, so none of them may reset it. loadWorldFile() and generateMission() write all of it that the other
 * programs read, for every mission.
 */
#ifndef F15_SE2_GLOBALS
#define F15_SE2_GLOBALS
#include "inttype.h"
#include "struct.h"
#include "comm.h"

typedef struct SDL_IOStream SDL_IOStream;

/* commonInfo and gameVars, which the programs share as well, are in comm.h */
extern SDL_IOStream *diskFilePtr;

/* The world, which start passes on to egame, and egame to end */
/* How many of targetObjectTable are loaded */
extern int16 mapObjTotal;
/* The first entries of targetObjectTable, which can have a SAM or gun */
extern int16 threatObjCount;
/* The bases follow the other entries of targetObjectTable */
extern int16 firstBaseIndex;
/* Ground sites, bases and ships. The first is an extra point on the map */
extern struct MapTarget targetObjectTable[MAX_WORLD_OBJECTS];
extern struct Target targetData[2];
/* Aircraft. The first two fly with the player */
extern struct Aircraft mapPlaneList[20];
extern int16 mapPlanesNumber;
/* What each kind of unit is, see UNITSIDE_* */
extern uint8 unitSideTable[OBJECT_KIND_COUNT];
extern uint8 worldUnitFlags[OBJECT_KIND_COUNT];
/* The map cells as [y][x], see MAPCELL_* */
extern uint8 mapCellSides[MAP_GRID_SIZE][MAP_GRID_SIZE];
extern int16 routeDistOffset;
/* The strings in worldStrBuf */
extern char *placeNames[PLACE_NAME_COUNT];
extern char worldStrBuf[WORLD_BUFSZ];
/* What happened in the mission. egame writes it, end shows it */
extern struct ReplayEvent missionTrackRecords[256];

/* The terrain. start and egame each load it, and terrainTileStarts points into the terrainObjBuf of the last one */
/* The map grid at each scale, gridRes0 is the finest */
extern uint8 gridRes0[0x200];
extern uint8 gridRes1[0x200];
extern uint8 gridRes2[0x200];
extern uint8 gridRes3[0x100];
/* Where the objects of each tile start in terrainObjBuf */
extern struct TileSceneObject *terrainTileStarts[5][32];
extern struct TileSceneObject *nextTileObj;
/* Filled by findNearestTileObject */
extern struct TileObject hitTileObject;
/* What findNearestTileObject found, points to hitTileObject */
extern struct TileObject *placedTileResult;

/* Position of the player in world units, 32 to a map unit. Y grows to the north, unlike on the map.
 * start only sets it to the home base */
extern int32 playerJetFinePosX;
extern int32 playerJetFinePosY;
/* Half the size of the area that counts as the landing base. Only egame uses them */
extern int16 landingStripHalfSizeX;
extern int16 landingStripHalfSizeY;

/* Only egame uses it */
extern int16 currentViewBank;

/* The picture that start and end copy their sprites from, a sprite buffer handle */
extern uint16 spriteBitmapSegment;
/* The first word of the .wld file, only passed on. For egame it is groundWreckageObjectShape and waterWreckShape */
extern int16 mapFormatNumber;
/* Which of mapPlaneList the escorts keep formation with, always -1 (none). egame has its own escortAircraftSlot */
extern int16 stEscortAircraftSlot;
/* Index into targetObjectTable for placing escorts. Nothing sets it. */
extern int16 escortStartSiteIndex;
/* Only end uses it */
extern char reportString[512];

#endif /* F15_SE2_GLOBALS */
