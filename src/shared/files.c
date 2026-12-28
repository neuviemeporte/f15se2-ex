/*
 * files.c - open and close wrappers
 */
#include "common.h"

SDL_IOStream *openFileWrapper(const char *filename, int mode) {
    return openFile(filename, mode);
}

void closeFileWrapper(SDL_IOStream *handle) {
    closeFile(handle);
}
