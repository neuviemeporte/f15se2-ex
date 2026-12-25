#ifndef F15_SE2_EGFLIGHT
#define F15_SE2_EGFLIGHT
/* public interface of egflight.c */

void stepFlightModel(void);
void renderFrame(void);
int16 isqrt(int16 value);
void UpdateThrottleState(void);
void drawFuelGauge(void);

#endif /* F15_SE2_EGFLIGHT */
