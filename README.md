# Tetris 3D (raylib)

A small, cross-platform (Linux + Windows) 3D-rendered Tetris clone built with [raylib](https://www.raylib.com/) and CMake.

The gameplay is a classic 10×20 grid; the "3D" is in the presentation — a perspective camera, a 3D tray, colored block cubes, and a ghost-piece landing preview.

## Features

- Classic 10×20 visible grid with two hidden buffer rows above it (pieces
  spawn above the field and, guideline-style, drop one row immediately so
  they are visible right away; block-out / lock-out game over)
- Title screen and pause/game-over states
- Rotation with full SRS wall kicks, including the separate I-piece kick table
- 0.5 s lock delay on the ground with a capped number of move/rotate resets
- **7-bag randomizer** (fair piece distribution)
- Gravity that speeds up as levels rise, soft/hard drop, lock & line-clear with row shifting
- Standard scoring (100 / 300 / 500 / 800 × level) and level progression
- **Hold piece** (`C`/`Shift`, one hold per piece) with a dimmed "spent" state
- Persistent high-score table (top 5) in the user config directory, shown on
  the title screen; the game-over screen reports NEW BEST! for first place
  and TOP 5! for other placements (and flags an unwritable config dir)
- 3D playfield: tray, colored cubes, ghost piece, next-piece preview
- Resizable window (min 640×360): the scene renders at the window's full
  framebuffer resolution with the correct camera aspect, and the HUD scales
  on HiDPI displays so it keeps its designed size
- Particle bursts, camera shake, and a screen flash on line clears
- Procedurally synthesized sound effects and a full ~20 s Korobeiniki music
  arrangement (lead, bass, drums) — no audio asset files, everything is
  generated at startup (`M` toggles music)
- Procedurally generated window icon (a T tetromino) — the build ships with
  no asset files at all
- Settings persistence: the music preference, master volume and window
  geometry are stored in the user config directory and survive restarts
- Horizontal auto-shift (DAS/ARR) for responsive movement
- Pause and game-over/restart
- Unit tests for the game logic, scores, settings, audio synthesis and flow
  rules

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
| Fullscreen      | `F11` or `Alt+Enter`          |
| Volume up/down  | `=` / `-` (or keypad `+`/`-`) |
| Save screenshot | `F2` (PNG in the config dir)  |
| Restart (after game over) | `R`               |
| Quit            | `Esc`                         |

Gamepad (first connected controller):

| Action          | Input                           |
|-----------------|---------------------------------|
| Move            | Left stick or d-pad left/right  |
| Soft drop       | Stick down or d-pad down        |
| Rotate CW       | South face button (A / ✕)       |
| Rotate CCW      | West face button (X / □)        |
| Hard drop       | North face button (Y / △)       |
| Hold            | East face button (B / ◯)        |
| Pause / start / restart | Start                       |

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

The game logic is platform-independent and covered by unit tests; scores,
audio synthesis and the flow/pause/music rules have their own headless
suites. Run them all with:

```sh
ctest --test-dir build --output-on-failure
```

CI additionally enforces two presentation-level gates:

- **Coverage**: a `--coverage` build runs the suites plus a scripted game
  session; `tools/check_coverage.py` fails the build if any module drops
  below its line-coverage minimum.
- **Screenshot regression**: a deterministic in-game scenario (`TETRIS_SHOT`)
  renders under Xvfb and the frame is compared against a checked-in
  reference with `TETRIS_DIFF` — including a resized-window frame at
  960×540 (`TETRIS_WINDOW` overrides the initial window size). Regenerate
  the references after an intentional rendering change with:
  ```sh
  TETRIS_SHOT=tests/reference/screenshot.png xvfb-run -a ./build/tetris
  TETRIS_WINDOW=960x540 TETRIS_SHOT=tests/reference/screenshot_resized.png \
    xvfb-run -a ./build/tetris
  ```

## Project layout

```
src/
  main.c        # entry point, game loop, input mapping, 2D HUD,
                # scripted screenshot + image-diff/inspect modes, event trace
  game.h/.c     # board, collision, line-clear, scoring, gravity, lock
                # delay, SRS rotation, drop-input policy (pure logic)
  tetromino.h/.c# piece shapes, rotation states, SRS kick tables,
                # 7-bag randomizer
  render3d.h/.c # 3D scene: tray, cubes, ghost, particles, camera shake
  audio.h/.c    # procedural SFX + the full Korobeiniki arrangement
  scores.h/.c   # persistent high-score table (top 5)
  settings.h/.c # persistent user settings (music preference)
  config.h/.c   # shared config-dir/file plumbing for scores + settings
  flow.h/.c     # menu/play/game-over flow, pause & music rules,
                # DAS/ARR timing (pure logic)
tests/
  test_logic.c  # unit tests for the logic modules (incl. fuzz invariants)
  test_scores.c # unit tests for the scores table (injected temp path)
  test_settings.c # unit tests for the settings store (injected temp path)
  test_audio.c  # audio lifecycle + direct song-synthesis verification
  test_flow.c   # unit tests for the flow rules and DAS/ARR timing
  reference/    # reference frame for the screenshot regression test
tools/
  check_coverage.py  # CI gate: per-module coverage minimums
  ci_wait_window.sh  # CI helper: wait until the game window is focusable
docs/           # code review and security review documents
cmake/          # CMake helpers (dependency patch, shared target flags)
```

Game logic is kept separate from rendering so it can be unit-tested without
a display, and the renderer could be swapped later. Module state lives in
context structs owned by the caller (no hidden file-level globals).

## Notes

- raylib is pulled in via CMake `FetchContent` (pinned to 6.2 by commit SHA), so the same project builds on Linux and Windows without prebuilt binaries.
- On a headless Linux machine you can run it under a virtual display for testing: `xvfb-run -a ./build/tetris`.
