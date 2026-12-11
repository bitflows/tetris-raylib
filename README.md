# Tetris 3D (raylib)

A small 3D-rendered Tetris clone for Linux and Windows, built with [raylib](https://www.raylib.com/) and CMake.

The gameplay is a classic 10x20 grid; the "3D" is in the presentation (3D blocks, camera, lighting, and effects).

## Requirements

- CMake >= 3.20
- A C11 compiler (gcc / clang / MSVC)
- Internet access on first configure (raylib is fetched from source via CMake FetchContent)
- On Linux: X11 + OpenGL development headers (raylib links against them)

## Build

```sh
cmake -S . -B build
cmake --build build
```

The executable is `build/tetris` (Linux) / `build/Debug/tetris.exe` or `build/tetris.exe` (Windows, depending on generator).

## Run

```sh
./build/tetris
```

## Project layout

```
src/
  main.c   # entry point + game loop (scaffold)
```

Game logic will be split into separate modules (board, pieces, input, render) as the project grows, keeping the core logic independent of rendering.