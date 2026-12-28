#ifndef F15_SE2_EGFLIGHT
#define F15_SE2_EGFLIGHT
/* public interface of egflight.c */

void stepFlightModel(void);
void renderView(void);
int16 isqrt(int16 value);
/* External-camera heading after one frame of following target, turning at most maxStep. */
int16 followCameraHeading(int16 current, int16 target, int maxStep);
/* Side-view heading for an aircraft heading: whichever side is nearer to current. */
int16 nearestSideHeading(int16 current, int16 aircraftHeading);
/* Side-view turn limit for an aircraft pitch: maxStep up to 45deg, 0 from 60deg. */
int sideCameraTurnLimit(int maxStep, int16 pitch);
void computeTrackingCameraAngles(int32 targetX, int32 targetY, int16 targetAlt,
                                 int32 viewX, int32 viewY, int16 viewAlt,
                                 int16 *heading, int16 *pitch);
void computeCamera(void);
void drawThrottleGauge(void);
void drawFuelGauge(void);

#endif /* F15_SE2_EGFLIGHT */
