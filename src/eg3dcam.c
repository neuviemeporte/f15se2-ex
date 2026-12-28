/* eg3dcam.c - position and rotation of the 3D camera */
#include "eg3dcam.h"
#include "egcode.h"
#include "egdata.h"

void setViewRotation(int16 rotX, int16 rotY, int16 rotZ) {
    buildRotationMatrixFar(viewRotMatrix, -rotX, -rotY, -rotZ);
}

void setViewPosition(int16 viewX, int16 viewY, int16 viewZ) {
    viewPosX = viewX;
    viewPosY = viewY;
    viewPosZ = viewZ;
    g_viewPosFracX = g_viewPosFracY = g_viewPosFracZ = 0;
}

/* Q8 sub-unit remainder of the viewer position (true = viewPosX/Y/Z + frac/256).
 * Cleared by setViewPosition, so callers with sub-unit knowledge opt in after it. */
void setViewPositionFrac(int fracX, int fracY, int fracZ) {
    g_viewPosFracX = (int16)fracX;
    g_viewPosFracY = (int16)fracY;
    g_viewPosFracZ = (int16)fracZ;
}
