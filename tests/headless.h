// Headless test support for LINK_CORE behavior tests.
//
// Tests that link the whole f15se2_core library exercise the *real* game code.
// Call test_headless_init() once at the top of main(), before touching any
// SDL-backed subsystem, so the test runs without a display, GPU, or audio
// device (CI-safe): SDL uses its dummy video/audio drivers and the game's 3D
// path selects the software backend (no GL context needed).
#ifndef F15_TEST_HEADLESS_H
#define F15_TEST_HEADLESS_H

#include <SDL3/SDL.h>

// Exit code ctest reports as "skipped" (SKIP_RETURN_CODE in CMakeLists.txt).
#define TEST_SKIP_EXIT_CODE 77

// GitHub Actions (like most CI services) sets CI. There, a test must not pass by
// skipping itself or by creating its own reference image.
static inline bool test_running_in_ci(void) {
    const char *ci = SDL_getenv("CI");
    return ci && *ci && SDL_strcmp(ci, "false") != 0 && SDL_strcmp(ci, "0") != 0;
}

static inline void test_headless_init(void) {
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    // The game reads F15_RENDER to pick a 3D backend; force the software path
    // so no OpenGL context is created. SDL_setenv_unsafe is portable (incl. MSVC).
    SDL_setenv_unsafe("F15_RENDER", "software", 1);
}

// GL variant (Linux): SDL's offscreen driver makes a real OpenGL context through EGL
// without a display server. Mesa's llvmpipe is requested so the image is the same on
// every machine; the caller checks GL_RENDERER, because another vendor's EGL may win.
static inline void test_headless_gl_init(void) {
    // Override priority: a VR build's gfx_videoInit() sets this hint to x11.
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "offscreen", SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
    SDL_setenv_unsafe("F15_RENDER", "opengl1", 1);
    SDL_unsetenv_unsafe("F15_WIDESCREEN");
    SDL_setenv_unsafe("LIBGL_ALWAYS_SOFTWARE", "1", 1);
    SDL_setenv_unsafe("GALLIUM_DRIVER", "llvmpipe", 1);
    // A VR build must not start a headset session.
    SDL_setenv_unsafe("XR_RUNTIME_JSON", "/dev/null", 1);
}

#endif // F15_TEST_HEADLESS_H
