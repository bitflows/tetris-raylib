# Code Review — tetris-raylib

**Reviewed:** commit `4c29f78` (working tree clean), all of `src/` (1,649 lines incl. tests), `CMakeLists.txt`, CI workflow.
**Method:** full read of every file; logic built with `-Wall -Wextra -Wpedantic` (clean, 87/87 tests pass); ASan/UBSan probes against edge cases; raylib-side files compiled with warnings enabled.

## Overall

A genuinely well-built small project. Highlights:

- **Clean module separation** — `game.c`/`tetromino.c` are raylib-free, so logic is unit-testable without a display.
- **Correct rotation math** — box-center rotations match SRS states for all seven pieces, including the I-piece in its 4×4 box (spawn row 1 → CW gives column 2, exactly SRS). Kicks are simplified but documented as such.
- **Nice patterns** — the `lock_serial` event channel between logic and presentation is clean; procedural audio with no asset files; the comment in `audio.c` about the WAV buffer outliving the music stream shows real care.
- **Good CI** — two OSes, xvfb smoke run, logic tests on both.

---

## Bugs (verified, not theoretical)

### 1. Out-of-bounds read in `apply_score` — `src/game.c:52`

UBSan confirms it: filling the board and locking a piece clears 20 rows, and
`line_scores[cleared]` reads index 20 of a 5-element array. In normal play one
piece completes ≤4 rows, but `game_clear_lines` is public and the guard is one
character away:

```c
static const int line_scores[5] = { 0, 100, 300, 500, 800 };
int idx = cleared < 4 ? cleared : 4;
g->score += line_scores[idx] * g->level;
```

### 2. Duplicate rows in `last_clear_rows` on multi-line clears — `src/game.c:37`

Verified with a probe: a double clear at rows 18/19 records `[19, 19]`, not
`[19, 18]` — a triple would record `[19, 19, 19]`. Cause: each clear shifts rows
down and re-checks the same index, so the second recorded row is in post-shift
coordinates. Consequence: all particle bursts for a Tetris collapse onto the
bottom row instead of spreading across the four cleared rows.

Fix: record `y - cleared` (the counter equals the number of shifts performed so
far), or restructure into two passes (collect full rows, then compact once —
also removes the O(rows²) memcpys). Add a multi-clear test either way.

### 3. Music plays while paused — `src/main.c:99`

`KEY_M` is handled before the `if (g->paused) return;`. While paused,
`audio_music_stop()` has set `music_playing = false`; pressing M twice toggles
`music_on` back to true and calls `ResumeMusicStream()` — music audibly plays
behind the PAUSED overlay. Move the M handling after the paused check, or make
`audio_toggle_music` respect pause state.

### 4. Compiler warnings (visible with `-Wall -Wextra`)

- `src/render3d.c:149` — unused parameter `g` in `draw_piece_solid`.
- `src/scores.c:27` — `snprintf` format-truncation warning (long `$HOME` +
  512-byte buffer; harmless since snprintf truncates safely, but GCC flags it).

Root cause of these surviving: **`CMakeLists.txt` enables no warning flags at
all.** Adding `target_compile_options(... -Wall -Wextra)` (with MSVC `/W4` on
Windows) would have caught them.

---

## Minor issues / polish

- **Double camera shake on hard drop** — `main.c:116` calls
  `render3d_shake(0.12f)`, then the lock event in the same frame adds another
  `0.10f`. Either drop one or let the event own it.
- **Seed = `time(NULL)`** (`main.c:76`) — restart within the same second replays
  the identical piece sequence. Mixing in `GetTime()` fractional bits or a
  counter would fix it.
- **`M` ignored on the title screen** — music plays there but `handle_input`
  returns after the Enter/Space check, so the one screen where you'd most want
  to mute is the one that ignores it.
- **Scores file assumed sorted** — `scores_load` doesn't sort, and
  `scores_record`/`scores_best` assume descending order. A hand-edited file
  breaks both silently. A sort after load is three lines.
- **Left+right held simultaneously** — both `HorizontalShift` structs run
  independently, so the piece moves at 2× speed and jitters. Common fix: the
  most recent direction wins.
- **Unchecked `malloc`** in `audio.c` (`pcm_alloc`, `wav_encode`, the float
  buffers) — a failure yields a NULL-data wave rather than a graceful degrade.
- **Bloom shader hardcodes `vec2(1280.0, 720.0)`** (`main.c:24`) — duplicates
  `SCREEN_W/H`; if the resolution ever changes, glow sampling breaks silently.
  Consider string-concatenating the constants into the shader source.
- **Cells above the board are silently lost on lock** — `lock_piece` guards
  `by >= 0` and discards above-board cells. An up-kick near a high stack can
  lock a piece whose top cells evaporate instead of topping out. A buffer row
  (or game-over on above-board lock) is the standard treatment.

---

## Test gaps

The existing tests are decent but would have caught bug #2 if one more case
existed. Missing:

- **Multi-line clear** (double/triple/tetris row bookkeeping) — would catch #2 directly.
- Rotation kicks (especially the floor kick `{0,1}` and wall cases).
- Gravity timing via `game_update` + `dt`.
- Soft-drop scoring and lock-on-floor.
- Game-over transition through `take_next_piece` (the existing test checks
  position validity directly, not the transition).

---

## Suggested fix order

1. Clamp `line_scores` index (game.c:52) and fix `last_clear_rows` recording
   (game.c:37) + add a multi-clear test.
2. Move the `KEY_M` handling past the paused check.
3. Add `-Wall -Wextra` to CMake and clear the two warnings.
4. The polish items above, as taste allows.

Nothing here is structural — the architecture is sound and the fixes are small
and local.
