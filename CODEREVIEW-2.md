# Code Review #2 — tetris-raylib (deep pass)

**Reviewed:** commit `fe1fe17` (post-review-1 state, tree clean).
**Method:** full re-read of every file; claims about raylib internals verified against the
fetched raylib 5.5 source in `build/_deps/raylib-src` (NULL-stream handling, depth func,
window defaults). Review #1 (`CODEREVIEW.md`) is fully resolved — verified by tests,
sanitizer probes, and warning-free builds.

---

## A. Correctness — new findings

### A1. Crash on the degraded-music path (3 call sites) — `src/audio.c`

Review #1 added malloc guards so failed audio synthesis degrades gracefully instead of
crashing, but the guards only cover `audio_init`. Verified in raylib 5.5 (`src/raudio.c`):
`PauseMusicStream`, `ResumeMusicStream`, `PlayMusicStream`, `SetMusicVolume`, and
`UnloadMusicStream` all dereference `stream.buffer` **without checking `stream != NULL`**,
and a failed `LoadMusicStreamFromMemory` returns `Music = {0}` (NULL stream).

In the degraded state (`music_on=true`, `music_playing=false`, `music.stream=NULL`):

- `audio_toggle_music()` (M key, menu or play) → `PauseMusicStream({0})` → NULL deref
- `audio_music_resume()` (start game, unpause) → `ResumeMusicStream({0})` → NULL deref
- `audio_shutdown()` (quit) → `UnloadMusicStream({0})` → NULL deref

`audio_music_stop()` and `audio_update()` are safe (gated by `music_playing`).

**Fix:** add a `music_ok` flag (set from `music.frameCount > 0` in `audio_init`, or check
`music.stream != NULL` at each call site) and gate toggle/resume/shutdown.

### A2. Window resize breaks the presentation — `src/main.c`

GLFW windows are resizable by default (raylib sets no `GLFW_RESIZABLE` hint — verified),
and the game has no resize handling at all. The render target is fixed at 1280×720 and the
bloom quad is drawn at native size at (0,0): after a resize the scene sits in the top-left
corner, and HUD anchors (`SCREEN_W - 40`, `SCREEN_W/2` centering) no longer match the
window.

**Fix (one line pair):** `SetWindowMinSize(SCREEN_W, SCREEN_H); SetWindowMaxSize(SCREEN_W, SCREEN_H);`
after `InitWindow`, or handle resize properly if a resizable window is desired.

### A3. No `dt` clamp — `src/main.c:251`

After alt-tab or a lag spike `GetFrameTime()` can return seconds. In one frame: all
particles expire/teleport, DAS timers jump straight to ARR, and gravity advances only one
row while discarding the surplus (`drop_timer = 0.0f` instead of subtracting the interval).

**Fix:** `if (dt > 0.1f) dt = 0.1f;` right after `GetFrameTime()`.
Optional exactness: gravity as a capped `while (drop_timer >= drop_interval) { drop_timer -= drop_interval; ... }`.

### A4. Soft drop is edge-triggered only — `src/main.c:139`

Holding `↓`/`S` gives one row per press; most players expect held-key repeat (~30–50 ms).
Use `IsKeyDown` plus a small repeat timer. UX polish, not a bug.

### A5. Trivial

- `scores.c:93` — `strtol` result cast to `int` wraps for values > `INT_MAX`; clamp if desired.
- `tests/test_logic.c` — missing trailing newline at EOF.

### Verified non-issues (checked against raylib source — no action needed)

- **Z-fighting**: grid lines (z=-0.55) are exactly coplanar with the tray back panel's
  front face, and cube wires are coplanar with cube faces. raylib uses `GL_LEQUAL` and
  draws wires/grid after the solids, so equal depths resolve deterministically. No flicker.
- **Music loop seam**: melody and bass both land exactly on 16 beats — seamless.
- **7-bag**: xorshift32 never stalls at 0 from a nonzero seed; the zero-seed guard is correct.
- **Cleanup order**: GL resources unloaded before `CloseWindow` — correct.

---

## B. Optimizations

### B1. Highest-value: README users get an unoptimized build — `CMakeLists.txt`

No default `CMAKE_BUILD_TYPE` is set, and the README's build command is plain
`cmake -S . -B build` → `-O0`. CI passes Release explicitly, so only real users are hit.

```cmake
if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
```

### B2. Bloom is the dominant GPU cost: ~46M texture fetches/frame — `src/main.c` shader

49 loop taps + 1 source tap per pixel × 921,600 px ≈ 2.8 G fetches/sec at 60 fps. Options:

- **Cheapest:** drop `range` 3→2 (25 taps): 2× cheaper, slightly tighter glow. One-character change.
- **Standard:** blur at quarter res (320×180) with the same kernel: ~2.8M fetches, **~16×
  cheaper**, then composite additively. Two extra render textures + multi-pass restructure;
  the glow also looks better (softer/wider) at lower cost.

### B3. Locked-board geometry rebuilt every frame — `src/render3d.c`

Up to 200 blocks × (36 solid + 24 wire verts) ≈ 12k vertices queued per frame through
raylib's immediate-mode path, for geometry that changes only on lock/clear.

- Cache a raylib `Mesh` of locked cubes, rebuild only when `lock_serial` changes, draw with `DrawMesh`.
- Cheap middle ground: skip `DrawCubeWires` for fully enclosed blocks (hidden-line removal).

Caveat: any modern GPU handles the current cost fine; this is a clean win if you're already
touching the renderer, not an emergency.

### B4. Dedupe the drop-distance loops

`draw_ghost` (render3d.c:164) and `game_hard_drop` (game.c:219) run the identical
"scan down until invalid" loop. Expose `int game_drop_distance(const Game *g)` from
game.c and use it in both.

Optional bundle: collision checks scan box² (≤16) cells; a precomputed list of the 4 filled
cells per (type, rotation) cuts that to 4. Micro — only worth doing alongside B4.

### Not worth doing

Star twinkle (140 `sinf`/frame), particle pool iteration (320 slots),
`drop_interval_for_level` (called only on level change), audio synthesis (one-time, ~ms).

---

## C. Test / CI gaps

- **Invariant fuzz test** (high value, cheap): random inputs for thousands of pieces under
  a fixed seed; assert each lock keeps invariants — filled-cell count consistent,
  `last_clear_rows` distinct when `last_cleared > 0`, score monotonic, board in bounds, no crash.
- Gravity behavior under large `dt` (pins whatever A3 decides).
- `scores` tests with an injected path (needs a small seam, e.g. optional path argument).
- CI: consider `-Werror` on project targets (warning-regression guard) and an optional
  ASan/UBSan build job.

---

## Priority

| # | Item | Effort | Value |
|---|------|--------|-------|
| 1 | A1 music NULL-stream crashes | ~10 lines | prevents exit/startup crashes |
| 2 | B1 default Release build type | 3 lines | biggest real-user perf win |
| 3 | A2 lock window size | 2 lines | fixes resize breakage |
| 4 | A3 clamp dt | 1 line | robustness |
| 5 | B2 quarter-res bloom | ~40 lines | 16× cheaper glow |
| 6 | A4 soft-drop repeat, B4 drop-distance API, fuzz test | small | polish/quality |
