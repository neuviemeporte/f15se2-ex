cmake_minimum_required(VERSION 3.22)

project(F15SE2-EX
    LANGUAGES C CXX
)

#==============================================================================
# Options
#==============================================================================
# When ON (the default), any third-party dependency not found on the system is
# downloaded and built from source, so the project builds out of the box. Pass
# -DDOWNLOAD_DEPENDENCIES=OFF to require system-provided dependencies instead
# (configuration fails if one is missing).
option(DOWNLOAD_DEPENDENCIES "Download and build missing third-party dependencies from source" ON)

# Sanitizers (GCC/Clang only). Off by default; enable for debugging.
option(ASAN "Build with AddressSanitizer" OFF)
option(UBSAN "Build with UndefinedBehaviorSanitizer" OFF)

# Code coverage (GCC/Clang only). Instruments the game code + tests with gcov so
# `ctest` produces .gcda data that gcovr turns into a report (see the `coverage`
# target). Used by CI to upload to Codecov.
option(COVERAGE "Build with gcov code-coverage instrumentation" OFF)

# When ON, skip the interactive menus and drop straight into a hardcoded
# mission (egame). Handy for iterating on the flight code without clicking
# through the front end each run.
option(AUTOSTART "Skip menus and start a mission directly (DEBUG_AUTOSTART)" OFF)

# When OFF, the whole sound subsystem is compiled out: the SDL3/OPL3/Sound Blaster
# backend (asound/) and the Nuked-OPL3 emulator are dropped and replaced with the
# silent nsound.c no-op backend. Handy for bring-up on a new platform where the
# audio path is unproven — isolates hangs to (or away from) the sound code.
option(AUDIO "Build the sound subsystem (SDL3 OPL3/Sound Blaster backend)" ON)

# The DJGPP toolchain (cmake/i586-pc-msdosdjgpp.cmake, from SDL) sets
# CMAKE_SYSTEM_NAME=DOS.
if(CMAKE_SYSTEM_NAME STREQUAL "DOS")
    set(F15_DOS TRUE)
endif()

# Optional render backends (see "Render backends" below). The software rasterizer
# is not optional: every platform builds it, and it is the runtime fallback.
include(CMakeDependentOption)
cmake_dependent_option(ENABLE_OPENGL1 "Build the OpenGL 1.1 render backend" ON "NOT F15_DOS" OFF)
# OpenXR VR mode on top of the GL backend. Linux/X11 only for now: SteamVR takes GL
# through XR_KHR_opengl_enable with an Xlib/GLX context. Falls back to the flat
# window at runtime when no OpenXR runtime/headset is available.
cmake_dependent_option(VR "Build the OpenXR VR mode (GL backend, Linux/X11)" OFF
    "ENABLE_OPENGL1;UNIX;NOT APPLE;NOT F15_DOS" OFF)

#==============================================================================
# Global settings
#==============================================================================
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

#==============================================================================
# Dependencies
#==============================================================================
if(DOWNLOAD_DEPENDENCIES)
    # Use a system SDL3 if one is available, otherwise build it from source.
    find_package(SDL3 3.4.0 QUIET CONFIG COMPONENTS SDL3)
endif()

if(SDL3_FOUND)
    message(STATUS "Found system SDL3 ${SDL3_VERSION}")
else()
    if(DOWNLOAD_DEPENDENCIES)
        message(STATUS "System SDL3 not found, building it from source")
        include(FetchContent)
        if(F15_DOS)
            # DOS support isn't in a release yet; pin a main commit that carries the
            # DOS video/timer/audio backends and the DJGPP toolchain, the audio
            # ring-buffer fairness fix (PR #16288), the direct gameport joystick
            # read (the BIOS INT 15h axis read it replaces cost tens of
            # milliseconds per call on real hardware), and the gamepad fix that
            # ignores axes a joystick doesn't have (issue #16289).
            FetchContent_Declare(
                SDL3
                URL "https://github.com/libsdl-org/SDL/archive/56a72f8c869fd5ebd69c1bd4ba7abcdf0b7b83b4.tar.gz"
                URL_HASH SHA256=09917d28b4b9e49c68fc4b21a64491429c650dd96c20a28b8eb472f57f517c37
                UPDATE_DISCONNECTED TRUE
            )
        else()
            FetchContent_Declare(
                SDL3
                GIT_REPOSITORY "https://github.com/libsdl-org/SDL.git"
                GIT_TAG "release-3.4.12"
                UPDATE_DISCONNECTED TRUE
            )
        endif()
        FetchContent_MakeAvailable(SDL3)
    else()
        # DOWNLOAD_DEPENDENCIES is off: a system SDL3 is mandatory.
        find_package(SDL3 3.4.0 REQUIRED CONFIG COMPONENTS SDL3)
    endif()
endif()

# FM synthesis. DOS writes the AdLib register stream straight to the OPL at 388h
# that every Sound Blaster carries. Elsewhere there is no OPL chip, so the stream
# is synthesized (Nuked-OPL3) and mixed into the PCM output.
if(F15_DOS)
    set(FM_EMULATION OFF)
else()
    set(FM_EMULATION ON)
endif()

# Nuked-OPL3: the YM3812/OPL2 emulator that turns the ported AdLib driver's
# register state into PCM. Header-light (opl3.c/.h), no CMake of its own, so we
# just pull the sources and compile opl3.c into the target (as C). Only needed
# when FM is synthesized, so skip the fetch otherwise.
include(FetchContent)
if(AUDIO AND FM_EMULATION)
    FetchContent_Declare(
        nuked_opl3
        GIT_REPOSITORY "https://github.com/nukeykt/Nuked-OPL3.git"
        GIT_TAG "cfedb09efc03f1d7b5fc1f04dd449d77d8c49d50"  # master has no release tags
        UPDATE_DISCONNECTED TRUE
    )
    FetchContent_MakeAvailable(nuked_opl3)
endif()


#==============================================================================
# Sources
#==============================================================================
set(SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src")

# The four original DOS programs (f15 / start / egame / end) are being merged
# into a single SDL executable.
set(F15SE2_SOURCES

    # Shared gfx-slot / timer / misc / pic / overlay basics
    ${SRC_DIR}/input.c
    ${SRC_DIR}/shared/miscimpl.c
    ${SRC_DIR}/shared/ovlimpl.c
    ${SRC_DIR}/shared/picimpl.c
    ${SRC_DIR}/shared/timer.c

    # Shared file + string helpers
    ${SRC_DIR}/shared/file_io.c
    ${SRC_DIR}/shared/cleanup.c
    ${SRC_DIR}/shared/text.c
    ${SRC_DIR}/shared/files.c
    ${SRC_DIR}/shared/pictures.c
    ${SRC_DIR}/shared/globals.c

    # f15 launcher
    ${SRC_DIR}/f15.c
    ${SRC_DIR}/log.c
    ${SRC_DIR}/gfx_impl.c
    ${SRC_DIR}/joystick.c
    ${SRC_DIR}/hdsprite.c

    # start
    ${SRC_DIR}/stmain.c
    ${SRC_DIR}/stmissn.c
    ${SRC_DIR}/stsprit.c
    ${SRC_DIR}/stpilot.c
    ${SRC_DIR}/stterr.c
    ${SRC_DIR}/st3dload.c
    ${SRC_DIR}/stgen.c
    ${SRC_DIR}/stdata.c
)

# egame (in-flight) module
set(EGAME_SOURCES
    ${SRC_DIR}/egmain.c
    ${SRC_DIR}/egskygnd.c
    ${SRC_DIR}/egframe.c
    ${SRC_DIR}/eg3dview.c
    ${SRC_DIR}/eg3dproj.c
    ${SRC_DIR}/eg3dgrid.c
    ${SRC_DIR}/eg3dload.c
    ${SRC_DIR}/eg3dmap.c
    ${SRC_DIR}/eg3dvp.c
    ${SRC_DIR}/eg3dcam.c
    ${SRC_DIR}/egflight.c
    ${SRC_DIR}/egthreat.c
    ${SRC_DIR}/egcombat.c
    ${SRC_DIR}/egtacmap.c
    ${SRC_DIR}/egdraw.c
    ${SRC_DIR}/egscope.c
    ${SRC_DIR}/egtarget.c
    ${SRC_DIR}/egmath.c
    ${SRC_DIR}/egkeys.c
    ${SRC_DIR}/egdata.c
    ${SRC_DIR}/egfarbuf.c
    ${SRC_DIR}/eg3dmath.c
    ${SRC_DIR}/eghudr.c
    ${SRC_DIR}/eg3drast.c
    ${SRC_DIR}/r3d.c
    ${SRC_DIR}/r3d_sw.c
    ${SRC_DIR}/r3dmesh.c
    ${SRC_DIR}/r2d.c
    ${SRC_DIR}/egsys.c
    ${SRC_DIR}/egtick.c
    ${SRC_DIR}/eginput.c
)

# audio backend: the real ASOUND AdLib driver on SDL3, or the silent nsound.c
# no-op backend (AUDIO=OFF). Both satisfy the same audio_* / loadF15DgtlBin ABI.
if(AUDIO)
    list(APPEND EGAME_SOURCES
        ${SRC_DIR}/asound/asound_model.c
        ${SRC_DIR}/asound/asopl.c
        ${SRC_DIR}/asound/asound_sdl.c
    )
else()
    list(APPEND EGAME_SOURCES ${SRC_DIR}/asound/nsound.c)
endif()

# end (debrief) module
set(END_SOURCES
    ${SRC_DIR}/enmain.c
    ${SRC_DIR}/enworld.c
    ${SRC_DIR}/eninput.c
    ${SRC_DIR}/enaward.c
    ${SRC_DIR}/endbrui.c
    ${SRC_DIR}/endbrf.c
    ${SRC_DIR}/endata.c
)

list(APPEND F15SE2_SOURCES ${EGAME_SOURCES})
list(APPEND F15SE2_SOURCES ${END_SOURCES})

#==============================================================================
# Target
#==============================================================================
# The .c files are compiled as C++ (const linkage rules, overloads, etc.).
# vgapal.c is a standalone tool pulled in only by its own tests.
set_source_files_properties(
    ${F15SE2_SOURCES}
    ${SRC_DIR}/vgapal.c
    PROPERTIES LANGUAGE CXX
)

# Some tests use std::thread; link a threads library explicitly so it resolves
# across toolchains (not all fold pthread into libc). DJGPP has no pthreads and the
# tests aren't cross-built for DOS, so skip it there.
if(NOT F15_DOS)
    find_package(Threads REQUIRED)
endif()

#------------------------------------------------------------------------------
# Sanitizers (GCC/Clang, opt-in). Applied at directory scope so the executable
# and the tests (which each compile the game code they exercise) are instrumented
# consistently.
#------------------------------------------------------------------------------
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    set(SANITIZERS "")
    if(ASAN)
        list(APPEND SANITIZERS address)
    endif()
    if(UBSAN)
        list(APPEND SANITIZERS undefined)
    endif()
    if(SANITIZERS)
        list(JOIN SANITIZERS "," SANITIZER_LIST)
        message(STATUS "Building with sanitizers: ${SANITIZER_LIST}")
        add_compile_options(-fsanitize=${SANITIZER_LIST} -fno-omit-frame-pointer -g)
        add_link_options(-fsanitize=${SANITIZER_LIST})
    endif()

    # Coverage instrumentation (directory scope, so the core library and every
    # test object are instrumented consistently). --coverage implies -g and
    # disables optimisation-driven inlining that would confuse line mapping.
    if(COVERAGE)
        message(STATUS "Building with gcov coverage instrumentation")
        add_compile_options(--coverage -O0 -g)
        # GCC emits absolute .gcno paths with this, so gcovr resolves sources
        # regardless of cwd; Clang doesn't recognise the flag.
        add_compile_options($<$<CXX_COMPILER_ID:GNU>:-fprofile-abs-path>)
        add_link_options(--coverage)
    endif()
endif()

# The whole game except the launcher main() is a static core library. The
# executable is just f15.c linked against it; migrated behavior tests link the
# same library and exercise the real implementations headless (SDL dummy
# drivers), so the game code compiles once instead of per-test.
set(F15SE2_CORE_SOURCES ${F15SE2_SOURCES})
list(REMOVE_ITEM F15SE2_CORE_SOURCES ${SRC_DIR}/f15.c)

# opl3.c (the OPL emulator) is only pulled in when FM is synthesized.
set(AUDIO_SOURCES "")
if(AUDIO AND FM_EMULATION)
    list(APPEND AUDIO_SOURCES ${nuked_opl3_SOURCE_DIR}/opl3.c)
endif()

add_library(f15se2_core STATIC
    ${F15SE2_CORE_SOURCES}
    ${AUDIO_SOURCES}
)
target_include_directories(f15se2_core BEFORE PUBLIC
    ${SRC_DIR}/compat64
    ${SRC_DIR}
    ${SRC_DIR}/shared
    ${SRC_DIR}/generated
)
target_include_directories(f15se2_core PRIVATE
    ${SRC_DIR}/asound
)
if(AUDIO AND FM_EMULATION)
    target_include_directories(f15se2_core PRIVATE ${nuked_opl3_SOURCE_DIR})
    target_compile_definitions(f15se2_core PRIVATE F15_FM_EMULATION=1)
endif()
# Keep the log.h diagnostics live (the Log* macros compile out without DEBUG).
target_compile_definitions(f15se2_core PUBLIC DEBUG)
if(AUTOSTART)
    target_compile_definitions(f15se2_core PUBLIC DEBUG_AUTOSTART)
endif()
target_link_libraries(f15se2_core PUBLIC SDL3::SDL3)
# libstdc++ before GCC 9.1 ships std::filesystem in a separate library (e.g. RHEL 8's GCC 8).
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 9.1)
    target_link_libraries(f15se2_core PUBLIC stdc++fs)
endif()

#------------------------------------------------------------------------------
# Render backends. Each optional backend is one module: its source, its libraries
# and an F15_RENDER_<NAME> define that adds it to the probe list in r3d.c. The
# software backend (r3d_sw.c) is always in the core and is probed last.
#------------------------------------------------------------------------------
function(add_render_backend name source)
    set_source_files_properties(${source} PROPERTIES LANGUAGE CXX)
    target_sources(f15se2_core PRIVATE ${source})
    target_compile_definitions(f15se2_core PRIVATE F15_RENDER_${name})
    if(ARGN)
        target_link_libraries(f15se2_core PUBLIC ${ARGN})
    endif()
endfunction()

if(ENABLE_OPENGL1)
    # Immediate-mode GL 1.x needs only the base GL library; SDL3 supplies the GL
    # headers and context management.
    find_package(OpenGL REQUIRED)
    add_render_backend(OPENGL1 ${SRC_DIR}/r3d_gl.c OpenGL::GL)
endif()

if(VR)
    find_package(OpenXR CONFIG QUIET)
    if(OpenXR_FOUND)
        message(STATUS "Found system OpenXR")
    elseif(DOWNLOAD_DEPENDENCIES)
        message(STATUS "System OpenXR not found, building the loader from source")
        set(DYNAMIC_LOADER OFF CACHE BOOL "" FORCE) # link the loader in statically
        set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(
            OpenXR
            GIT_REPOSITORY "https://github.com/KhronosGroup/OpenXR-SDK.git"
            GIT_TAG "release-1.1.65"
            UPDATE_DISCONNECTED TRUE
        )
        FetchContent_MakeAvailable(OpenXR)
    else()
        find_package(OpenXR REQUIRED CONFIG)
    endif()
    find_package(X11 REQUIRED)
    set_source_files_properties(${SRC_DIR}/xr.c PROPERTIES LANGUAGE CXX)
    target_sources(f15se2_core PRIVATE ${SRC_DIR}/xr.c)
    target_compile_definitions(f15se2_core PRIVATE F15_VR)
    target_link_libraries(f15se2_core PUBLIC OpenXR::openxr_loader OpenGL::GLX X11::X11)
endif()

add_executable(f15se2 ${SRC_DIR}/f15.c)
# DOS 8.3 filenames cap the base name at 8 chars, so "f15se2-ex" (9) becomes
# "f15se2ex" there; other platforms keep the full name.
if(F15_DOS)
    set_target_properties(f15se2 PROPERTIES OUTPUT_NAME "f15se2ex")
else()
    set_target_properties(f15se2 PROPERTIES OUTPUT_NAME "f15se2-ex")
endif()
target_link_libraries(f15se2 PRIVATE f15se2_core)

# Look for bundled shared libraries (e.g. libSDL3.so / libSDL3.dylib) next to the
# executable at runtime, so a packaged release is self-contained and does not rely
# on a system-installed SDL3. On Windows DLLs are found in the exe's directory
# automatically; this only affects the ELF/Mach-O loaders.
if(APPLE)
    set_target_properties(f15se2 PROPERTIES
        BUILD_WITH_INSTALL_RPATH TRUE
        INSTALL_RPATH "@executable_path")
elseif(UNIX)
    set_target_properties(f15se2 PROPERTIES
        BUILD_WITH_INSTALL_RPATH TRUE
        INSTALL_RPATH "$ORIGIN")
endif()

# Put each routine and object in its own section so the DOS linker can discard
# unused translated code. This reduces the Release binary without changing the
# instruction set or tuning for a particular processor.
if(F15_DOS)
    target_compile_options(f15se2_core PRIVATE
        $<$<CONFIG:Release>:-ffunction-sections>
        $<$<CONFIG:Release>:-fdata-sections>
    )
    target_compile_options(f15se2 PRIVATE
        $<$<CONFIG:Release>:-ffunction-sections>
        $<$<CONFIG:Release>:-fdata-sections>
    )
    target_link_options(f15se2 PRIVATE $<$<CONFIG:Release>:-Wl,--gc-sections>)
endif()

# Autogenerate header file with version string
add_custom_target(GenerateVersionHeader ALL
    COMMAND ${CMAKE_COMMAND}
        -D SRC_DIR=${SRC_DIR}
        -P "GenerateVersion.cmake"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    BYPRODUCTS "${SRC_DIR}/generated/version.h"
)
add_dependencies(f15se2_core GenerateVersionHeader)

# Strip symbols from Release builds to shrink the binary (GNU/Clang only; MSVC
# already keeps debug info in a separate .pdb rather than the exe itself).
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_link_options(f15se2 PRIVATE $<$<CONFIG:Release>:-s>)
endif()

# Pack the DOS Release executable with UPX when it's installed, so the game and its
# data fit on a single 1.44 MB floppy. DOS only: on the desktop a packed binary buys
# little and trips antivirus heuristics and AppImage/macOS tooling.
if(F15_DOS AND CMAKE_BUILD_TYPE STREQUAL "Release")
    find_program(UPX_EXECUTABLE NAMES upx upx-ucl)
    set(UPX_ARGS "--lzma" CACHE STRING "UPX options for packing the DOS executable")
    if(UPX_EXECUTABLE)
        separate_arguments(UPX_ARG_LIST UNIX_COMMAND "${UPX_ARGS}")
        add_custom_command(TARGET f15se2 POST_BUILD
            COMMAND ${UPX_EXECUTABLE} -q ${UPX_ARG_LIST} $<TARGET_FILE:f15se2>
            COMMENT "Packing $<TARGET_FILE_NAME:f15se2> with UPX"
            VERBATIM
        )
    else()
        message(STATUS "UPX not found: the DOS executable will not be packed "
                       "(install upx or upx-ucl for a floppy-sized build)")
    endif()
endif()

#==============================================================================
# Compiler warnings (game code, compiled once into the core library)
#==============================================================================
if(
    CMAKE_CXX_COMPILER_ID STREQUAL "GNU"
    OR
    (
        CMAKE_CXX_COMPILER_ID MATCHES "Clang"
        AND
        NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
    )
)
    target_compile_options(f15se2_core PRIVATE
        -Wall
        -Wno-unused
        -Wno-unused-variable
        -Wno-unused-parameter
        -Wno-unused-function
        -Wno-unused-but-set-variable
        -Wno-deprecated-declarations
        -Wno-deprecated
        $<$<CXX_COMPILER_ID:Clang>:-ferror-limit=1000>
        $<$<CXX_COMPILER_ID:AppleClang>:-ferror-limit=1000>
        $<$<CXX_COMPILER_ID:GNU>:-fmax-errors=1000>
    )
    # No implicit integer truncation in our own sources (the OPL emulator is third-party).
    set_source_files_properties(
        ${F15SE2_SOURCES}
        ${SRC_DIR}/asound/nsound.c
        ${SRC_DIR}/r3d_gl.c
        ${SRC_DIR}/vgapal.c
        ${SRC_DIR}/xr.c
        PROPERTIES COMPILE_OPTIONS "-Wconversion;-Wno-sign-conversion"
    )
elseif(
    MSVC
    OR
    CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
)
    if(false)
        add_compile_options(
      $<$<CONFIG:Debug>:/fsanitize=address>)

        # https://learn.microsoft.com/en-us/cpp/sanitizers/error-container-overflow?view=msvc-170
        add_compile_definitions($<$<CONFIG:Debug>:_DISABLE_VECTOR_ANNOTATION>)
        add_compile_definitions($<$<CONFIG:Debug>:_DISABLE_STRING_ANNOTATION>)
		add_compile_definitions($<$<CONFIG:Debug>:_DISABLE_OPTIONAL_ANNOTATION>)
    endif()

    target_compile_options(f15se2_core PRIVATE
        /nologo
        /TP
        /W3
        /wd4100  # unreferenced formal parameter
        /wd4101  # unreferenced local variable
        /wd4189  # local variable initialized but not referenced
        /wd4996  # deprecated / unsafe CRT
        /wd4267  # size_t -> smaller type
        /wd4305  # truncation
        /wd4311  # pointer truncation
        /wd4312  # conversion to pointer of greater size
    )
    # The OPL emulator is third-party.
    if(nuked_opl3_SOURCE_DIR)
        set_source_files_properties(${nuked_opl3_SOURCE_DIR}/opl3.c PROPERTIES COMPILE_OPTIONS "/wd4244")
    endif()
else()
    message(WARNING "Unknown C++ compiler: ${CMAKE_CXX_COMPILER_ID}")
endif()

# copy necessary DLLs into the build directory after build on Windows
if(WIN32)
    # sdl3.dll
    add_custom_command(TARGET f15se2 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:SDL3::SDL3>
        $<TARGET_FILE_DIR:f15se2>
    )
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        # libc++.dll and libunwind.dll
        get_filename_component(COMPILER_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
        add_custom_command(TARGET f15se2 POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${COMPILER_DIR}/libc++.dll"
            "${COMPILER_DIR}/libunwind.dll"
            $<TARGET_FILE_DIR:f15se2>
        )
    endif()
endif()

# HD assets (optional high-res sprite art, GPU backends only) live in assets/ and are
# mirrored next to the binary so the runtime finds them relative to the working dir.
# Driven by the asset files themselves (not the f15se2 target) so editing or adding a
# PNG re-copies it on the next build without a relink or `make clean`. CONFIGURE_DEPENDS
# re-globs at build time, so new files are picked up too; the stamp makes it incremental
# (the copy runs only when an asset actually changed).
file(GLOB_RECURSE ASSET_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/assets/*)
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/assets.stamp
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/assets $<TARGET_FILE_DIR:f15se2>/assets
    COMMAND ${CMAKE_COMMAND} -E touch ${CMAKE_CURRENT_BINARY_DIR}/assets.stamp
    DEPENDS ${ASSET_FILES}
    COMMENT "Mirroring assets to the build dir"
)
add_custom_target(mirror_assets ALL DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/assets.stamp)

#==============================================================================
# Asset tools (tools/f15assets): converts game files to editable files and back
#==============================================================================
if(NOT F15_DOS)
    set(F15ASSETS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/tools/f15assets)
    add_library(f15assets_core STATIC
        ${F15ASSETS_DIR}/checks.cpp
        ${F15ASSETS_DIR}/cli.cpp
        ${F15ASSETS_DIR}/fonts.cpp
        ${F15ASSETS_DIR}/io.cpp
        ${F15ASSETS_DIR}/json.cpp
        ${F15ASSETS_DIR}/model3d.cpp
        ${F15ASSETS_DIR}/pic.cpp
        ${F15ASSETS_DIR}/sounds.cpp
        ${F15ASSETS_DIR}/world.cpp
    )
    target_include_directories(f15assets_core PUBLIC ${F15ASSETS_DIR})
    # The game library has the palette.
    target_link_libraries(f15assets_core PUBLIC f15se2_core)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(f15assets_core PRIVATE -Wall -Wextra)
    endif()

    add_executable(f15assets ${F15ASSETS_DIR}/main.cpp)
    target_link_libraries(f15assets PRIVATE f15assets_core)
    # Next to the game, so it uses the same bundled SDL3.
    get_target_property(F15_RPATH f15se2 INSTALL_RPATH)
    if(F15_RPATH)
        set_target_properties(f15assets PROPERTIES
            BUILD_WITH_INSTALL_RPATH TRUE
            INSTALL_RPATH "${F15_RPATH}")
    endif()
endif()

# The behavior tests and coverage targets are host-only (they run under ctest with
# SDL dummy drivers and std::thread); they aren't cross-built for the DOS target.
if(NOT F15_DOS)

#==============================================================================
# Behavior tests
#==============================================================================
# Two linking models, chosen per test:
#   * LINK_CORE  - the test links the whole f15se2_core library and exercises
#                  real implementations (headless via SDL dummy drivers). This
#                  is the target model: the game compiles once, no inline stubs.
#                  Migrated/new tests use this.
#   * SOURCES    - the legacy isolation model: the test compiles only the few
#                  translation units it exercises and inline-stubs the rest.
#                  Not-yet-migrated tests still use this.
#
#   add_behavior_test(<name> [LINK_CORE] [SOURCES <.c/.cpp ...>] [DEFS <defs...>])
enable_testing()

set(TEST_DIR ${CMAKE_CURRENT_SOURCE_DIR}/tests)

function(add_behavior_test name)
    cmake_parse_arguments(T "LINK_CORE" "" "SOURCES;DEFS" ${ARGN})
    add_executable(${name} ${TEST_DIR}/${name}.cpp ${T_SOURCES})
    target_include_directories(${name} BEFORE PRIVATE
        ${SRC_DIR}/compat64
        ${SRC_DIR}
        ${SRC_DIR}/shared
        ${SRC_DIR}/generated
    )
    # Absolute path to the committed golden-image references (tests/golden.h).
    target_compile_definitions(${name} PRIVATE F15_GOLDEN_DIR="${TEST_DIR}/goldens")
    if(T_LINK_CORE)
        target_link_libraries(${name} PRIVATE f15se2_core Threads::Threads)
    else()
        target_link_libraries(${name} PRIVATE SDL3::SDL3 Threads::Threads)
    endif()
    if(T_DEFS)
        target_compile_definitions(${name} PRIVATE ${T_DEFS})
    endif()
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -ffunction-sections -fdata-sections -Wno-narrowing)
        # Dead-strip unused sections: Apple ld spells it -dead_strip, GNU ld/lld --gc-sections.
        if(APPLE)
            target_link_options(${name} PRIVATE -Wl,-dead_strip)
        else()
            target_link_options(${name} PRIVATE -Wl,--gc-sections)
        endif()
    endif()
    add_test(NAME ${name} COMMAND ${name})
endfunction()

# --- Active: build green and pass under `ctest` ---------------------------------
add_behavior_test(award_behavior_tests SOURCES
    ${SRC_DIR}/enaward.c ${SRC_DIR}/endata.c ${SRC_DIR}/shared/pictures.c ${SRC_DIR}/shared/globals.c)
add_behavior_test(end_input_behavior_tests SOURCES
    ${SRC_DIR}/eninput.c ${SRC_DIR}/endata.c ${SRC_DIR}/shared/globals.c)
add_behavior_test(sys_behavior_tests SOURCES
    ${SRC_DIR}/egsys.c ${SRC_DIR}/egdata.c ${SRC_DIR}/shared/globals.c)
add_behavior_test(sphere_behavior_tests LINK_CORE)
add_behavior_test(load_behavior_tests SOURCES
    ${SRC_DIR}/eg3dload.c ${SRC_DIR}/egmath.c ${SRC_DIR}/egdata.c
    ${SRC_DIR}/egfarbuf.c ${SRC_DIR}/r3dmesh.c ${SRC_DIR}/shared/globals.c)
add_behavior_test(shared_timer_behavior_tests LINK_CORE)
add_behavior_test(shared_runtime_behavior_tests SOURCES
    ${SRC_DIR}/shared/cleanup.c ${SRC_DIR}/shared/text.c)
add_behavior_test(eg3drast_behavior_tests LINK_CORE)
add_behavior_test(tick_behavior_tests SOURCES
    ${SRC_DIR}/egtick.c ${SRC_DIR}/egdata.c ${SRC_DIR}/shared/globals.c)
add_behavior_test(start_parse_behavior_tests SOURCES
    ${SRC_DIR}/st3dload.c ${SRC_DIR}/stdata.c ${SRC_DIR}/shared/globals.c)
add_behavior_test(original_behavior_tests LINK_CORE)
add_behavior_test(utility_behavior_tests LINK_CORE)
add_behavior_test(end_runtime_behavior_tests LINK_CORE)
add_behavior_test(geometry_behavior_tests LINK_CORE)
add_behavior_test(signed_ratio_behavior_tests LINK_CORE SOURCES ${SRC_DIR}/egflight.c)
# Compile the real attitude helper with ARM-like char signedness on desktop CI.
target_compile_options(signed_ratio_behavior_tests PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-funsigned-char>
    $<$<CXX_COMPILER_ID:MSVC>:/J>)
add_behavior_test(file_io_behavior_tests LINK_CORE)
add_behavior_test(asset_loader_behavior_tests LINK_CORE)
add_behavior_test(gameplay_behavior_tests LINK_CORE)
add_behavior_test(combat_behavior_tests LINK_CORE)
add_behavior_test(flight_behavior_tests LINK_CORE)
add_behavior_test(input_behavior_tests LINK_CORE)
add_behavior_test(gfx_render_behavior_tests LINK_CORE)
if(ENABLE_OPENGL1 AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Needs Mesa's llvmpipe through EGL; skipped outside CI when another driver answers.
    add_behavior_test(gl_render_behavior_tests LINK_CORE)
    set_tests_properties(gl_render_behavior_tests PROPERTIES SKIP_RETURN_CODE 77)
endif()
add_behavior_test(view_behavior_tests LINK_CORE)
add_behavior_test(egsys_internal_behavior_tests LINK_CORE)
add_behavior_test(start_runtime_behavior_tests SOURCES
    ${SRC_DIR}/stsprit.c ${SRC_DIR}/stdata.c ${SRC_DIR}/shared/globals.c)
add_behavior_test(shared_overlay_behavior_tests LINK_CORE)
add_behavior_test(shared_misc_behavior_tests)
add_behavior_test(shared_picimpl_behavior_tests SOURCES ${SRC_DIR}/shared/picimpl.c)
add_behavior_test(eg_stubs_behavior_tests LINK_CORE)
add_behavior_test(eg3drast_internal_behavior_tests SOURCES ${SRC_DIR}/egdata.c ${SRC_DIR}/shared/globals.c)
add_behavior_test(render_reference_behavior_tests SOURCES
    ${SRC_DIR}/eg3drast.c ${SRC_DIR}/eg3dmath.c ${SRC_DIR}/egdata.c ${SRC_DIR}/shared/globals.c)
add_behavior_test(start_behavior_tests LINK_CORE)
add_behavior_test(pilot_save_behavior_tests LINK_CORE)
add_behavior_test(mission_generator_behavior_tests LINK_CORE)
add_behavior_test(world_handoff_behavior_tests LINK_CORE)
add_behavior_test(log_behavior_tests LINK_CORE)
add_behavior_test(vgapal_behavior_tests SOURCES ${SRC_DIR}/vgapal.c DEFS main=vgapal_program_main)
add_behavior_test(asset_tools_behavior_tests LINK_CORE)
target_link_libraries(asset_tools_behavior_tests PRIVATE f15assets_core)
# Needs the original game files, from F15SE2_DIR or else the build directory.
add_behavior_test(asset_tools_game_files_tests LINK_CORE DEFS F15_BUILD_DIR="${CMAKE_BINARY_DIR}")
target_link_libraries(asset_tools_game_files_tests PRIVATE f15assets_core)
set_tests_properties(asset_tools_game_files_tests PROPERTIES SKIP_RETURN_CODE 77)


#------------------------------------------------------------------------------
# Coverage/inventory audits (opt-in custom targets; not part of `ctest`).
#------------------------------------------------------------------------------
add_custom_target(function_coverage_audit
    COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure
    COMMAND python3 ${TEST_DIR}/function_coverage_audit.py ${CMAKE_BINARY_DIR}
    COMMENT "Running tests and auditing source function coverage from unit-test object files"
)
add_custom_target(source_line_coverage_audit
    COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure
    COMMAND python3 ${TEST_DIR}/function_coverage_audit.py ${CMAKE_BINARY_DIR}
    COMMAND python3 ${TEST_DIR}/source_line_coverage_audit.py ${CMAKE_BINARY_DIR}
    COMMAND python3 ${TEST_DIR}/cross_layer_function_inventory.py --build-dir ${CMAKE_BINARY_DIR}
    COMMENT "Running tests and auditing source line coverage and cross-layer function inventory"
)

#------------------------------------------------------------------------------
# gcov/gcovr coverage report (requires -DCOVERAGE=ON and gcovr on PATH).
# `cmake --build build --target coverage` runs the tests and writes:
#   build/coverage.xml  - Cobertura XML for Codecov / CI
#   build/coverage.txt  - human-readable per-file summary
# Only src/ is measured; vendored SDL / OPL and the tests themselves
# are excluded so the percentage reflects the F-15 rewrite.
#------------------------------------------------------------------------------
if(COVERAGE)
    find_program(GCOVR_EXECUTABLE gcovr)
    if(GCOVR_EXECUTABLE)
        add_custom_target(coverage
            COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure
            COMMAND ${GCOVR_EXECUTABLE}
                    --root ${CMAKE_CURRENT_SOURCE_DIR}
                    --filter ${SRC_DIR}
                    --exclude ${TEST_DIR}
                    --gcov-ignore-parse-errors=negative_hits.warn
                    --print-summary
                    --xml-pretty --output ${CMAKE_BINARY_DIR}/coverage.xml
                    --txt ${CMAKE_BINARY_DIR}/coverage.txt
                    ${CMAKE_BINARY_DIR}
            WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
            COMMENT "Running tests and generating gcovr coverage report (coverage.xml / coverage.txt)"
            USES_TERMINAL
        )
    else()
        message(WARNING "COVERAGE=ON but gcovr not found; the `coverage` target is unavailable")
    endif()
endif()

endif() # NOT F15_DOS (host-only tests + coverage)

#==============================================================================
# Install / packaging
#==============================================================================
# Lay out a self-contained tree for the release archives (zip / tarball / AppImage
# / .app). The binary, the HD asset overlays, and the SDL3 shared library all land
# next to each other so the game is runnable in place. The RPATH set on the f15se2
# target ($ORIGIN / @executable_path) makes the loader find the bundled SDL3 without
# any system install. The copyrighted original game data is NOT shipped: the user
# still points the binary at it with --game or F15SE2_DIR.
#
# On Linux we follow the FHS layout linuxdeploy expects for AppImage creation
# (bin/, lib/, share/), while Windows/macOS keep everything flat in the root so the
# unzipped folder is directly runnable.
if(WIN32 OR APPLE)
    set(F15_INSTALL_BINDIR ".")
    set(F15_INSTALL_LIBDIR ".")
    set(F15_INSTALL_ASSETDIR ".")
else()
    include(GNUInstallDirs)
    set(F15_INSTALL_BINDIR "${CMAKE_INSTALL_BINDIR}")
    set(F15_INSTALL_LIBDIR "${CMAKE_INSTALL_LIBDIR}")
    set(F15_INSTALL_ASSETDIR "${CMAKE_INSTALL_BINDIR}")
endif()

install(TARGETS f15se2
    RUNTIME DESTINATION "${F15_INSTALL_BINDIR}"
)
if(TARGET f15assets)
    install(TARGETS f15assets
        RUNTIME DESTINATION "${F15_INSTALL_BINDIR}"
    )
endif()

# The HD asset overlays, resolved at runtime relative to the executable
# (SDL_GetBasePath, see hdsprite.c), so they must sit beside the binary.
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/assets"
    DESTINATION "${F15_INSTALL_ASSETDIR}"
)

# Bundle the SDL3 shared library we build/link against. On Windows this is the DLL;
# on Linux/macOS the versioned .so/.dylib together with the SONAME symlink the loader
# resolves (libSDL3.so.0). Using the imported target's artifact keeps us correct
# whether SDL3 was built from source (FetchContent) or found on the system.
if(TARGET SDL3::SDL3-shared)
    set(F15_SDL3_TARGET SDL3::SDL3-shared)
else()
    set(F15_SDL3_TARGET SDL3::SDL3)
endif()

get_target_property(F15_SDL3_TYPE ${F15_SDL3_TARGET} TYPE)
if(F15_SDL3_TYPE STREQUAL "SHARED_LIBRARY")
    if(WIN32)
        # Just the DLL next to the exe.
        install(FILES "$<TARGET_FILE:${F15_SDL3_TARGET}>"
            DESTINATION "${F15_INSTALL_LIBDIR}"
        )
    else()
        # On ELF/Mach-O we need the real versioned library (libSDL3.so.0.x.y) *and*
        # the SONAME symlink (libSDL3.so.0) the binary's NEEDED entry refers to.
        # The right install signature depends on where SDL3 came from:
        #   * built from source via FetchContent -> a normal target  -> install(TARGETS)
        #   * found on the system via find_package -> an IMPORTED target
        #     -> install(IMPORTED_RUNTIME_ARTIFACTS)
        # Both reproduce the versioned file plus its symlinks.
        get_target_property(F15_SDL3_IMPORTED ${F15_SDL3_TARGET} IMPORTED)
        if(F15_SDL3_IMPORTED)
            install(IMPORTED_RUNTIME_ARTIFACTS ${F15_SDL3_TARGET}
                LIBRARY DESTINATION "${F15_INSTALL_LIBDIR}"
                RUNTIME DESTINATION "${F15_INSTALL_LIBDIR}"
            )
        else()
            # An ALIAS (SDL3::SDL3-shared) can't be passed to install(TARGETS); resolve
            # it to the underlying target name first.
            get_target_property(F15_SDL3_ALIASED ${F15_SDL3_TARGET} ALIASED_TARGET)
            if(F15_SDL3_ALIASED)
                set(F15_SDL3_INSTALL_TARGET ${F15_SDL3_ALIASED})
            else()
                set(F15_SDL3_INSTALL_TARGET ${F15_SDL3_TARGET})
            endif()
            install(TARGETS ${F15_SDL3_INSTALL_TARGET}
                LIBRARY DESTINATION "${F15_INSTALL_LIBDIR}"
                RUNTIME DESTINATION "${F15_INSTALL_LIBDIR}"
            )
        endif()
    endif()
endif()

# Pull in compiler-runtime DLLs the executable depends on (e.g. llvm-mingw's
# libc++.dll / libunwind.dll, or the MSVC redistributable) so a fresh Windows box
# can run the unzipped build without installing a toolchain or redist.
if(WIN32)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION "${F15_INSTALL_BINDIR}")
    set(CMAKE_INSTALL_UCRT_LIBRARIES TRUE)
    include(InstallRequiredSystemLibraries)

    # llvm-mingw (the toolchain documented in the README) ships libc++ / libunwind as
    # DLLs next to the compiler; InstallRequiredSystemLibraries doesn't know about
    # them, so grab them explicitly when present.
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        get_filename_component(F15_COMPILER_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
        install(FILES
            "${F15_COMPILER_DIR}/libc++.dll"
            "${F15_COMPILER_DIR}/libunwind.dll"
            DESTINATION "${F15_INSTALL_BINDIR}"
            OPTIONAL
        )
    endif()
endif()
