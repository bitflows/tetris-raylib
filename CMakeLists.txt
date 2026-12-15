cmake_minimum_required(VERSION 3.20)
project(tetris_raylib C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Default single-config generators (Makefiles/Ninja) to Release so a plain
# `cmake -S . -B build` is not an unoptimized -O0 build. Multi-config generators
# (Visual Studio/Xcode) pick their own configuration and are left alone.
if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# Treat warnings as errors for our own targets (CI turns this on as a
# warning-regression guard). Off by default so other toolchains stay flexible.
option(TETRIS_WERROR "Treat warnings as errors for project targets" OFF)

# ---------------------------------------------------------------------------
# raylib, fetched from source so the same CMake project builds on Linux and
# Windows without prebuilt binaries.
# ---------------------------------------------------------------------------
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_GAMES    OFF CACHE BOOL "" FORCE)

include(FetchContent)
FetchContent_Declare(
    raylib
    GIT_REPOSITORY https://github.com/raysan5/raylib.git
    # Pinned to the exact commit the "6.2" tag points at (tags are mutable;
    # a force-moved tag would silently change build content -- SECURITY.md S2).
    # 6.x is raylib's supported line post security audit (SECURITY.md S1).
    GIT_TAG        02566453880e06bec97f5b8160fa6fe1e98397ca
    GIT_SHALLOW    TRUE
    # raylib declares cmake_minimum_required(VERSION 3.5); CMake >= 3.31
    # warns about declared minimums below 3.10. Patch the fetched source so
    # dependency configuration stays warning-free (runs in raylib-src/).
    PATCH_COMMAND ${CMAKE_COMMAND} -P
        "${CMAKE_CURRENT_LIST_DIR}/cmake/patch_raylib_cmake_min.cmake"
)
FetchContent_MakeAvailable(raylib)

# raylib's bundled third-party code (miniaudio.h, jar_mod.h) and some of its
# older sources trigger benign warnings on newer GCC/Clang: ignored
# read/fread/fgets return values, and a jar_mod title-copy overflow note.
# Silence exactly those classes on the dependency only -- our own targets
# keep full warnings, and CI still builds them with -Werror (TETRIS_WERROR).
if (CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(raylib PRIVATE -Wno-unused-result -Wno-stringop-overflow)
endif()

# ---------------------------------------------------------------------------
# Game executable
# ---------------------------------------------------------------------------
add_executable(tetris
    src/main.c
    src/tetromino.c
    src/game.c
    src/render3d.c
    src/audio.c
    src/scores.c
    src/flow.c
)
target_link_libraries(tetris PRIVATE raylib)
target_include_directories(tetris PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

# ---------------------------------------------------------------------------
# Unit tests for the platform-independent game logic (no raylib required).
# ---------------------------------------------------------------------------
add_executable(test_logic
    tests/test_logic.c
    src/tetromino.c
    src/game.c
)
target_include_directories(test_logic PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

# ---------------------------------------------------------------------------
# Unit tests for the scores module (injects a temp path; links raylib for its
# file IO but needs no window/display).
# ---------------------------------------------------------------------------
add_executable(test_scores
    tests/test_scores.c
    src/scores.c
)
target_link_libraries(test_scores PRIVATE raylib)
target_include_directories(test_scores PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

# ---------------------------------------------------------------------------
# Unit tests for the audio module (headless-safe lifecycle; links raylib but
# needs no window/display -- no audio device just takes the degraded path).
# ---------------------------------------------------------------------------
add_executable(test_audio
    tests/test_audio.c
    src/audio.c
)
target_link_libraries(test_audio PRIVATE raylib)
target_include_directories(test_audio PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

# ---------------------------------------------------------------------------
# Unit tests for the app-flow module (pure logic from main.c: DAS/ARR timing,
# menu/play/game-over flow, pause and music rules). No raylib needed.
# ---------------------------------------------------------------------------
add_executable(test_flow
    tests/test_flow.c
    src/flow.c
)
target_include_directories(test_flow PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

# Warnings for our own code (raylib is fetched with its own settings).
if (MSVC)
    target_compile_options(tetris PRIVATE /W4)
    target_compile_options(test_logic PRIVATE /W4)
    target_compile_options(test_scores PRIVATE /W4)
    target_compile_options(test_audio PRIVATE /W4)
    target_compile_options(test_flow PRIVATE /W4)
else()
    target_compile_options(tetris PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(test_logic PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(test_scores PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(test_audio PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(test_flow PRIVATE -Wall -Wextra -Wpedantic)
endif()

if (TETRIS_WERROR)
    if (MSVC)
        target_compile_options(tetris PRIVATE /WX)
        target_compile_options(test_logic PRIVATE /WX)
        target_compile_options(test_scores PRIVATE /WX)
        target_compile_options(test_audio PRIVATE /WX)
        target_compile_options(test_flow PRIVATE /WX)
    else()
        target_compile_options(tetris PRIVATE -Werror)
        target_compile_options(test_logic PRIVATE -Werror)
        target_compile_options(test_scores PRIVATE -Werror)
        target_compile_options(test_audio PRIVATE -Werror)
        target_compile_options(test_flow PRIVATE -Werror)
    endif()
endif()

# ---------------------------------------------------------------------------
# Security hardening for our targets (SECURITY.md S3). PIE is the default on
# modern distros/toolchains; these add stack protection + FORTIFY, and full
# RELRO where the linker supports it. -D_FORTIFY_SOURCE=2 is warning-free at
# -O0 (verified), so the Debug/sanitizer builds keep it too.
# ---------------------------------------------------------------------------
set(TETRIS_TARGETS tetris test_logic test_scores test_audio test_flow)
foreach(tgt IN LISTS TETRIS_TARGETS)
    if (CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${tgt} PRIVATE -D_FORTIFY_SOURCE=2 -fstack-protector-strong)
        if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
            target_link_options(${tgt} PRIVATE -Wl,-z,relro -Wl,-z,now)
        endif()
    elseif (MSVC)
        target_compile_options(${tgt} PRIVATE /guard:cf)
        target_link_options(${tgt} PRIVATE /guard:cf)
    endif()
endforeach()

# Our code deliberately uses the classic CRT API (getenv/fopen for read-only
# config access); MSVC's C4996 "may be unsafe" deprecation warnings are noise
# here and fail the /WX builds. Scoped to our targets -- raylib builds clean.
if (MSVC)
    foreach(tgt IN LISTS TETRIS_TARGETS)
        target_compile_definitions(${tgt} PRIVATE _CRT_SECURE_NO_WARNINGS)
    endforeach()
endif()

enable_testing()
add_test(NAME logic COMMAND test_logic)
add_test(NAME scores COMMAND test_scores)
add_test(NAME audio COMMAND test_audio)
add_test(NAME flow COMMAND test_flow)

# Nicer folder grouping in IDEs (Visual Studio, Xcode, etc.)
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES
    src/main.c
    src/tetromino.c
    src/game.c
    src/render3d.c
    src/audio.c
    src/scores.c
    src/flow.c
    tests/test_logic.c
    tests/test_scores.c
    tests/test_audio.c
    tests/test_flow.c
)
