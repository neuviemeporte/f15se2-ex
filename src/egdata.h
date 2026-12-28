#ifndef F15_SE2_EGDATA
#define F15_SE2_EGDATA
/* Public egame globals (defined in egdata.c). */
#include "inttype.h"
#include "struct.h"
#include "comm.h"
#include "shared/globals.h"
#include <stdio.h>
#include "egtypes.h"
#include "egmission.h"

/*
 * The 3D world data lives in one contiguous far buffer. The aircraft-model region
 * (aircraftModels) sits AIRCRAFT_MODELS_OFFSET bytes into the region/object buffer
 * (world3dData): shapeDataOffset() (egmath.c) addresses models as the offset
 * difference &aircraftModels[off] - world3dData and drawWorldObject() re-adds it, so the
 * round-trip only resolves at that exact spacing.
 *
 * world3dData is a single contiguous buffer (egfarbuf.c) and aircraftModels is a view
 * into it at the fixed offset, so the spacing is guaranteed by construction.
 */
extern char far world3dData[];
#define aircraftModels (world3dData + AIRCRAFT_MODELS_OFFSET)

extern struct SpriteParams gaugeSpriteParams;
extern struct SpriteParams blitSpriteParams;
extern uint8 dacSupported;
extern int16 exitCode;
extern int16 voiceDataSize;
extern char *regionFileName;
extern int allocSize;
extern int16 viewCenterX;
extern int16 viewCenterY;
extern const int16 horizonSkyRadiuses[16];
extern struct Waypoint waypoints[];
extern int16 waypointIndex;
extern const struct ThreatType threatTypes[];
extern struct AircraftType aircraftTypes[]; /* 32-byte type records */
extern struct WeaponSpec weaponSpecs[39];
extern int16 playerDamageMask;
extern int16 fuelRemaining;
extern int16 decoyCount[];
extern struct WeaponSlot weaponSlots[];
extern int16 weaponSlotIndex;
extern int16 gunAmmo;
extern int16 difficulty;
extern int16 difficultyTier;
extern int16 inputDisabled;
extern int16 framesPerSecond;
extern struct PlayerWeapon playerWeapons[20];
extern const int16 maneuverTable[3][8][8];
extern int32 g_projInterpX[];
extern int32 g_projInterpY[];
extern int16 threatScopeRange;
extern int16 frameTick;
extern int16 alertTimer;
extern int16 smokeSourceIdx;
extern int16 scopeSweepTimer;
extern int16 escortAircraftSlot;
extern const uint8 colorPalettes[4][16];
extern const int16 neighborX[9];
extern const int16 neighborY[9];
extern const int16 lodGridDim[];
extern size_t regionShapeCount;
extern uint16 regionShapeOffsets[100];
extern unsigned int shapeDataSize;
extern int16 tileFileSignature;
extern uint16 tileCounts[];
extern uint16 tileObjectCounts[5][32];
extern size_t coordCountX;
extern size_t coordCountY;
extern size_t coordCountZ;
extern size_t sharedVertexCount;
extern int16 gridFileSignature;
extern const uint8 theaterGrids[8][64];
extern uint8 horizonGroundColor;
extern uint8 colorLut[];
extern int16 lodDistances[8], cullDistances[8];
extern const int16 nearClipDistances[8];
extern int16 cullPaddingTableX[];
extern int16 cullPaddingTableY[];
extern int16 objSizeClass;
extern int16 viewRotMatrix[9];
extern struct VtxScratch vtxScratch;
extern uint8 scratchBuf[];
extern const int16 sineTable[];
extern int16 clipMaxX;
extern int16 clipMaxY;
extern int16 lineX1;
extern int16 lineX2;
extern int16 lineY1;
extern int16 lineY2;
extern uint8 timerTickByte;
extern uint8 halfScaleRender;
extern uint8 hudDrawnFlag;
extern uint8 joyAxes[];
extern uint8 joyRawX;
extern uint8 joyRawY;
extern int16 orientMatrix[];
extern char orientationDirty;
extern int16 throttle;
extern int16 ammoCountX[3];
extern struct PanelIndicator panelIndicators[20];
extern struct PageDesc *pageFront;
/* The clean-cockpit save-under backing image: a full-screen r2d image holding the
 * static lower cockpit so the cockpit strip / scope panel / map-marker save-unders
 * can restore from it. */
struct R2DImage;
extern struct R2DImage *g_eg2dBacking;
extern int16 mapZoomLevel;
extern char rollWasNonzero;
extern int16 rotationCounter;
extern int16 radarScopeRange;
extern int16 mapCenterX;
extern int16 mapCenterY;
extern char egPrimaryTarget[];
extern uint8 extraScaleShift;
extern char aircraftModelFile[];
extern int16 buttonKeys[];
extern int16 fileHeaderWord;
extern int16 sharedShapeOffsets[32];
extern size_t offsetCount;
extern char stringBuffer[78];
extern int16 flightPathPitchOffset;
extern int16 negSinOfRoll;
extern char geeLoadMsg[];
extern int totalAccelX16;
extern int graphicsDetails;
extern int16 nearestBaseRangeFound;
extern int16 enemyThreatRating;
extern uint8 terrainObjBuf[];
extern int16 stallSpeedScaled;
extern uint8 gridResWorld[];
extern int airspeed;
extern int16 camOrientMatrix[];
extern uint8 objectPointXSlots[0x96];
extern int16 bulletEntryCount;
extern int16 jetThrottleSpeed;
extern int16 startYDirection;
extern int16 alertStateFrames;
extern uint8 objectPointYSlots[0x96];
extern uint8 objectPointZSlots[0x96];
extern int32 camWorldX;
extern int32 camWorldY;
extern int16 aimPointX;
extern int16 camWorldZ;
extern int16 aimPointY;
extern int16 aimPointZ;
extern int16 pointVertPoolOfX[32];
extern int16 pointVertPoolOfY[32];
extern uint8 pointVertPoolOfZ[0x10];
extern int16 navBearingAngle;
// 16-bit on purpose: view-angle math relies on 16-bit wraparound (the gimbal
// flip in renderView, where side views feed roll into pitch). Native int=4
// would make abs()/0x8000 compares misfire and invert the scene.
extern int16 lookPitchAngle;
extern int16 skyFillNo;
extern int16 horizonRadiuses[];
extern int16 recentBlastSiteXPos;
extern int16 jetCoarsePosX;
extern uint8 waterWreckShape[];
extern int16 recentBlastSiteYPos;
extern int16 modelsSignatureFound;
extern int16 recentBlastSiteZPos;
extern int16 jetCoarsePosY;
extern int16 gunDamageTally;
extern int16 flightPathCueRow;
extern uint16 lastKeyPress;
extern int16 screenProjectedDist;
/* Sub-pixel (fractional 320-space) screen position of the most recent
 * projectWorldToHudFine(); the integer vtxScratch.vproj.x.lo/y.lo still drives the
 * -1 off-screen sentinel and the reticle range tests, but the target box draws from
 * these floats on the GL overlay so it glides instead of snapping to the 320x200
 * grid up close (mirrors the radar scope's g_scopeFx/Fy). */
extern float g_hudProjXf;
extern float g_hudProjYf;
extern int16 scopeClipBoundXMin;
extern int16 scopeClipBoundYMin;
extern int16 pilotViewXMap;
extern uint8 groundWreckageObjectShape[];
extern int16 pilotViewYMap;
extern int16 pilotViewZMap;
extern int16 tacmapZoomShiftBits;
extern char hudMsgShown[80];
extern int16 leftScreenDisplayState;
extern int16 landingBaseIndex;
extern int16 mapDetailLevel;
extern int16 curCombatMode;
extern int16 scopeClipBoundXMax;
extern int16 scopeLimitBoundYMax;
extern int16 slowestLevelAirspeed;
extern int16 lookHeadingAngle;
extern int16 *curPaddingX;
extern uint8 pitchLadderVisible[];
extern int16 *curPaddingY;
extern int ticksOfFrame;
extern int16 eyeDirectionDelta;
extern int16 gfxBufSeg;
extern int16 climbRateY;
extern int16 viewPosX;
extern int16 viewPosY;
extern const int8 targetCompatTable[20][TARGETKIND_COUNT];
extern int16 viewPosZ;
extern int16 g_viewPosFracX;
extern int16 g_viewPosFracY;
extern int16 g_viewPosFracZ;
extern int16 g_camEyeFracX;
extern int16 g_camEyeFracY;
extern int16 g_camEyeFracZ;
extern uint16 frameTimingAccum;
extern int16 rotSinPitch;
extern int16 rotCosPitch;
extern int16 rotSinRoll;
extern int16 rotCosRoll;
extern int16 kbdSensitivity;
extern int16 fireCooldown;
extern int16 objColorBase;
extern int16 addedTileIdx;
extern int16 tileSize;
extern int16 tilesPerSide;
extern int16 mapPixelX;
extern int16 mapPixelY;
extern int16 planeSpec;
extern int16 acqRange;
extern int16 seekerTargetBearing;
extern int16 targetRange;
extern int16 targetDir;
extern struct PageDesc *targetViewParams;
extern int16 trkRange;
extern int16 trackBearing;
extern int16 trackZoom;
extern int16 trackCamPitch;
extern uint8 objShade;
extern char far *modelStreamPtr;
extern int16 objRelX;
extern int16 objRelY;
extern int16 objTransform[4];
extern uint8 objHasRotation;
extern int16 objDistance;
extern int16 modelVtxCount;
extern int16 modelPlaneCount;
extern int16 modelWidePlaneMasks;
extern int16 visiblePlanesLo;
extern int16 visiblePlanesHi;
extern int16 sortedObjCount;
extern int16 spinAngle;
extern int g_simStepsThisFrame;
extern int g_renderAlphaQ12;
extern int16 insideObjectCount;
extern uint8 skipSharedVertices;

/* HUD gauge data. Both point into one contiguous block (g_hudTapeTables) so the
 * thousands-altitude tape can read across the digit-strip/heading-table boundary,
 * as it did in the original DOS data segment. */
extern uint8 *tapeDigitStrip;
/* HUD tape/sprite descriptor blocks (gfx slot param blocks). */
extern struct PageDesc tapeText0;
extern struct PageDesc tapeText1;
extern struct PageDesc tapeText2;
extern struct PageDesc tapeText3;
extern int16 tapeSprite2[15];
extern int16 tapeSprite3[15];
/* HUD layout scalars + label scratch */
extern int16 tapeOriginX;
extern int16 tapeTickPitch;
extern int16 speedTapeTickStep;
extern int16 altTapeTickStep;
extern int16 headingPixPerDeg;
extern int16 compassWrapLimit;
extern int16 headingModulus;
extern int16 headingWrapOffset;
extern int16 pitchVtxX0;
extern int16 pitchVtxX1;
extern int16 pitchVtxX2;
extern int16 pitchVtxX3;
extern int16 pitchRungVStep;
extern int16 pitchDrawX;
extern int16 pitchDrawY;
extern int16 pitchLabelY;
extern int16 pitchLabelX;
extern int16 pitchBlitOfs;
extern int16 pitchClipMaxX;
extern int16 pitchClipMaxY;
extern int16 geeReadoutX;
extern int16 altRemainder;
extern int16 compassScrollIdx;
extern int16 compassDrawX;
extern int16 tapeRenderX;
extern int16 tapeRollOfsB0;
extern int16 tapeRollOfsB1;
extern int16 tapeRollOfsB2;
extern int16 tapeRollOfsB3;
extern int16 tapeRollOfsA0;
extern int16 tapeRollOfsA1;
extern int16 tapeRollOfsA2;
extern int16 tapeRollOfsA3;
extern uint8 headingBase;
extern uint8 tapeCursorBackShift;
extern uint8 tapeScaleShift;
extern uint8 pitchCenterY;
extern uint8 compassMarkerPhase;
extern uint8 tapePageCounter;
extern uint8 tapeRenderMode;
extern uint8 speedLabelBuf[6];
extern uint8 altLabelBuf[4];
extern uint8 tapeDrawStr[4];
extern uint8 tapeColumn;
extern uint8 tapeChar;
extern int16 tapeCursorX;

/* VGA DAC palette tables. */
extern const uint8 dacValues1[];
extern const uint8 dacValues[480];
extern const uint8 otherDacValues[];
extern const uint8 dacGroundPaletteSrc[];

/* Rasterizer scratch. */
extern int16 dirtyRectMinY, dirtyRectMaxY;
extern int16 clipP1xLo, clipP1xHi, clipP1yLo, clipP1yHi;
extern int16 clipP2xLo, clipP2xHi, clipP2yLo, clipP2yHi;
extern int16 clipMidxLo, clipMidxHi, clipMidyLo, clipMidyHi;
extern uint8 clipOutcode1, clipOutcode2, clipNeedsSubdiv;
extern int16 clipSavedxLo, clipSavedxHi, clipSavedyLo, clipSavedyHi;
extern int16 clipSaved2xLo, clipSaved2xHi, clipSaved2yLo, clipSaved2yHi;
extern int16 horizonNegPitch, horizonSideFlag, horizonEdgeX;
extern uint8 horizonSkyColor;
extern int16 rotSinYaw, rotCosYaw;
extern uint8 primRunCount, faceVtxCount, vtxSlotPhase, edgeRunCount;
/* g_camTransX/g_camTransY are the lo/hi words of the object-origin camera-space
 * accumulators; g_objDir the rotated object facing; rotInputX a per-point scratch. */
extern int16 camTransXLo, camTransXHi, camTransYLo, camTransYHi;
extern char aRegn_xxx[]; /* the region file name; the program fills in the region and extension */
extern int16 objDirX, objDirY, objDirZ, rotInputX;

#endif /* F15_SE2_EGDATA */
