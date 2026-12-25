#ifndef F15_SE2_EGTARGET
#define F15_SE2_EGTARGET
/* public interface of egtarget.c */

void updateTargetLock();
void drawHudWorldOverlay(void);
int16 findWaypointEntry(int16 mapX, int16 mapY);
int16 computeLoftAngle();
int16 getTargetSymbol(int16 wpIdx);

/* public interface of egtgt2.c */
void projectWorldToHud(int16 worldX, int16 worldY, int16 worldZ);
int16 computeMapTargetRange(int16 targetIdx);
int16 computeSimObjectRange(int16 objIdx);
int16 computeTargetBearing(int16 targetX, int16 targetY, int16 wantBearing);

#endif /* F15_SE2_EGTARGET */
