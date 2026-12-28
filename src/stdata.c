/* stdata.c - the uninitialised globals that more than one file of start uses, and the tables of start */
#include "stdata.h"

/* The region file name, theaterFiles[] with the extension of the file to open. See regionFileName */
char aRegn_xxx[] = "regn.xxx";

uint8 timerHandlerInstalled = 0;
uint8 timerCounter = 0;
uint8 timerCounter2 = 0;
uint8 timerCounter3 = 0;
uint8 timerCounter4 = 0;

/* For putting texts together */
char stStringBuffer[100];
/* The whole map in 4 x 4 cells */
uint8 stGridResWorld[16];
/* What kind of target each 3D object is, compared with missionTable */
char objTargetKind[OBJECT_KIND_COUNT];
int16 exitCode;
struct R2DImage *g_stBacking;

int16 stNightMode = 0;

uint16 menuSpritesSeg;

uint8 joyAxes[8] = {0};

/* Set by Ctrl+Break and Alt-Q */
uint8 cbreakHit = 0;

/* How dangerous each type of radar site is, by MapTarget.threatType. */
extern const struct ThreatType threatTypes[] = {
    {"None", 0, 0, 0x0000},
    {"SA-2", 200, 3, 0x0000},
    {"SA-5", 350, 2, 0x0000},
    {"SA-8B", 125, 5, 0x0000},
    {"SA-10", 320, 7, 0x0001},
    {"SA-11", 200, 5, 0x0000},
    {"SA-12", 290, 6, 0x0001},
    {"SA-13", 125, 3, 0x0000},
    {"SA-N-4", 200, 4, 0x0001},
    {"SA-N-5", 150, 3, 0x0000},
    {"SA-N-6", 320, 6, 0x0001},
    {"SA-N-7", 200, 5, 0x0000},
    {"Hawk", 175, 6, 0x0001},
    {"Rapier", 75, 8, 0x0000},
    {"Tiger", 65, 4, 0x0000},
    {"Seacat", 200, 2, 0x0000},
    {"IL76", 200, 8, 0x0003},
    {"", 50, 5, 0x0000},
    {"", 70, 6, 0x0000},
    {"", 80, 7, 0x0001},
    {"", 100, 8, 0x0001},
    {"OTH", 500, 5, 0x0001},
    {"", 40, 3, 0x0000},
};

/* Pic decode row buffer */
uint8 picDecodedRowBuf[320] = {0};

/* What the unit at a target is replaced with to make the mission harder or easier */
extern const struct UnitTypeRemap unitTypeRemapTable[UNIT_REMAP_COUNT] = {
    {0, 0},
    {2, 0},
    {6, 1},
    {7, 3},
    {6, 2},
    {5, 7},
    {4, 2},
    {5, 3},
    {8, 0},
    {8, 0},
    {10, 11},
    {11, 9},
    {12, 13},
    {12, 14},
    {13, 14},
    {15, 0},
    {4, 5000},
    {0, 12},
    {18, 3},
    {0, 4},
    {1, 4},
    {5, 6},
    {0, 0},
    {0, 650},
    {0, 0},
};

/* The missions there are for each kind of target */
extern const struct MissionTableEntry missionTable[56] = {
    {0x0F, 7, MISSION_LANDING, 1, 0x2F, 0},
    {0x0F, 7, MISSION_LANDING, 1, 0x2F, 0},
    {0x0F, 1, MISSION_SUPPLY_DROP, 1, 0x3A, 0},
    {0x0F, 6, MISSION_SUPPLY_DROP, 1, 0x3A, 0},
    {0x0F, 3, MISSION_PHOTOGRAPH, 2, 0, 0},
    {0x0F, 6, MISSION_DESTROY, 2, 0, 0},
    {0x0F, 6, MISSION_DESTROY, 3, 0, 1},
    {0x0F, 7, MISSION_PHOTOGRAPH, 4, 0, 0},
    {0x0F, 6, MISSION_DESTROY, 4, 0, 0},
    {0x0F, 1, MISSION_PHOTOGRAPH, 5, 0, 0},
    {0x0F, 7, MISSION_DESTROY, 5, 0, 0},
    {0x0F, 7, MISSION_PHOTOGRAPH, 6, 0, 9},
    {0x0F, 4, MISSION_DESTROY, 6, 0, 9},
    {0x0F, 3, MISSION_PHOTOGRAPH, 7, 0, 4},
    {0x0F, 7, MISSION_DESTROY, 7, 0, 4},
    {0x0F, 7, MISSION_PHOTOGRAPH, 22, 0, 5},
    {0x0F, 7, MISSION_DESTROY, 22, 0, 5},
    {0x0F, 7, MISSION_PHOTOGRAPH, 22, 0, 6},
    {0x0F, 7, MISSION_DESTROY, 22, 0, 6},
    {0x0F, 3, MISSION_PHOTOGRAPH, 22, 0x22, 6},
    {0x0F, 7, MISSION_DESTROY, 22, 0x22, 6},
    {0x03, 3, MISSION_PHOTOGRAPH, 23, 0, 11},
    {0x03, 7, MISSION_DESTROY, 23, 0x02, 11},
    {0x0F, 1, MISSION_PHOTOGRAPH, 10, 0, 3},
    {0x0F, 6, MISSION_DESTROY, 10, 0, 3},
    {0x0F, 7, MISSION_PHOTOGRAPH, 12, 0, 7},
    {0x03, 7, MISSION_DESTROY, 12, 0x02, 7},
    {0x03, 7, MISSION_DESTROY, 12, 0, 7},
    {0x03, 7, MISSION_PHOTOGRAPH, 13, 0, 1},
    {0x03, 7, MISSION_DESTROY, 13, 0, 1},
    {0x02, 3, MISSION_PHOTOGRAPH, 14, 0, 8},
    {0x02, 7, MISSION_DESTROY, 14, 0, 8},
    {0x03, 3, MISSION_PHOTOGRAPH, 15, 0, 2},
    {0x03, 7, MISSION_DESTROY, 15, 0, 2},
    {0x0F, 3, MISSION_PHOTOGRAPH, 16, 0, 0},
    {0x0F, 6, MISSION_DESTROY, 16, 0, 0},
    {0x0F, 3, MISSION_PHOTOGRAPH, 17, 0x22, 0},
    {0x03, 7, MISSION_DESTROY, 17, 0x22, 0},
    {0x0F, 3, MISSION_PHOTOGRAPH, 18, 0, 0},
    {0x0F, 6, MISSION_DESTROY, 18, 0, 0},
    {0x0F, 1, MISSION_PHOTOGRAPH, 19, 0, 0},
    {0x0F, 7, MISSION_DESTROY, 19, 0, 0},
    {0x0B, 7, MISSION_PHOTOGRAPH, 9, 0, 0},
    {0x0B, 7, MISSION_DESTROY, 9, 0, 0},
    {0x0C, 6, MISSION_DESTROY, 9, 0x02, 0},
    {0x0F, 6, MISSION_PHOTOGRAPH, 20, 0, 0},
    {0x0F, 6, MISSION_DESTROY, 20, 0, 0},
    {0x0C, 6, MISSION_AIRBASE_5, 21, 0, 0},
    {0x03, 7, MISSION_AIRBASE_5, 21, 0, 0},
    {0x0C, 6, MISSION_AIRBASE_7, 21, 0, 0},
    {0x03, 3, MISSION_AIRBASE_7, 21, 0, 0},
    {0x0B, 1, MISSION_AIRBASE_7, 21, 0, 0},
    {0x0F, 3, MISSION_AIRBASE_6, 21, 0, -15},
    {0x0C, 6, MISSION_AIRBASE_8, 21, 0, -15},
    {0x0D, 6, MISSION_AIRBASE_8, 21, 0, -5},
    {0x0F, 7, MISSION_AIRBASE_8, 21, 0, -2},
};
