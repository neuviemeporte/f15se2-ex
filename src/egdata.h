#ifndef F15_SE2_EGDATA
#define F15_SE2_EGDATA
/* Public egame globals (defined in egdata.c). */
#include "inttype.h"
#include "struct.h"
#include "comm.h"
#include <stdio.h>
#include "egtypes.h"
#include "egmission.h"

typedef struct SDL_IOStream SDL_IOStream;

/*
 * The 3D world data lives in one contiguous far buffer. The aircraft-model region
 * (g_aircraftModels) sits AIRCRAFT_MODELS_OFFSET bytes into the region/object buffer
 * (g_world3dData): shapeDataOffset() (egmath.c) addresses models as the offset
 * difference &g_aircraftModels[off] - g_world3dData and drawWorldObject() re-adds it, so the
 * round-trip only resolves at that exact spacing.
 *
 * g_world3dData is a single contiguous buffer (egfarbuf.c) and g_aircraftModels is a view
 * into it at the fixed offset, so the spacing is guaranteed by construction.
 */
extern char far g_world3dData[];
#define g_aircraftModels (g_world3dData + AIRCRAFT_MODELS_OFFSET)

extern struct SpriteParams gaugeSpriteParams;
extern struct SpriteParams blitSpriteParams;
extern uint8 g_dacSupported;
extern int16 exitCode;
extern int16 f15DgtlResult;
extern char *regnStr;
extern const char *scenarioPlh[];
extern int allocSize;
extern int16 g_viewCenterX;
extern int16 g_viewCenterY;
extern const int16 g_sphereRingTable[16];
extern struct Waypoint waypoints[];
extern int16 waypointIndex;
extern int16 g_unusedWaypointTail;
extern const struct ThreatType g_threatTypes[];
extern struct AircraftType aircraftTypes[]; /* 32-byte type records */
extern struct Sam sams[39];
extern int16 g_bombDamageMask;
extern int16 g_fuelRemaining;
extern int16 g_decoyCount[];
extern struct MissileSpec missleSpec[];
extern int16 missileSpecIndex;
extern int16 g_gunAmmo;
extern int16 g_difficulty;
extern int16 g_difficultyTier;
extern int16 g_inputDisabled;
extern int16 g_frameRateScaling;
extern struct Missile missiles[20];
extern const int16 g_maneuverTable[3][8][8];
extern int32 g_projInterpX[];
extern int32 g_projInterpY[];
extern int16 g_threatScopeRange;
extern int16 g_trackedEnemyIdx;
extern int16 frameTick;
extern int16 g_threatActiveTimer;
extern int16 g_smokeSourceIdx;
extern int16 g_scopeSweepTimer;
extern int16 g_padlockAircraft;
extern int16 g_prevThreatIndex;
extern const int16 g_weaponMarkerBoxX[];
extern uint8 g_renderPageToggle;
extern const uint8 g_colorPalettes[];
extern const int16 g_dirGridOffsets[];
extern struct NeighborSampling g_neighborSampling;
extern const int16 g_lodObjectCount[];
extern const int16 g_lodGridDim[];
extern size_t size3d3;
extern uint16 buf3d3[100];
extern unsigned int size3d3_2;
extern int16 sign3dt;
extern uint16 sizes3dt[];
extern uint16 matrix3dt[5][32];
extern int16 g_modelOffsetTable[32];
extern size_t size3d3_4;
extern size_t size3d3_5;
extern size_t size3d3_6;
extern size_t size3d3_3;
extern int16 sign3dg;
extern const uint8 g_theaterGrids[];
extern int16 g_unusedLoadDoneFlag;
extern const int16 g_mapTileLodTable[];
extern uint8 g_horizonGroundColor;
extern uint8 colorLut[];
extern int16 g_overlayBaseX[];
extern int16 g_overlayBaseY[];
extern int16 g_objRenderMode;
extern int16 g_viewRotMatrix[9];
extern struct VtxScratch vtxScratch;
extern uint8 flt15_buf2[];
extern const int16 g_angleLut[];
extern int16 g_clipMaxX;
extern int16 g_clipMaxY;
extern int16 g_lineX1;
extern int16 g_lineX2;
extern int16 g_lineY1;
extern int16 g_lineY2;
extern uint8 g_frameSyncPending;
extern uint8 g_timerTickByte[0x21A];
extern uint8 g_halfScaleRender;
extern uint8 g_hudDrawnFlag;
extern uint8 joyData[];
extern uint8 joyAxes[];
extern uint8 g_joyRawX;
extern uint8 g_joyRawY;
extern const uint8 g_rollGeeTable[];
extern int16 g_orientMatrix[];
extern int16 g_yawMatrix[9];
extern int16 g_pitchMatrix[9];
extern int16 g_rollMatrix[9];
extern int16 g_matrixScratch[];
extern char g_orientationDirty;
extern int16 g_setThrust;
extern int16 g_hudBottomY;
extern const int16 g_rearViewShape[];
extern const int16 ammoNumX[];
extern int16 g_tacmapIndicators[];
extern int16 *g_pageFront;
/* The clean-cockpit save-under backing image: a full-screen r2d image holding the
 * static lower cockpit so the cockpit strip / scope panel / map-marker save-unders
 * can restore from it. */
struct R2DImage;
extern struct R2DImage *g_eg2dBacking;
extern int16 g_mapZoomLevel;
extern char g_rollWasNonzero;
extern int16 g_rotationCounter;
extern int16 g_radarScopeRange;
extern int16 g_mapCenterX;
extern int16 g_mapCenterY;
extern char aStallWarning[];
extern char aAccel[];
extern char aTraining[];
extern char aAutopilot[];
extern char aPressAnyKeyToP[];
extern char aTrackcam[];
extern char aAhead[];
extern char aRear[];
extern char aRight[];
extern char aLeft[];
extern char aMap[];
extern char egPrimaryTarget[];
extern char a_3d3_0[];
extern char aOpenErrorOn_3d3_0[];
extern uint8 g_extraScaleShift;
extern char a15flt_xxx[];
extern int16 g_axisInputAccum[];
extern const int16 voiceCueThresholds[];
extern int16 flt15HeaderWord;
extern uint8 flt15_buf1[0x40];
extern size_t flt15_size;
extern int16 g_unusedFrameVal;
extern char strBuf[78];
extern int16 g_rollPitchTrim;
extern int16 g_sphereTiltZ;
extern int16 g_scopeCenterX;
extern int16 g_scopeCenterY;
extern int16 g_extViewPitch;
extern char g_geeStringBuf[];
extern int g_gees;
extern int g_detailLevel;
extern SDL_IOStream *fileHandle;
extern int16 g_threatRefHead;
extern int16 g_friendlyBaseDistance;
extern struct Game far *gameData;
extern int16 g_finalThreatScore;
extern int16 g_threatSiteCount;
extern int16 g_attackRangeX;
extern uint8 buf4_3dg[];
extern int16 g_attackRangeY;
extern uint8 buf3_3dg[];
extern uint8 buf2_3dg[];
extern struct TileObject *g_nearestTileObj;
extern uint8 buf1_3dg[];
extern uint8 buf_3dt[]; // #define MAX_TILE_DATA
extern int16 g_stallSpeed;
extern uint8 g_topLodGrid[];
extern int g_velocity;
extern int16 g_camRotMatrix[];
extern struct MapTarget g_mapTargets[75];
extern int16 g_unusedViewXSnap;
extern uint8 buf3d3_1[0x96];
extern int16 g_bulletTrackCount;
extern int16 g_thrust;
extern int16 g_takeoffNorthDir;
extern int16 g_unusedViewYSnap;
extern uint8 g_mapCellFlags[];
extern int16 g_threatTimerInit;
extern uint8 buf3d3_2[0x96];
extern struct TargetSlot g_targetSlots[];
extern uint8 buf3d3_3[0x96];
extern int32 g_camEyeX;
extern struct SimObject g_simObjects[];
extern int32 g_camEyeY;
extern int16 g_threatRefX;
extern int16 g_liftForce;
extern int16 g_camEyeZ;
extern int16 g_threatRefY;
extern int16 g_viewRoll;
extern int16 g_threatRefZ;
extern int32 g_playerWorldX;
extern struct TileObject nearestTile;
extern int32 g_playerWorldY;
extern struct ReplayLog g_replayLog;
extern uint8 g_modelVertY[0x40];
extern uint8 g_modelVertZ[0x10];
extern int16 g_waypointBearing;
// 16-bit on purpose: view-angle math relies on 16-bit wraparound (the gimbal
// flip in renderFrame, where side views feed roll into pitch). Native int=4
// would make abs()/0x8000 compares misfire and invert the scene.
extern int16 g_viewPitch;
extern int16 g_skyColorIndex;
extern int16 g_sphereRingRadii[];
extern int16 g_hitMapX;
extern int16 g_playerMapX;
extern uint8 g_waterTargetId[];
extern int16 g_hitMapY;
extern int16 sign3d3;
extern int16 g_hitAlt;
extern int16 g_playerMapY;
extern int16 g_mapTargetCount;
extern int16 g_unusedEventHist0;
extern uint8 g_tileKillTally[];
extern int16 g_gunHits;
extern int16 g_unusedEventHist1;
extern uint8 g_unitSideTable[UNIT_STATE_COUNT];
extern int16 g_flightPathMarkerY;
extern int16 g_unusedSavedWord;
extern int g_rollInput;
extern uint16 keyScancode;
extern int16 g_unusedEventHist2;
extern int16 g_projDepth;
/* Sub-pixel (fractional 320-space) screen position of the most recent
 * projectWorldToHudFine(); the integer vtxScratch.vproj.x.lo/y.lo still drives the
 * -1 off-screen sentinel and the reticle range tests, but the target box draws from
 * these floats on the GL overlay so it glides instead of snapping to the 320x200
 * grid up close (mirrors the radar scope's g_scopeFx/Fy). */
extern float g_hudProjXf;
extern float g_hudProjYf;
extern int16 g_scopeClipLeft;
extern int16 g_scopeClipTop;
extern int32 g_viewTargetX;
extern int32 g_viewTargetY;
extern int16 g_crashCamX;
extern uint8 g_landTargetId[];
extern int16 g_viewTargetAlt;
extern int16 g_crashCamY;
extern int16 g_prevScopeRange;
extern int16 g_crashCamZ;
extern int16 g_tileZoomShift;
extern int16 g_enemyAirRemaining;
extern int16 g_mapPlaneCount;
extern int16 g_enemyGroundRemaining;
extern char string_3C04A[80];
extern int16 g_mapMode;
extern char *g_targetNameTable[];
extern int16 g_landingBaseIndex;
extern int16 g_curLod;
extern char g_stringPool[];
extern int16 g_currentWeaponType;
extern int16 g_scopeClipRight;
extern struct TileSceneObject *matrix3dt_2[5][32];
extern int16 g_scopeClipBottom;
extern int16 g_pitchInput;
extern int16 g_cornerSpeed;
extern struct TileSceneObject *g_curTileEntry;
extern int16 g_viewHeading;
extern int16 *g_overlayCenterX;
extern int16 g_firstBaseIndex;
extern uint8 g_highGeeFlag[];
extern int16 *g_overlayCenterY;
extern struct GameComm far *commData;
extern int g_jiffiesPerFrame;
extern int16 g_viewHeadingOffset;
extern int16 gfxBufPtr;
extern int16 g_climbRate;
extern struct Proj3d g_proj3d;
extern size_t size3d3_7;
extern int16 g_viewPosX;
extern int16 g_viewPosY;
extern const int8 g_targetCompatTable[];
extern int16 g_viewPosZ;
extern int16 g_viewPosFracX;
extern int16 g_viewPosFracY;
extern int16 g_viewPosFracZ;
extern int16 g_camEyeFracX;
extern int16 g_camEyeFracY;
extern int16 g_camEyeFracZ;
extern int16 *g_mapTerrainMode;
extern uint16 g_frameTimingAccum;
extern int16 g_offscreenProjX;
extern int16 *g_viewParams;
extern int16 g_sphereRadius;
extern int16 g_sphereDistZ;
extern int16 g_spherePitch;
extern int16 g_sphereRoll;
extern int16 g_frameSyncWait;
extern int16 g_kbdSensitivity;
extern int16 g_fireCooldown;
extern int16 g_objColorBase;
extern int16 g_objLocalX;
extern int16 g_objLocalY;
extern int16 g_objLocalZ;
extern int16 g_tileEntryIdx;
extern int16 g_tileWorldSize;
extern int16 g_tileGridDim;
extern int16 g_mapOriginX;
extern int16 g_mapOriginY;
extern int16 g_threatSpec;
extern int16 g_acqRange;
extern int16 g_acqAimY;
extern int16 g_lockToneFlag;
extern int16 g_targetRange;
extern int16 g_unusedHudFlag;
extern int16 g_targetBearing;
extern int16 g_aamLeadDist;
extern int16 g_axisInput1;
extern int16 *g_targetViewParams;
extern int16 g_trkRange;
extern int16 g_trkBearing;
extern int16 g_trkSize;
extern int16 g_trkScale;
extern int16 g_trkPitch;
extern int16 g_trkRoll;
extern int16 g_rngSeed;
extern uint8 g_objShade;
extern int16 g_lodDistBase;
extern int16 g_lodDistScale;
extern int16 g_lodDistNear;
extern int16 g_lodDistFar;
extern char far *g_modelStreamPtr;
extern int16 g_objRelX;
extern int16 g_objRelY;
extern int16 g_objTransform[4];
extern uint8 g_objHasRotation;
extern int16 g_objDistance;
extern int16 g_modelVtxCount;
extern int16 g_modelEdgeCount;
extern int16 g_modelWideVtxFlag;
extern int16 g_vtxSignMaskLo;
extern int16 g_vtxSignMaskHi;
extern int16 g_sortedObjCount;
extern int16 g_spinAngle;
extern int g_simStepsThisFrame;
extern int g_renderAlphaQ12;
extern int16 g_posVisibleFlag;
extern uint8 g_offscreenRender;
extern int16 g_modelEvenOddBit;
extern int16 g_mapLodIndex;

/* HUD gauge data. Both point into one contiguous block (g_hudTapeTables) so the
 * thousands-altitude tape can read across the digit-strip/heading-table boundary,
 * as it did in the original DOS data segment. */
extern uint8 *g_tapeDigitStrip;
extern uint8 *g_compassTapeBuf;
extern uint8 g_pitchLabelTable[92];
/* HUD tape/sprite descriptor blocks (gfx slot param blocks). */
extern int16 g_tapeText0[11];
extern int16 g_tapeText1[11];
extern int16 g_tapeText2[11];
extern int16 g_tapeText3[11];
extern int16 g_tapeSprite0[15];
extern int16 g_tapeSprite1[15];
extern int16 g_tapeSprite2[15];
extern int16 g_tapeSprite3[15];
/* HUD layout scalars + label scratch */
extern int16 g_tapeOriginX;
extern int16 g_tapeTickPitch;
extern int16 g_speedTapeTickStep;
extern int16 g_altTapeTickStep;
extern int16 g_headingPixPerDeg;
extern int16 g_compassWrapLimit;
extern int16 g_headingModulus;
extern int16 g_headingWrapOffset;
extern int16 g_pitchVtxX0;
extern int16 g_pitchVtxX1;
extern int16 g_pitchVtxX2;
extern int16 g_pitchVtxX3;
extern int16 g_pitchRungVStep;
extern int16 g_pitchDrawX;
extern int16 g_pitchDrawY;
extern int16 g_pitchLabelY;
extern int16 g_pitchLabelX;
extern int16 g_pitchBlitOfs;
extern int16 g_pitchClipMaxX;
extern int16 g_pitchClipMaxY;
extern int16 g_geeReadoutX;
extern int16 g_altRemainder;
extern int16 g_compassScrollIdx;
extern int16 g_compassDrawX;
extern int16 g_tapeRenderX;
extern int16 g_tapeRollOfsB0;
extern int16 g_tapeRollOfsB1;
extern int16 g_tapeRollOfsB2;
extern int16 g_tapeRollOfsB3;
extern int16 g_tapeRollOfsA0;
extern int16 g_tapeRollOfsA1;
extern int16 g_tapeRollOfsA2;
extern int16 g_tapeRollOfsA3;
extern uint8 g_headingBase;
extern uint8 g_tapeCursorBackShift;
extern uint8 g_tapeScaleShift;
extern uint8 g_pitchCenterY;
extern uint8 g_compassMarkerPhase;
extern uint8 g_tapePageCounter;
extern uint8 g_tapeRenderMode;
extern uint8 g_speedLabelBuf[6];
extern uint8 g_altLabelBuf[4];
extern uint8 g_tapeDrawStr[4];
extern uint8 g_tapeColumn;
extern uint8 g_tapeChar;
extern int16 g_tapeCursorX;

/* VGA DAC palette tables. */
extern const uint8 dacValues1[];
extern const uint8 dacValues[480];
extern const uint8 otherDacValues[];
extern const uint8 g_dacGroundPaletteSrc[];

union vtxSignMask_t
{
  struct
  {
    int16 Lo;
    int16 Hi;
  };
  int32 Value;
};
extern vtxSignMask_t g_vtxSignMask;

/* Rasterizer scratch. */
extern int16 g_dirtyRectMinY, g_dirtyRectMaxY;
extern int16 g_clipP1xLo, g_clipP1xHi, g_clipP1yLo, g_clipP1yHi;
extern int16 g_clipP2xLo, g_clipP2xHi, g_clipP2yLo, g_clipP2yHi;
extern int16 g_clipMidxLo, g_clipMidxHi, g_clipMidyLo, g_clipMidyHi;
extern uint8 g_clipOutcode1, g_clipOutcode2, g_clipNeedsSubdiv;
extern int16 g_clipSavedxLo, g_clipSavedxHi, g_clipSavedyLo, g_clipSavedyHi;
extern int16 g_clipSaved2xLo, g_clipSaved2xHi, g_clipSaved2yLo, g_clipSaved2yHi;
extern int16 g_rleRowBase;
extern int16 g_horizonNegPitch, g_horizonSideFlag, g_horizonEdgeX;
extern uint8 g_horizonSkyColor;
extern int16 g_rotSinYaw, g_rotCosYaw;
extern int16 g_primCoordPtr, g_primCountPtr, g_primDataBase;
extern uint8 g_primRunCount, g_faceVtxCount, g_vtxSlotPhase, g_unusedClipFlag, g_edgeRunCount;
/* g_camTransX/g_camTransY are the lo/hi words of the object-origin camera-space
 * accumulators; g_objDir the rotated object facing; g_rotInputX a per-point scratch. */
extern int16 g_camTransXLo, g_camTransXHi, g_camTransYLo, g_camTransYHi;
extern int16 g_objDirX, g_objDirY, g_objDirZ, g_rotInputX;

#endif /* F15_SE2_EGDATA */
