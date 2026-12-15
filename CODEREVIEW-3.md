# Code Review #3 — tetris-raylib

**Reviewed:** commit `038fa46` (tree clean). Scope: the two commits since review #2
(`2704be0` dependency-warning silencing + CMake patch, `038fa46` full music arrangement),
plus a re-verification pass over the whole tree.

## Verdict: clean — no bugs found this round.

## New code scrutiny

### Music arrangement (`src/audio.c`, commit `038fa46`)

Checked the math line by line; all consistent:

- SONG sums to exactly **64 beats = 16 bars**, matching `BASS_CHORDS[16]` and the drum
  loop (`bars = total_beats/4 = 16`). Song length is derived from the melody data, so
  nothing can desync.
- Harmonies correct: bass root/fifth pairs are E3/B2, A3/E3, F3/C3, C3/G2; melody matches
  the documented phrases (raised 7th G#4=68 in section A', F5 phrase in section B).
- `soft_clip` bounds output strictly below 1.0 → `×32767` always fits in `short`.
- All drum/bass writes bounds-guarded (`start + j < n`); late-song hat offsets in range.
- **Measured startup cost: 3–5 ms** for the full synthesis (bench harness against the
  built raylib, headless Null audio backend).

### CMake dependency patch (commit `2704be0`)

- `PATCH_COMMAND` verified on a **fresh fetch**: raylib's `CMakeLists.txt` comes out as
  `cmake_minimum_required(VERSION 3.10)`; configure and build are warning-free.
- Script is idempotent and guarded (no-op if minimum already ≥ 3.10 or line missing);
  regex tolerates `FATAL_ERROR` suffixes via `[^)]*`.
- Policy-window comment verified accurate via `cmake --help-policy`: CMP0066 (3.7),
  CMP0067 (3.8), CMP0068/0069 (3.9), CMP0070/0071 (3.10) — exactly the six policies
  that flip between declared minimums of 3.5 and 3.10.
- `-Wno-unused-result -Wno-stringop-overflow` scoped to the `raylib` target only;
  project targets keep full warnings; CI still builds with `-Werror`.

## Re-verification of prior state

- Fresh configure + build: zero project warnings; `ctest` **2/2 passed** (logic + scores).
- Sanitized fuzz (ASan+UBSan): **5,401 locks over 401 games, 0 violations**.
- xvfb smoke runs: alive with glow on and with `NOGLOW=1`; only log noise is headless
  ALSA probing (expected; miniaudio falls back to the Null backend).

## Verified non-issues (chased down, no action needed)

- **Scores on fresh systems**: `ensure_dir` was suspected of failing where `~/.config`
  does not exist yet, if raylib's `MakeDirectory` were non-recursive. Checked raylib
  source: it **is recursive** (creates each path segment). Works everywhere.
- Mesh-cache lifecycle across restarts (`render3d_reset_fx` sets `locked_serial = -1`
  → forces rebuild) and the empty-board case: correct.

## Nitpicks (cosmetic, none blocking)

1. **Missing EOF newlines** keep accruing: `cmake/patch_raylib_cmake_min.cmake`,
   `CMakeLists.txt`, `src/scores.h`, `src/audio.c`, `src/render3d.c`. One cleanup commit
   (or an `.editorconfig` rule) would stop the pattern.
2. `src/audio.c:199` comment says "the WAV loops seamlessly" — strictly the seam is
   *masked* by the 30 ms fades; the bass phase is not phase-aligned at the loop point.
   Fine as-is; the comment could say "masked".
3. `src/audio.c:248` comment claims unseeded `rand()` is "stable across runs" — true on
   glibc, libc-dependent elsewhere. Harmless (noise texture only).
4. **CI coverage suggestion**: the sanitizer job runs only the two test binaries; an
   `xvfb-run` smoke of the game itself under ASan would also cover `render3d`/`audio`.
5. **Windows-only risk to watch**: MSVC `/W4 + /WX` compiles raylib headers into project
   translation units — unverifiable locally. If the Windows CI job ever fails on a
   raylib-header warning, apply the same scoping trick or `/external:I`.
6. Micro: `getenv("NOGLOW")` is re-checked every frame (hoist to a static bool);
   `flash` and camera shake decay while paused (purely cosmetic).
