# Tetris 3D (raylib)

A small, cross-platform (Linux + Windows) 3D-rendered Tetris clone built with [raylib](https://www.raylib.com/) and CMake.

The gameplay is a classic 10×20 grid; the "3D" is in the presentation — a perspective camera, a 3D tray, colored block cubes, and a ghost-piece landing preview.

## Features

- Classic 10×20 Tetris with the seven tetrominoes
- Title screen and pause/game-over states
- Rotation with simple wall kicks
- **7-bag randomizer** (fair piece distribution)
- Gravity that speeds up as levels rise, soft/hard drop, lock & line-clear with row shifting
- Standard scoring (100 / 300 / 500 / 800 × level) and level progression
- **Hold piece** (`C`/`Shift`, one hold per piece) with a dimmed "spent" state
- Persistent high-score table (top 5) in the user config directory, shown on
  the title screen and the game-over screen
- 3D playfield: tray, colored cubes, ghost piece, next-piece preview
- Particle bursts, camera shake, and a screen flash on line clears
- Procedurally synthesized sound effects and a full ~20 s Korobeiniki music
  arrangement (lead, bass, drums) — no audio asset files, everything is
  generated at startup (`M` toggles music)
- Horizontal auto-shift (DAS/ARR) for responsive movement
- Pause and game-over/restart
- Unit tests for the platform-independent game logic

## Controls

| Action          | Keys                          |
|-----------------|-------------------------------|
| Move left/right | `←` `→` or `A` `D`            |
| Rotate CW       | `↑`, `W`, or `X`              |
| Rotate CCW      | `Z`                           |
| Soft drop       | `↓` or `S`                    |
| Hard drop       | `Space`                       |
| Hold piece      | `C` or `Shift`                |
| Pause           | `P`                           |
| Toggle music    | `M`                           |
| Restart (after game over) | `R`               |
| Quit            | `Esc`                         |

## Requirements

- CMake ≥ 3.20
- A C11 compiler (gcc / clang on Linux; MSVC or MinGW on Windows)
- **git** (raylib is fetched from source on first configure)
- Internet access on first configure
- Linux only: X11 + OpenGL development headers. On Debian/Ubuntu:
  ```sh
  sudo apt-get install libx11-dev libxinerama-dev libxcursor-dev libxrandr-dev \
      libxi-dev libxext-dev libxfixes-dev libgl1-mesa-dev
  ```

## Build

```sh
cmake -S . -B build
cmake --build build
```

The game executable is `build/tetris` on Linux, and `build/tetris.exe` (or `build/Release/tetris.exe`) on Windows depending on the generator.

## Run

```sh
./build/tetris
```

## Tests

The game logic is platform-independent and covered by unit tests:

```sh
./build/test_logic      # or: ctest --test-dir build --output-on-failure
```

## Project layout

```
src/
  main.c        # entry point, game loop, input, 2D HUD
  game.h/.c     # board, collision, line-clear, scoring, gravity (pure logic)
  tetromino.h/.c# piece shapes, rotation states, 7-bag randomizer
  render3d.h/.c # 3D scene: tray, cubes, ghost, camera
tests/
  test_logic.c  # unit tests for the logic modules
```

Game logic is kept separate from rendering so it can be unit-tested without a display, and the renderer could be swapped later.

## Notes

- raylib is pulled in via CMake `FetchContent` (pinned to 6.2 by commit SHA), so the same project builds on Linux and Windows without prebuilt binaries.
- On a headless Linux machine you can run it under a virtual display for testing: `xvfb-run -a ./build/tetris`.
