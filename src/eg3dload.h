#ifndef F15_SE2_EG3DLOAD
#define F15_SE2_EG3DLOAD
/* public interface of eg3dload.c */
#include "egtypes.h"

/* The loaders show a message and return false when a file is damaged. */
bool load3DAll();
void extendTileReach(int lod, const struct TileSceneObject *object, const char *model);
void printBadModel(const char *fileName, int shape);
void showLoadError(const char *);
void replaceExtension(char *path, const char *extension);

#endif /* F15_SE2_EG3DLOAD */
