/* globals.c - the uninitialised globals that more than one of the programs has, see globals.h */
#include "globals.h"

struct GameComm *commonInfo;
struct Game *gameVars;
SDL_IOStream *diskFilePtr;

int16 mapObjTotal;
int16 threatObjCount;
int16 firstBaseIndex;
struct MapTarget targetObjectTable[MAX_WORLD_OBJECTS];
struct Target targetData[2];
struct Aircraft mapPlaneList[20];
int16 mapPlanesNumber;
uint8 unitSideTable[OBJECT_KIND_COUNT];
uint8 worldUnitFlags[OBJECT_KIND_COUNT];
uint8 mapCellSides[MAP_GRID_SIZE][MAP_GRID_SIZE];
int16 routeDistOffset;
char *placeNames[PLACE_NAME_COUNT];
char worldStrBuf[WORLD_BUFSZ];
struct ReplayEvent missionTrackRecords[256];

uint8 gridRes0[0x200];
uint8 gridRes1[0x200];
uint8 gridRes2[0x200];
uint8 gridRes3[0x100];
struct TileSceneObject *terrainTileStarts[5][32];
struct TileSceneObject *nextTileObj;
struct TileObject hitTileObject;
struct TileObject *placedTileResult;

int32 playerJetFinePosX;
int32 playerJetFinePosY;
int16 landingStripHalfSizeX;
int16 landingStripHalfSizeY;
int16 currentViewBank;

uint16 spriteBitmapSegment;
int16 mapFormatNumber;
int16 stEscortAircraftSlot;
int16 escortStartSiteIndex;
char reportString[512];
