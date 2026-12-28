/*
 * egdata.c - the globals that more than one file of egame uses
 */
#include "egtypes.h"
#include "inttype.h"
#include "struct.h"
#include "comm.h"
#include "egdata.h"
#include <stdio.h>
#include <dos.h>

/* Per-mission state; see egmission.h. */
struct MissionState g_mission;
struct PlayerState g_player;
struct LandingState g_landing;
struct WorldEffectState g_worldEffects;
struct ThreatState g_threats;
struct TargetingState g_targeting;
struct CameraState g_camera;
struct CockpitState g_cockpit;

int allocSize = 0;
/* See WAYPT_*. START fills them in. */
struct Waypoint waypoints[4];

/* What the player carries, by weaponSlotIndex. Filled in from commonInfo when the mission starts. */
struct WeaponSlot weaponSlots[4] = {{0, 4}, {1, 4}, {5, 6}, {0, 0}};
int16 waypointIndex = 0;

int16 playerDamageMask = 4;
int16 fuelRemaining = 5000;
/* Countermeasures left, by DECOY_*. The first one is unused. */
int16 decoyCount[3] = {0, 12, 18};
int16 weaponSlotIndex = 0;

int16 gunAmmo = 650;
int16 difficulty = 1;
int16 difficultyTier = 1;
int16 inputDisabled = 0;
int16 framesPerSecond = 4;

/* The effect of each of the playerWeapons[] on each kind of target (TARGETKIND_*),
 * see weaponEffectOnTarget(). Air-to-air missiles don't use it. */
extern const int8 targetCompatTable[20][TARGETKIND_COUNT] = {
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 2, 6, 2, 0, 2, 5},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 6},
    {2, 1, 2, 2, 3, 4, 3, 3, 4, 4, 4, 1, 2},
    {4, 1, 2, 4, 5, 5, 4, 4, 5, 4, 4, 1, 3},
    {0, 0, 4, 4, 0, 0, 5, 5, 4, 4, 5, 0, 4},
    {0, 8, 0, 0, 2, 1, 0, 0, 0, 0, 0, 0, 0},
    {3, 1, 3, 4, 1, 1, 4, 2, 3, 3, 4, 0, 3},
    {0, 1, 4, 4, 0, 0, 4, 0, 2, 0, 4, 0, 0},
    {1, 1, 4, 4, 1, 1, 4, 4, 4, 4, 4, 1, 3},
    {2, 0, 4, 4, 0, 2, 5, 3, 3, 2, 5, 1, 3},
    {4, 0, 0, 6, 0, 5, 0, 0, 0, 4, 0, 5, 2},
    {1, 0, 6, 4, 0, 0, 6, 6, 3, 6, 6, 0, 3},
    {0, 6, 0, 3, 0, 0, 2, 3, 0, 0, 3, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {3, 0, 4, 4, 0, 2, 4, 4, 3, 4, 5, 0, 3},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
};

/* Missiles and bombs of both sides. The first ones have the same index as threatTypes. */
struct WeaponSpec weaponSpecs[39] = {
    {"None", 0, 0, WCLASS_HEAT_REAR, 1, 19},
    {"SA-2", 125, 2000, WCLASS_RADAR_1, 4, 19},
    {"SA-5", 150, 1800, WCLASS_RADAR_1, 1, 19},
    {"SA-8B", 65, 1200, WCLASS_RADAR_2, 3, 19},
    {"SA-10", 125, 1800, WCLASS_RADAR_3, 2, 19},
    {"SA-11", 100, 1500, WCLASS_RADAR_2, 3, 19},
    {"SA-12", 150, 2000, WCLASS_RADAR_3, 2, 19},
    {"SA-13", 65, 900, WCLASS_HEAT_REAR, 4, 19},
    {"SA-N-4", 30, 1200, WCLASS_RADAR_2, 3, 19},
    {"SA-N-5", 30, 900, WCLASS_HEAT, 4, 19},
    {"SA-N-6", 125, 1800, WCLASS_RADAR_3, 2, 19},
    {"SA-N-7", 100, 1500, WCLASS_RADAR_2, 3, 19},
    {"Hawk", 125, 900, WCLASS_RADAR_2, 3, 19},
    {"Rapier", 65, 1200, WCLASS_RADAR_2, 4, 19},
    {"Tiger", 30, 900, WCLASS_RADAR_1, 3, 19},
    {"Seacat", 30, 900, WCLASS_RADAR_1, 3, 19},
    {"AA-2", 14, 1500, WCLASS_HEAT, 4, 19},
    {"AA-8", 12, 1800, WCLASS_HEAT_REAR, 5, 19},
    {"AA-6", 50, 2400, WCLASS_RADAR_2, 2, 19},
    {"AA-7", 34, 1800, WCLASS_RADAR_2, 2, 19},
    {"AA-9", 82, 2000, WCLASS_RADAR_2, 3, 19},
    {"AA-10", 64, 2000, WCLASS_RADAR_3, 4, 19},
    {"AIM120", 32, 2400, WCLASS_AIR_TO_AIR, 4, 1},
    {"AIM-9", 17, 2000, WCLASS_AIR_TO_AIR, 8, 1},
    {"HARM", 20, 1200, WCLASS_ANTI_RADAR, 2, 1},
    {"Penguin", 32, 500, WCLASS_ANTI_SHIP, 2, 19},
    {"Harpoon", 60, 500, WCLASS_ANTI_SHIP, 2, 19},
    {"AGM-65", 32, 800, WCLASS_AIR_TO_GROUND, 2, 13},
    {"LGBOMB", 10, 0, WCLASS_GUIDED_BOMB, 2, 15},
    {"RTBOMB", 0, 0, WCLASS_RETARDED_BOMB, 2, 15},
    {"FFBOMB", 0, 0, WCLASS_FREE_FALL_BOMB, 2, 15},
    {"AIM-7W", 44, 2400, WCLASS_RADAR_2, 4, 1},
    {"AIM-9W", 12, 2000, WCLASS_HEAT_REAR, 5, 1},
    {"SA-14", 16, 900, WCLASS_HEAT_REAR, 5, 1},
    {"AA-6", 50, 2400, WCLASS_HEAT, 2, 19},
    {"AA-7", 34, 1800, WCLASS_HEAT, 2, 19},
    {"AA-9", 82, 2000, WCLASS_HEAT, 3, 19},
    {"AA-10", 64, 2000, WCLASS_HEAT_REAR, 4, 19},
    {"Equip.", 0, 0, WCLASS_RETARDED_BOMB, 0, 14},
};

/* The enemy and allied aircraft, by Aircraft.spec. radarType is -1 for the allied ones. */
struct AircraftType aircraftTypes[19] = {
    {"MIG-23", " Flogger", 740, 560, 3, 17, {10, 2}, 0},
    {"MIG-25", " Foxbat", 570, 700, 2, 18, {0, 2}, 0},
    {"MIG-29", " Fulcrum", 700, 400, 5, 19, {20, 2}, 0},
    {"F-1", " Mirage", 790, 930, 3, 20, {0, 2}, 0},
    {"Su-27", " Flanker", 725, 715, 4, 19, {20, 2}, 0},
    {"IL-76", " Mainstay", 400, 4000, 1, 16, {12, 2}, 0},
    {"F-4E", " Phantom", 800, 520, 4, 18, {11, 2}, 0},
    {"F-14", " Tomcat", 800, 800, 4, 19, {8, 2}, 0},
    {"F-18", " Hornet", 660, 461, 5, -1, {0, 2}, 0},
    {"An-72", " Coaler", 350, 620, 2, 0, {9, 2}, 0},
    {"F-18", " Hornet", 660, 461, 5, -1, {4, 2}, 0},
    {"MIG-23", " Flogger", 740, 560, 3, 0, {4, 2}, 0},
    {"F-14", " Tomcat", 800, 800, 4, -1, {8, 2}, 0},
    {"F-4E", " Phantom", 800, 520, 4, -1, {11, 2}, 0},
    {"MIG-17", " Fresco", 550, 300, 3, 17, {16, 2}, 0},
    {"Tu-95", " Bear", 410, 5100, 1, 0, {18, 2}, 0},
    {"Mi-24", " Hind", 200, 300, 1, 17, {19, 2}, 0},
    {"F-5", " Tiger", 500, 250, 3, 22, {22, 2}, 0},
    {"767", " Boeing", 400, 1000, 1, -1, {18, 2}, 0},
};

/* What an enemy aircraft does, by [skill tier][sector the player is in][where its nose points]. */
extern const int16 maneuverTable[3][8][8] = {
    {
        {3, 3, 2, 1, 0, -1, -2, -1},
        {3, 2, 2, 2, 1, 1, 1, 2},
        {3, 3, 3, 2, 2, 2, 3, 3},
        {3, 3, 3, 3, 3, -3, -3, -3},
        {3, 3, 3, -3, -3, -3, -3, -3},
        {-3, -3, -2, -2, -2, -3, -3, -3},
        {-2, -1, -1, -1, -2, -2, -2, -3},
        {1, 2, 1, 0, -1, -2, -3, -3},
    },
    {
        {2, 3, 2, 2, 1, 1, 1, -2},
        {4, 4, 3, 2, 1, 4, 4, 4},
        {4, 4, 4, 4, -2, 4, 4, 4},
        {4, 4, -4, -4, 4, 4, 4, 4},
        {-4, -4, -4, -4, 4, 4, -4, -4},
        {-4, -4, -4, 2, -4, -4, -4, -4},
        {-4, -4, -4, -1, -3, -4, -4, -4},
        {2, -1, -1, -1, -2, -2, -3, -1},
    },
    {
        {2, 3, 2, 2, 1, 1, -1, -2},
        {4, 4, 3, 2, 1, 4, -4, 4},
        {4, 4, 4, 4, 0x0100, 4, 0x0100, 0x0100},
        {0x0100, 4, -4, -4, 0x0200, 4, 0x0100, 0x0100},
        {0x0100, 0x0100, -4, 0x0200, 4, 4, -4, 0x0100},
        {0x0100, 0x0100, -4, 4, -4, -4, -4, -4},
        {-4, 4, 0x0100, -1, -3, -4, -4, -4},
        {2, 1, -1, -1, -2, -2, -3, -1},
    },
};
/* Per-projectile fine (worldX-scale, i.e. mapX<<5) interpolated position, filled
 * each render frame by objApplyInterp. The sim only carries the coarse uint16
 * mapX/mapY (1 unit = 32 fine); drawing/tracking a missile from mapX<<5 makes it
 * jump 32 fine units per step, which the director tracking-camera amplifies into
 * a world "earthquake". These hold the sub-mapX-unit interpolated position so the
 * model and the director bearing move smoothly. */
int32 g_projInterpX[12];
int32 g_projInterpY[12];

int16 objColorBase = 0;

/* Working state for the midpoint-subdivide line clipper. The two
 * endpoints (P1, P2) and the midpoint accumulator each carry X and Y as
 * 32-bit fixed-point values, so every coordinate is a contiguous lo/hi word
 * pair. clipOutcode1/2 are the Cohen-Sutherland trivial-reject outcodes,
 * clipNeedsSubdiv selects the subdivide-vs-direct path, and clipSaved/
 * clipSaved2 are two 4-word save/restore quads used across recursive calls. */
int16 clipP1xLo = 0;
int16 clipP1xHi = 0;
int16 clipP1yLo = 0;
int16 clipP1yHi = 0;
int16 clipP2xLo = 0;
int16 clipP2xHi = 0;
int16 clipP2yLo = 0;
int16 clipP2yHi = 0;
int16 clipMidxLo = 0;
int16 clipMidxHi = 0;
int16 clipMidyLo = 0;
int16 clipMidyHi = 0;
uint8 clipOutcode1 = 0;
uint8 clipOutcode2 = 0;
uint8 clipNeedsSubdiv = 0;
int16 clipSavedxLo = 0;
int16 clipSavedxHi = 0;
int16 clipSavedyLo = 0;
int16 clipSavedyHi = 0;
int16 clipSaved2xLo = 0;
int16 clipSaved2xHi = 0;
int16 clipSaved2yLo = 0;
int16 clipSaved2yHi = 0;

/* Earth/sky horizon renderer (renderHorizonSky). horizonNegPitch is the negated view pitch used as
 * the line-projection multiplier; horizonEdgeX is the screen edge X the line
 * snaps to at top/bottom; horizonSkyColor/horizonGroundColor are the fill
 * colors for the upper/lower halves; horizonSideFlag toggles which half is
 * drawn on the second pass. */
int16 horizonEdgeX = 0;
int16 horizonNegPitch = 0;
uint8 horizonSkyColor = 3;
uint8 horizonGroundColor = 6;

int16 horizonSideFlag = 0;
/* objShade: object-shading flag, written by the 3D shape renderer. */
uint8 objShade = 0;
/* colorLut: colour-remap table for 3D shape rendering, indexed by a shape/display-list
 * colour byte.
 * selectColorLut copies colorPalettes[idx] over the first 16 entries. The rest
 * are unused and black, so that any byte is a valid index. */
uint8 colorLut[0x100] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
/* How far each level of detail of a model is used; setupLodDistances sets it. */
int16 lodDistances[8] = {128, 256, 512, 1024, 2048, 4096, 8192, 16384};
/* How far an object is drawn at all. Only the first is used; setupLodDistances sets it. */
int16 cullDistances[8] = {10000, 10000, 10000, 10000, 10000, 10000, 10000, 10000};
/* The nearest depth an object is drawn at, by its render mode. */
extern const int16 nearClipDistances[8] = {-1, -23, -91, -182, -363, -725, -1450, -2900};

/* insideObjectCount: number of models the tested point is inside. */
int16 insideObjectCount = 0;
/* The next byte of the model that is being read */
char far *modelStreamPtr = 0;
int16 objRelX = 0;
int16 objRelY = 0;
/* objTransform: the height of the object relative to the viewer, and its yaw, pitch and roll. */
int16 objTransform[4] = {0, 0, 0, 0};
/* Vertex-projection scratch. See struct VtxScratch. */
struct VtxScratch vtxScratch;

/* Fixed-point projection accumulators. camTransXLo/camTransXHi and
 * camTransYLo/camTransYHi are each the low/high words of a 32-bit value. */
int16 camTransXLo = 0;
int16 camTransXHi = 0;
int16 camTransYLo = 0;
int16 camTransYHi = 0;
uint8 objHasRotation = 0;
int16 objDistance = 0;
/* objSizeClass: the first byte of a model, an index into the clip and cull tables. */
int16 objSizeClass = 0;
int16 viewPosX = 0;
int16 viewPosY = 0;
int16 viewPosZ = 0;
/* Q8 sub-unit fraction of the true viewer position (true = viewPosX/Y/Z + frac/256,
 * in the current submit-space unit). The int16 transform inputs can't carry
 * sub-unit camera position, so transformAndCullObject folds this into the 32-bit
 * camera-space origin instead — without it the terrain walk quantizes the camera
 * to whole LOD units (64 fine units at LOD 4) and the world visibly steps. */
int16 g_viewPosFracX = 0;
int16 g_viewPosFracY = 0;
int16 g_viewPosFracZ = 0;
/* Q8 sub-fine-unit remainder of the external camera eye (true eye =
 * g_camEye* + frac/256, in [0,255]). The sinMul-derived chase/track eye
 * positions land on whole fine units; at close cam distances a 1-unit eye
 * step is a visible view lurch while turning, so renderView keeps the
 * remainder and the render paths fold it back in. */
int16 g_camEyeFracX = 0;
int16 g_camEyeFracY = 0;
int16 g_camEyeFracZ = 0;
/* The sines and cosines of the last rotation that a matrix was made for. */
int16 rotSinYaw = 0;
int16 rotCosYaw = 0;
int16 rotSinPitch = 0;
int16 rotCosPitch = 0;
int16 rotSinRoll = 0;
int16 rotCosRoll = 0;
/* viewRotMatrix: 3x3 (9-word) camera/world rotation matrix, filled by
 * buildRotationMatrixFar and consumed element-by-element by the
 * projection routines. */
int16 viewRotMatrix[9];
int16 sortedObjCount = 0;
int16 modelVtxCount = 0;
int16 modelPlaneCount = 0;
/* modelWidePlaneMasks: the model has more than 16 planes, so its masks are 32 bits. */
int16 modelWidePlaneMasks = 0;
int16 spinAngle = 0;

/* visiblePlanesLo/Hi: one bit for each plane of the model that faces the viewer */
int16 visiblePlanesLo = 0;
int16 visiblePlanesHi = 0;
/* Sim steps executed in the render frame being composited (render/sim decouple):
 * the per-frame spin animation (spinAngle) is scaled by it so it advances at
 * the sim rate, not the higher render rate. */
int g_simStepsThisFrame = 0;
/* Render interpolation fraction toward the next sim step, Q12 (0..4096), set by
 * gameMainLoop each frame. Used where renderView interpolates sim-rate state
 * itself (the 0x84 replay camera's history-ring lookup). */
int g_renderAlphaQ12 = 0;

/* objDirX/objDirY/objDirZ: rotated 3D point coordinate components
   (X/Y/Z) produced by findVisiblePlanes and consumed by the subsequent
   per-vertex projection scan. rotInputX: the point component temp held across
   the rotation-matrix multiplies. */
int16 objDirX = 0;
int16 objDirY = 0;
int16 objDirZ = 0;
int16 rotInputX = 0;
/* skipSharedVertices: rotate the shared vertices as they are used, instead of all of them up front. */
uint8 skipSharedVertices = 0;

/* primRunCount/faceVtxCount: per-run element countdown counters driving the inner
   draw loops. vtxSlotPhase: 0..2 phase counter selecting which of the two saved
   coordinate sets the next primitive writes. */
uint8 primRunCount = 0;
uint8 faceVtxCount = 0;
uint8 vtxSlotPhase = 0;

/* edgeRunCount: element countdown counter for the secondary draw loop. */
uint8 edgeRunCount = 0;
/* sineTable: 256-entry signed sine table (sin(i*2*pi/256) scaled to +-0x7FFF).
 * With zeros at the end, so that the entry after the last can be read too. */
extern const int16 sineTable[260] = {
    0x0000, 0x0324, 0x0648, 0x096B, 0x0C8C, 0x0FAB, 0x12C8, 0x15E2, 0x18F9, 0x1C0C, 0x1F1A, 0x2224,
    0x2528, 0x2827, 0x2B1F, 0x2E11, 0x30FC, 0x33DF, 0x36BA, 0x398D, 0x3C57, 0x3F17, 0x41CE, 0x447B,
    0x471D, 0x49B4, 0x4C40, 0x4EC0, 0x5134, 0x539B, 0x55F6, 0x5843, 0x5A82, 0x5CB4, 0x5ED7, 0x60EC,
    0x62F2, 0x64E9, 0x66D0, 0x68A7, 0x6A6E, 0x6C24, 0x6DCA, 0x6F5F, 0x70E3, 0x7255, 0x73B6, 0x7505,
    0x7642, 0x776C, 0x7885, 0x798A, 0x7A7D, 0x7B5D, 0x7C2A, 0x7CE4, 0x7D8A, 0x7E1E, 0x7E9D, 0x7F0A,
    0x7F62, 0x7FA7, 0x7FD9, 0x7FF6, 0x7FFF, 0x7FF6, 0x7FD9, 0x7FA7, 0x7F62, 0x7F0A, 0x7E9D, 0x7E1E,
    0x7D8A, 0x7CE4, 0x7C2A, 0x7B5D, 0x7A7D, 0x798A, 0x7885, 0x776C, 0x7642, 0x7505, 0x73B6, 0x7255,
    0x70E3, 0x6F5F, 0x6DCA, 0x6C24, 0x6A6E, 0x68A7, 0x66D0, 0x64E9, 0x62F2, 0x60EC, 0x5ED7, 0x5CB4,
    0x5A82, 0x5843, 0x55F6, 0x539B, 0x5134, 0x4EC0, 0x4C40, 0x49B4, 0x471D, 0x447B, 0x41CE, 0x3F17,
    0x3C57, 0x398D, 0x36BA, 0x33DF, 0x30FC, 0x2E11, 0x2B1F, 0x2827, 0x2528, 0x2224, 0x1F1A, 0x1C0C,
    0x18F9, 0x15E2, 0x12C8, 0x0FAB, 0x0C8C, 0x096B, 0x0648, 0x0324, 0x0000, -0x0324, -0x0648, -0x096B,
    -0x0C8C, -0x0FAB, -0x12C8, -0x15E2, -0x18F9, -0x1C0C, -0x1F1A, -0x2224, -0x2528, -0x2827, -0x2B1F, -0x2E11,
    -0x30FC, -0x33DF, -0x36BA, -0x398D, -0x3C57, -0x3F17, -0x41CE, -0x447B, -0x471D, -0x49B4, -0x4C40, -0x4EC0,
    -0x5134, -0x539B, -0x55F6, -0x5843, -0x5A82, -0x5CB4, -0x5ED7, -0x60EC, -0x62F2, -0x64E9, -0x66D0, -0x68A7,
    -0x6A6E, -0x6C24, -0x6DCA, -0x6F5F, -0x70E3, -0x7255, -0x73B6, -0x7505, -0x7642, -0x776C, -0x7885, -0x798A,
    -0x7A7D, -0x7B5D, -0x7C2A, -0x7CE4, -0x7D8A, -0x7E1E, -0x7E9D, -0x7F0A, -0x7F62, -0x7FA7, -0x7FD9, -0x7FF6,
    -0x7FFF, -0x7FF6, -0x7FD9, -0x7FA7, -0x7F62, -0x7F0A, -0x7E9D, -0x7E1E, -0x7D8A, -0x7CE4, -0x7C2A, -0x7B5D,
    -0x7A7D, -0x798A, -0x7885, -0x776C, -0x7642, -0x7505, -0x73B6, -0x7255, -0x70E3, -0x6F5F, -0x6DCA, -0x6C24,
    -0x6A6E, -0x68A7, -0x66D0, -0x64E9, -0x62F2, -0x60EC, -0x5ED7, -0x5CB4, -0x5A82, -0x5843, -0x55F6, -0x539B,
    -0x5134, -0x4EC0, -0x4C40, -0x49B4, -0x471D, -0x447B, -0x41CE, -0x3F17, -0x3C57, -0x398D, -0x36BA, -0x33DF,
    -0x30FC, -0x2E11, -0x2B1F, -0x2827, -0x2528, -0x2224, -0x1F1A, -0x1C0C, -0x18F9, -0x15E2, -0x12C8, -0x0FAB,
    -0x0C8C, -0x096B, -0x0648, -0x0324, 0x0000, 0x0000, 0x0000, 0x0000};
/* The area to draw in goes from 0, 0 to here. */
int16 clipMaxX = 0x13F;
int16 clipMaxY = 0x6F;
/* The ends of the line to draw */
int16 lineX1 = 0;
int16 lineX2 = 0;
int16 lineY1 = 0;
int16 lineY2 = 0;
/* dirtyRectMinY/dirtyRectMaxY: the rows touched in spanBuf, handed to
   gfx_dirtyRect after a primitive is drawn. */
int16 dirtyRectMinY = -1;
int16 dirtyRectMaxY = 0;

/* frameTimingAccum: frame-rate timing accumulator (incremented per timer tick by
 * advanceTimerTick). */
uint16 frameTimingAccum = 0;

/* Counts the timer interrupts, waitTimerTicks() waits on it */
uint8 timerTickByte = 0;

/* tapeColumn: column counter for the heading/compass tape renderer.
   tapeChar: the current tape character/digit being drawn. tapeCursorX: the
   index of the rung label being drawn. */
uint8 tapeColumn = 0;
uint8 tapeChar = 0;
int16 tapeCursorX = 0;

/* The weapons the player can carry. */
struct PlayerWeapon playerWeapons[20] = {
    {"AIM-9M", "Sidewinder", 0x17, 4},
    {"AIM-120", "AMRAAM ", 0x16, 4},
    {"AGM-88A", "HARM", 0x18, 4},
    {"AIM-7M", "Sparrow", 0x16, 4},
    {"AGM-86A", "Harpoon", 0x1A, 1},
    {"AGM-65D", "Maverick", 0x1B, 6},
    {"GBU-12", "Paveway", 0x1C, 8},
    {"Mk 20", "Rockeye", 0x1D, 2},
    {"Dndl", "Durandal", 0x1D, 2},
    {"Mk 82-0", "Slick", 0x1E, 3},
    {"Mk 82-1", "Snakeye", 0x1D, 3},
    {"Mk 20", "Rockeye II", 0x1C, 4},
    {"Mk 122", "Fireeye", 0x1E, 2},
    {"CBU-72", "Fuel-Air", 0x1C, 2},
    {"Mk 35", "IN Cluster", 0x1D, 2},
    {"ISC B-1", "Minelets", 0x1D, 1},
    {"135 mm", "Camera", -1, 1},
    {"1900lbs", "Extra Fuel", -2, 1},
    {"20 mm", "Guns", 0, 1},
    {"Special", "Equip", 0x26, 1},
};
struct R2DImage *g_eg2dBacking;
uint8 scratchBuf[0x1040];

/* For putting texts together, see egmsg.h */
char stringBuffer[78];

int16 flightPathPitchOffset;
/* The G meter reading, "<g>.<tenths>G" */
char geeLoadMsg[12];
int graphicsDetails;
int16 nearestBaseRangeFound;

/* The whole map in 8 x 8 cells, read as [col+(row<<3)] */
uint8 gridResWorld[64];
int airspeed;
int16 camOrientMatrix[9];
uint8 objectPointXSlots[0x96];
int16 bulletEntryCount;
/* The way the player takes off: 1 is north, -1 south */
int16 startYDirection;
/* How long an alert lasts, the start value of alertTimer */
int16 alertStateFrames;
uint8 objectPointYSlots[0x96];
uint8 objectPointZSlots[0x96];
int32 camWorldX;

int32 camWorldY;
/* aimPointX, Y and Z: where alerted enemy aircraft fly to, the last place the player was seen or a decoy */
int16 aimPointX;
int16 camWorldZ;
int16 aimPointY;
int16 aimPointZ;

char egPrimaryTarget[] = "Primary Target";

/* The coordinates the points of 3D objects are made of */
int16 pointVertPoolOfX[32];
int16 pointVertPoolOfY[32];
uint8 pointVertPoolOfZ[0x10];
int16 navBearingAngle;

int16 skyFillNo;

/* recentBlastSiteXPos, YPos and ZPos: where the last weapon exploded, or an aircraft crashed */
int16 recentBlastSiteXPos;
/* jetCoarsePosX and Y: position of the player in map units, see playerJetFinePosX */
int16 jetCoarsePosX;

/* The shape of a destroyed target on water. This and groundWreckageObjectShape are the first two bytes of the .wld file,
 * and only their first element is used */
uint8 waterWreckShape[4];
int16 recentBlastSiteYPos;
int16 recentBlastSiteZPos;
int16 jetCoarsePosY;
/* Hits the player has taken, each one lowers the highest throttle setting */
int16 gunDamageTally;
int16 flightPathCueRow;
uint16 lastKeyPress;
/* Depth of the last projected point, negative when it is visible. For the radar scope it is 0, or -1 when outside */
int16 screenProjectedDist;
float g_hudProjXf = 0.0f;
float g_hudProjYf = 0.0f;
/* pilotViewXMap, pilotViewYMap and pilotViewZMap hold the camera position after ejection. */
int16 pilotViewXMap;
/* The shape of a destroyed target on land, see waterWreckShape */
uint8 groundWreckageObjectShape[2];
char hudMsgShown[80];
int16 pilotViewYMap;
int16 pilotViewZMap;
int16 leftScreenDisplayState;
int16 landingBaseIndex;
/* Which of the grid scales the map view is drawn from */
int16 mapDetailLevel;
/* WEAPONTYPE_*: the weapon mode, not a weapon */
int16 curCombatMode;
int16 slowestLevelAirspeed;
int16 *curPaddingX;
uint8 pitchLadderVisible[1];
int16 *curPaddingY;

int ticksOfFrame;

int16 eyeDirectionDelta;
int16 gfxBufSeg;
int16 climbRateY;

/* ===== HUD tape/sprite descriptor blocks =====
 * Each is the parameters of a gfx call; setupHudLayoutFar fills the
 * geometry words at runtime. Sprite block = 15 words:
 * [0]bufSeg [1]srcX [2]srcY [3]page [4]dstX [5]dstY [6]w [7]h then config. */
struct PageDesc tapeText0 = {0, TEXTMODE_VIEW, 0x0f, 0, 0, 0, 0, 0x40, 0x5e, 0, 0x140};
struct PageDesc tapeText1 = {0, TEXTMODE_VIEW, 0x0f, 0, 0, 0x0a, 0, 0, 0xc8, 0x5a, 0xe6};
struct PageDesc tapeText2 = {0, TEXTMODE_VIEW, 0x07, 0, 0, 0, 0, 0x14, 0x5f, 0x4e, 0xf1};
struct PageDesc tapeText3 = {0, TEXTMODE_VIEW, 0x0f, 0, 0, 0x10, 0, 0x14, 0x6b, 0x4e, 0x186};
int16 tapeSprite2[15] = {0, 0xb8, 0x10, 0, 0x9f, 0x1e, 0x18, 0x10, 0, 0xc7, 0, 0x13f, 0xd09, 0xf, 0xf};
int16 tapeSprite3[15] = {0, 0xb8, 0x10, 0, 0xa7, 0x1e, 0x18, 0x10, 0, 0xc7, 0, 0x13f, 0xd09, 7, 7};

/* ===== HUD layout scalars + label scratch =====
 * Runtime state set by setupHudLayoutFar. */
int16 tapeOriginX = 97;
int16 tapeTickPitch = 10;
int16 speedTapeTickStep = 98;
int16 altTapeTickStep = 0xff;
int16 headingPixPerDeg = 45;
int16 compassWrapLimit = 0xf8;
int16 headingModulus = 0x0;
int16 headingWrapOffset = 0x0;
int16 pitchVtxX0 = (int16)0xffc4;
int16 pitchVtxX1 = (int16)0xfff1;
int16 pitchVtxX2 = 16;
int16 pitchVtxX3 = 60;
int16 pitchRungVStep = 52;
int16 pitchDrawX = 79;
int16 pitchDrawY = 36;
int16 pitchLabelY = 56;
int16 pitchLabelX = 159;
int16 pitchBlitOfs = 0x0;
int16 pitchClipMaxX = 0x0;
int16 pitchClipMaxY = 0x0;
int16 geeReadoutX = 0x0;
int16 altRemainder = 0x0;
int16 compassScrollIdx = 0x0;
int16 compassDrawX = 0x0;
int16 tapeRenderX = 0x0;
int16 tapeRollOfsB0 = 0x0;
int16 tapeRollOfsB1 = 0x0;
int16 tapeRollOfsB2 = 0x0;
int16 tapeRollOfsB3 = 0x0;
int16 tapeRollOfsA0 = 0x0;
int16 tapeRollOfsA1 = 0x0;
int16 tapeRollOfsA2 = 0x0;
int16 tapeRollOfsA3 = 0x0;
uint8 headingBase = 109;
uint8 tapeCursorBackShift = 0x8;
uint8 tapeScaleShift = 0x0;
uint8 pitchCenterY = 0x0;
uint8 compassMarkerPhase = 0x0;
uint8 tapePageCounter = 0x0;
uint8 tapeRenderMode = 0x0;
uint8 speedLabelBuf[6] = {0x00, 0x00, 0x30, 0x30, 0x00, 0x00};
uint8 altLabelBuf[4] = {0x00, 0x00, 0x4b, 0x00};
uint8 tapeDrawStr[4] = {0x00, 0x00, 0x00, 0x00};
