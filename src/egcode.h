#ifndef F15_SE2_EGCODE
#define F15_SE2_EGCODE
/* routines that were assembly in the original */
#include "inttype.h"
#include <dos.h>
#include "egtypes.h"
#include <stddef.h>

typedef struct SDL_IOStream SDL_IOStream;

int loadF15DgtlBin();
void setupDac();
int fixedMulQ15Round(int a, int b);
int16 cosine(int16 angle);
int16 sine(int16 angle);
void runGameLoop();
void gameMainLoop();
int drawCenteredLabelBox(int panel, const char *text);
void picBlit(SDL_IOStream *handle, int unk);
void shiftLongLeftInPlace(int count, long *ptr);
void shiftLongRightInPlace(int count, long *ptr);
int FAR fillPolygon(int pointCount, int *points, int edgeColor);
int FAR drawFlatHorizon(int skyColor);
int FAR transformAndCullObjectFar(int relX, int relY, int relZ);
/* Skip the terrain tiles that are out of view: beginTileCulling() for each level of
 * detail, then go along each row of cells with seekTile() and tileOutsideView(). */
void FAR beginTileCulling(int relX, int relY, int relZ, const int16 *reach);
void FAR seekTile(int cellsX, int cellsY);
int FAR tileOutsideView(void);
int FAR advanceModelPointerLod();
int FAR renderSortedListFar();
int FAR findVisiblePlanesFar();
int FAR rotateSharedVerticesFar();
int FAR projectModelEdgesFar();
int FAR buildRotationMatrixFar(int16 *matrix, int angleX, int angleY, int angleZ);
int FAR multiplyMatrix3x3Far(const int16 *matA, const int16 *matB, int16 *result);
int FAR r3d_objTransformFar(char FAR *model, int yaw, int pitch, int roll,
                            int posX, int posY, int posZ,
                            int16 *combined, long *camBase, long *camX, long *camY,
                            int *shade);
/* World point (view-relative, transformAndCullObject arg order) -> scene camera
 * space; the 3D line primitive (tracers / explosion sparks) transforms each
 * endpoint with this. */
void FAR r3d_worldPointToCameraFar(int relY, int relZ, int relX,
                                   long *baseX, long *camX, long *camY);
/* Queue a camera-space 3D line into the software depth-sorted line list (drawn,
 * occluded + interleaved with objects, by renderSortedListFar). */
void FAR r3d_submitLineFar(long baseXA, long camXA, long camYA,
                           long baseXB, long camXB, long camYB, int color);
/* Widen the object frustum cull (transformAndCullObject) to a wider-than-4:3 view
 * cone, so widescreen 3D fetches the peripheral models the central frustum would
 * reject. The X/Y half-extents are scaled by numX/denX and numY/denY (window vs
 * the centred 4:3 sub-rect). Set 1,1,1,1 to disable (the software path default).
 * Only the angular cull is widened; the near/far depth and max-distance gates are
 * unchanged. The GL backend sets this per scene in gl_beginScene. */
void r3d_setObjCullWiden(int numX, int denX, int numY, int denY);
int FAR drawModelDisplayList();
int16 FAR fillSpanRect(const struct PageDesc *pageDesc, int16 left, int16 top, int16 right, int16 bottom);
int FAR fillSpanRectImmediate(const struct PageDesc *pageDesc, int left, int top, int right, int bottom);
int FAR drawClipLineGlobal();
int FAR clipLineToWindow(void);
int FAR fillScanlineSpans();
int FAR resetScanlineSpans();
int FAR clipAndRasterizeEdge();
void FAR setupHudLayoutFar();
void FAR drawHudTapesFar();
/* HUD pitch-ladder maths - eghudr.c */
int FAR CDECL hudPitchScale(int ap);
void FAR CDECL gfx_drawTapeTicks(int16 startRow, int16 firstLabel, int16 smallHud, int16 side);
void FAR CDECL hudRotateLadder(int16 di);
void FAR hudRotateLadderF(int16 di, float dyFrac, float *outX, float *outY);
void FAR hudLabelBasis(float *exX, float *exY, float *eyX, float *eyY);
int far readCalibratedJoystick();
int setInt9Handler();

void setTimerIrqHandler();
void restoreTimerIrqHandler();
/* per-tick game work + its registration hook (shared/timer.c + egsys.c) */
void setTimerTickHook(void(far *fn)(void));
void advanceTimerTick(void);
/* Advance the 60 Hz tick counters from the monotonic clock (call while polling
 * a tick counter); timerYield also sleeps a touch so the wait doesn't peg a core. */
void timerPump(void);
void timerYield(void);
uint64 timerNowNs(void);
int getTimeOfDay();
SDL_IOStream *openFile(const char *path, int mode);
void closeFile(SDL_IOStream *handle);
size_t fileRead(void *ptr, size_t size, size_t count, SDL_IOStream *handle);

void FAR drawOrQueueObject(char FAR *model, int yaw, int pitch, int roll, int posX, int posY, int posZ);
void FAR projectSceneShadow(char FAR *model, int yaw, int posX, int posY, int posZ);

#endif /* F15_SE2_EGCODE */
