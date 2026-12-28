/*
 * pictures.c - load pictures by name, into a page or a sprite buffer; shared between start, egame and end
 */
#include "common.h"

void openShowPic(const char *filename, int page) {
    SDL_IOStream *fileHandle;
    fileHandle = openFileWrapper(filename, 0);
    showPicFile(fileHandle, page);
    closeFileWrapper(fileHandle);
}

void loadPic(const char *filename, int segment) {
    SDL_IOStream *handle;
    handle = openFileWrapper(filename, 0);
    decodePic(handle, segment);
    closeFileWrapper(handle);
}
