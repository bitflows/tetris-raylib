# Security Review — tetris-raylib

**Reviewed:** commit `038fa46` (tree clean). Focus: attack surface, input handling,
supply chain, build hardening, CI posture. Method: threat-model pass over all inputs,
hostile-input fuzz of the scores parser under ASan/UBSan, checks against raylib's
upstream security policy/advisories, raylib source inspection for bundled dependency
versions.

## Threat model

Offline single-player game. No network, no threads, no dynamic code loading, no text
input beyond keys. Actual attack surface:

| Input | Trust level | Handler |
|---|---|---|
| `scores.txt` (user-editable file) | semi-hostile (other local processes can craft it) | `scores.c` parser |
| Env vars (`HOME`, `XDG_CONFIG_HOME`, `APPDATA`, `NOGLOW`) | local user-controlled | path building, one `getenv` NULL-check |
| Audio data | self-synthesized WAV only | miniaudio via raylib |
| Font | raylib built-in default | stb_truetype (no external font loaded) |
| Build-time inputs | GitHub repo + tag | FetchContent, CI |

Everything else (board, pieces, shader source) is fixed-size internal data.

## Findings

### S1 — Pinned raylib 5.5 predates raylib's security audit; 6.x is the supported line
*(most significant finding)*

- raylib's `SECURITY.md` states supported versions are **6.0.x ✅, < 5.5 ❌** — the
  pinned 5.5 sits on the unsupported edge of the current policy.
- raylib 6.2 release notes: *"Multiple security concerns reported by ROS (Radically
  Open Security): raylib went through a professional security audit... most of the
  reported security concerns have been addressed"* — the audit fixes landed in the 6.x
  line, after 5.5.
- No CVEs/advisories are published for raylib itself (checked
  github.com/raysan5/raylib/security/advisories), so this is exposure-by-age, not a
  known exploitable bug.
- **Exposure assessment for this game: mostly low.** Audit-type concerns center on
  parsers for untrusted media files (images, models, audio from disk); this game loads
  none of those — its only file read is the numbers-only `scores.txt`, and its only
  audio is self-synthesized. The used raylib surface (windowing, file IO, music
  streaming, text with the built-in font) is narrow.
- **Recommendation**: plan an upgrade to raylib 6.x. The 6.0/6.2 API churn (File API
  return values, Image/Texture alignment) is real but bounded given the small surface
  used here. At minimum, track 6.x.

### S2 — Dependency pinned by mutable tag, not commit hash *(supply chain)*

`GIT_TAG 5.5` in `CMakeLists.txt` — git tags can be force-moved; FetchContent does a
shallow clone with no checksum verification. If the raylib repo ever moves the tag,
the build silently changes content.

**Fix**: pin the full commit SHA the tag points at
(`git ls-remote --tags https://github.com/raysan5/raylib.git refs/tags/5.5`), keeping
the tag name in a comment. Note: fetching an arbitrary old SHA may forgo the depth-1
speedup; integrity wins. Same logic applies to `actions/checkout@v4` in CI (mutable
major tag — acceptable norm; SHA-pin if strict).

### S3 — No compiler hardening flags

CMake sets warnings but no hardening. Cheap additions for project targets (GCC/Clang):

```cmake
target_compile_options(tetris PRIVATE -D_FORTIFY_SOURCE=2 -fstack-protector-strong)
target_link_options(tetris PRIVATE -Wl,-z,relro -Wl,-z,now)
```

PIE is the default on modern distros/toolchains; verify with `checksec` if desired.
MSVC equivalents: `/guard:cf` (and optionally `/Qspectre`).

### S4 — `scores.txt` handling: verified robust; two minor notes

Fuzzed the real parser with hostile inputs under ASan/UBSan — all handled:

- empty / garbage / mixed-junk / negative / zero values → skipped cleanly
- `99999999999999999999` → clamped to `INT_MAX`
- 1 MB of numbers → parsed fine, no runaway

Minor notes:

1. `LoadFileData` reads the **entire** file before the 255-byte clamp, so a multi-GB
   `scores.txt` spikes memory. Self-inflicted DoS only, but a size pre-check would be
   tidy.
2. `SaveFileData` follows symlinks and writes with default umask. The file lives in
   the per-user config dir and contains only integers, so risk is minimal; owner-only
   permissions would be belt-and-braces.

### S5 — RNG is not a CSPRNG *(note, not a bug)*

`game_seed()` is `time(NULL) ^ ms`; drum noise uses unseeded `rand()`. Fine — piece
order and noise carry no secrets. Just don't reuse these for anything
security-relevant later.

### S6 — Score accumulation can signed-overflow *(trivial)*

`line_scores[idx] * g->level` and `g->score +=` are `int`. A marathon session (~26k
tetrises at level 100) reaches `INT_MAX`; signed overflow is UB. One-line fix: make
`score` `int64_t` (or clamp). Display formatting already handles it.

### S7 — CI/CD posture: sound

No secrets in the workflow; fork PRs build with the default read-only token; the xvfb
smoke run executes PR code in CI (standard for build pipelines). The sanitizer job
covers both test binaries — adding an xvfb run of the game itself under ASan would
extend coverage to `render3d`/`audio` (also suggested in CODEREVIEW-3.md).

## Verified strengths

- **Memory safety evidence is strong**: ASan+UBSan clean across 404 tests and a
  5,401-lock fuzz run; all fixed-size buffers; `snprintf` everywhere; NUL-terminated
  path building with truncation guards; malloc guards in every audio synthesis path.
- No unbounded copies, no `strcpy`/`sprintf`, no `eval`/`exec`, no dynamic loading,
  no sockets.
- Mesh index arithmetic bounded well under `unsigned short` range (200 cells × 24 =
  4,800 < 65,536).

## Priority

| # | Item | Effort |
|---|------|--------|
| 1 | S2: SHA-pin the raylib tag | trivial |
| 2 | S3: hardening flags on project targets | small |
| 3 | S6: `int64` score (or clamp) | one line |
| 4 | S1: upgrade raylib to 6.x (+ SHA-pin) | bounded migration; biggest security payoff |
| 5 | S4a: file-size pre-check on scores load | optional |
| 6 | S7: game binary under ASan in CI | optional |
