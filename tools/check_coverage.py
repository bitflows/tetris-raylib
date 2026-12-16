#!/usr/bin/env python3
"""Enforce per-module line-coverage minimums from an lcov .info file.

Usage: tools/check_coverage.py coverage.info

The same source file is compiled into several binaries (the game and each
test executable), so lcov emits one record per object file; records are
aggregated per basename (a line hit by any binary counts as covered).

Minimums are deliberately set a little below the measured CI values so the
gate catches quiet regressions without flaking on environment differences
(smoke-run timing, GL driver, audio device presence). Raise them as coverage
grows. See README "Coverage" for how to reproduce the measurement locally.
"""
import os
import sys

# Basename -> minimum line-coverage percentage.
MINIMUMS = {
    "game.c": 95,        # pure logic: fully covered by test_logic
    "tetromino.c": 95,   # pure data/rotation: fully covered by test_logic
    "flow.c": 95,        # pure flow logic: fully covered by test_flow
    "scores.c": 80,      # test_scores + game-over smoke paths
    "settings.c": 80,    # test_settings + music-toggle smoke path
    "config.c": 80,      # shared plumbing: exercised via scores/settings tests
    "audio.c": 35,       # degraded path on CI (no audio device); synthesis
                         # verified via audio_song_stats in test_audio
    "main.c": 60,        # covered by the xvfb smoke run (input/HUD/flow)
    "render3d.c": 90,    # covered by the scripted screenshot scenario
                         # (full render passes) + smoke run
}


def parse(info_path):
    """Aggregate (hit, found) line counts per source basename."""
    totals = {}
    cur = None
    lf = lh = 0
    with open(info_path, encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.strip()
            if line.startswith("SF:"):
                cur = line[3:]
                lf = lh = 0
            elif line.startswith("LF:"):
                lf = int(line[3:])
            elif line.startswith("LH:"):
                lh = int(line[3:])
            elif line.startswith("end_of_record"):
                if cur is not None:
                    base = os.path.basename(cur)
                    hit, found = totals.get(base, (0, 0))
                    totals[base] = (hit + lh, found + lf)
                cur = None
    return totals


def main():
    if len(sys.argv) != 2:
        print(f"usage: {sys.argv[0]} <coverage.info>", file=sys.stderr)
        return 2
    totals = parse(sys.argv[1])
    failed = False
    total_hit = total_found = 0
    print(f"{'module':14s} {'lines':>7s} {'min':>5s}  status")
    for name in sorted(MINIMUMS):
        minimum = MINIMUMS[name]
        if name not in totals:
            print(f"{name:14s} {'--':>7s} {minimum:4d}%  FAIL: no coverage data")
            failed = True
            continue
        hit, found = totals[name]
        total_hit += hit
        total_found += found
        pct = 100.0 * hit / found if found else 0.0
        ok = pct >= minimum
        print(f"{name:14s} {pct:6.1f}% {minimum:4d}%  {'ok' if ok else 'BELOW MINIMUM'}")
        if not ok:
            failed = True
    if total_found:
        print(f"{'TOTAL':14s} {100.0 * total_hit / total_found:6.1f}%")
    if failed:
        print("coverage check FAILED")
        return 1
    print("coverage check passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())