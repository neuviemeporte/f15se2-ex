#ifndef F15_SE2_EGFRAME
#define F15_SE2_EGFRAME
/* public interface of egframe.c */
#include "inttype.h"

void updateMission(void);
void releaseDecoy(int16 decoyType);
void resupplyAircraft(void);
void drawWeaponAmmo();
void drawWeaponSelectMarker(int16 weaponIdx);
void finalizeMission(int outcome);
void directorViewObject(int16 viewObj, uint16 priority);
void setDirectorView(ViewMode viewMode, int16 delay);
void logMissionEvent(int16 eventType, int16 eventArg);
void buildTargetLabel(int16 targetIdx);
void loadMissionWorld();

#endif /* F15_SE2_EGFRAME */
