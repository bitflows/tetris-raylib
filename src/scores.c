#include "scores.h"
#include "raylib.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#if !defined(_WIN32)
#include <sys/stat.h>   // chmod: owner-only scores file (SECURITY.md S4b)
#endif

static int table[SCORE_SLOTS] = { 0 };
static char override_path[1024] = { 0 };   // non-empty -> use instead of config dir
static bool last_save_ok = true;           // result of the most recent save attempt

// Append src to dst (which holds dstsz bytes), truncating if needed; dst is
// always NUL-terminated. Using memcpy instead of "%s" formatting keeps
// -Wformat-truncation quiet about unbounded getenv() results.
static void append_str(char *dst, size_t dstsz, size_t *len, const char *src) {
    size_t room = dstsz - *len - 1;
    size_t n = strlen(src);
    if (n > room) n = room;
    memcpy(dst + *len, src, n);
    *len += n;
    dst[*len] = '\0';
}

void scores_set_path(const char *path) {
    override_path[0] = '\0';
    if (path) {
        size_t len = 0;
        append_str(override_path, sizeof(override_path), &len, path);
    }
}

// Config file path, created per platform. Forward slashes work on Windows too.
static const char *scores_path(void) {
    if (override_path[0]) return override_path;   // test injection
    static char path[1024];
    static char cfg[512];
    const char *base = NULL;
#if defined(_WIN32)
    base = getenv("APPDATA");
#else
    base = getenv("XDG_CONFIG_HOME");
    if (!base || !*base) {
        const char *home = getenv("HOME");
        if (home && *home) {
            size_t len = 0;
            cfg[0] = '\0';
            append_str(cfg, sizeof(cfg), &len, home);
            append_str(cfg, sizeof(cfg), &len, "/.config");
            base = cfg;
        }
    }
#endif
    if (!base || !*base) base = ".";
    size_t len = 0;
    path[0] = '\0';
    append_str(path, sizeof(path), &len, base);
    append_str(path, sizeof(path), &len, "/tetris3d/scores.txt");
    return path;
}

// Create `dir` and every missing parent directory. raylib's MakeDirectory
// happens to recurse (verified in 5.5 and 6.2; its doc says "including full
// path requested"), but persistence should not depend on that internal
// detail: walk the path and create each component in order, so every call
// below only ever needs its own parent to exist.
static void make_dirs(const char *dir) {
    char p[1024];
    size_t len = 0;
    append_str(p, sizeof(p), &len, dir);
    for (size_t i = 1; p[i] != '\0'; i++) {
        if (p[i] == '/' || p[i] == '\\') {
            char sep = p[i];
            p[i] = '\0';
            MakeDirectory(p);
            p[i] = sep;
        }
    }
    MakeDirectory(p);
}

static void ensure_dir(void) {
    char p[1024];
    const char *sp = scores_path();
    size_t n = strlen(sp);
    if (n >= sizeof(p)) n = sizeof(p) - 1;
    memcpy(p, sp, n);
    p[n] = '\0';
    char *slash = strrchr(p, '/');
    if (slash) {
        *slash = '\0';
        make_dirs(p);
    }
}

static bool scores_save(void) {
    char buf[128];
    int n = 0;
    for (int i = 0; i < SCORE_SLOTS && n < (int)sizeof(buf) - 16; i++) {
        if (table[i] > 0)
            n += snprintf(buf + n, (size_t)sizeof(buf) - (size_t)n, "%d\n", table[i]);
    }
    ensure_dir();
    bool ok = SaveFileData(scores_path(), buf, n);
#if !defined(_WIN32)
    // Owner-only permissions: the file holds only integers, but other local
    // users/processes need no read access (SECURITY.md S4b, belt-and-braces).
    if (ok) chmod(scores_path(), 0600);
#endif
    return ok;
}

void scores_load(void) {
    memset(table, 0, sizeof(table));
    const char *path = scores_path();
    if (!FileExists(path)) return;   // first run: no warning spam
    // Size pre-check: LoadFileData reads the whole file before the parse
    // clamp, so a hostile multi-GB scores.txt would spike memory (S4a).
    // GetFileLength returns 0 for missing/oversized files; an empty file
    // parses to the same all-zero table anyway.
    int size = GetFileLength(path);
    if (size <= 0 || size > 1024 * 1024) return;
    unsigned char *data = LoadFileData(path, &size);
    if (!data) return;
    char buf[256];
    if (size > (int)sizeof(buf) - 1) size = (int)sizeof(buf) - 1;
    memcpy(buf, data, (size_t)size);
    buf[size] = '\0';
    UnloadFileData(data);

    int slot = 0;
    const char *p = buf;
    while (slot < SCORE_SLOTS) {
        char *end = NULL;
        long v = strtol(p, &end, 10);
        if (end == p) break;             // no more numbers in the file
        if (v > 0) {
            if (v > INT_MAX) v = INT_MAX;   // clamp before narrowing to int
            table[slot++] = (int)v;
        }
        p = end;
    }
    // Sort descending so scores_best()/scores_record() stay correct even if
    // the file was hand-edited out of order.
    for (int i = 1; i < SCORE_SLOTS; i++) {
        int v = table[i];
        int j = i - 1;
        while (j >= 0 && table[j] < v) {
            table[j + 1] = table[j];
            j--;
        }
        table[j + 1] = v;
    }
}

int scores_best(void) {
    return table[0];
}

const int *scores_table(void) {
    return table;
}

ScoresPlacement scores_record(int score) {
    if (score <= 0) return SCORES_PLACEMENT_NONE;
    int i = 0;
    while (i < SCORE_SLOTS && table[i] >= score) i++;
    if (i >= SCORE_SLOTS) return SCORES_PLACEMENT_NONE;  // does not make the top 5
    for (int j = SCORE_SLOTS - 1; j > i; j--) table[j] = table[j - 1];
    table[i] = score;
    // Placement and persistence are tracked separately: the caller shows the
    // placement label ("NEW BEST!" only for first place, "TOP 5!" otherwise)
    // and can flag when the write failed so the player knows the score will
    // not survive a restart (review #4). A tie with the best score is not a
    // new best: it lands after the existing entry.
    last_save_ok = scores_save();
    return (i == 0) ? SCORES_PLACEMENT_BEST : SCORES_PLACEMENT_TOP5;
}

bool scores_last_save_ok(void) {
    return last_save_ok;
}
