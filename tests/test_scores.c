// Unit tests for the scores module. Uses an injected temp path (scores_set_path)
// so it never touches the real user-config directory. Links raylib for its file
// IO but needs no window/display.
#include "scores.h"
#include <stdio.h>
#if defined(_WIN32)
#include <direct.h>
#else
#include <unistd.h>
#endif

static int g_run = 0;
static int g_failed = 0;

#define CHECK(cond) \
    do { \
        g_run++; \
        if (!(cond)) { \
            g_failed++; \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

// Remove one directory level (raylib has no RemoveDirectory).
static void rmdir_one(const char *path) {
#if defined(_WIN32)
    _rmdir(path);
#else
    rmdir(path);
#endif
}

int main(void) {
    printf("Running scores tests...\n");
    // The scores state lives in a context (roadmap item 9): the test owns it,
    // so no module-global state is shared or leaked between runs.
    Scores scores = { 0 };
    const char *path = "tetris3d_scores_test.tmp";   // relative: works on Linux + Windows
    scores_set_path(&scores, path);
    remove(path);                                    // start clean

    scores_load(&scores);
    CHECK(scores_best(&scores) == 0);                       // no file -> best 0

    // Fill the table (descending), checking insertion order and placement:
    // first place is BEST, every other top-5 slot is TOP5 (roadmap item 1).
    CHECK(scores_record(&scores, 500) == SCORES_PLACEMENT_BEST);    // empty table -> 1st
    CHECK(scores_record(&scores, 400) == SCORES_PLACEMENT_TOP5);    // 2nd
    CHECK(scores_record(&scores, 300) == SCORES_PLACEMENT_TOP5);    // 3rd
    CHECK(scores_record(&scores, 200) == SCORES_PLACEMENT_TOP5);    // 4th
    CHECK(scores_record(&scores, 100) == SCORES_PLACEMENT_TOP5);    // 5th
    CHECK(scores_best(&scores) == 500);

    // Persisted and descending after a reload.
    scores_load(&scores);
    CHECK(scores_best(&scores) == 500);
    const int *t = scores_table(&scores);
    CHECK(t[0] == 500 && t[1] == 400 && t[2] == 300 && t[3] == 200 && t[4] == 100);

    // With a full table, a low score is rejected and a high one inserts at top.
    CHECK(scores_record(&scores, 50) == SCORES_PLACEMENT_NONE);     // below the top 5
    CHECK(scores_record(&scores, 900) == SCORES_PLACEMENT_BEST);    // new 1st place
    scores_load(&scores);
    CHECK(scores_best(&scores) == 900);
    CHECK(scores_table(&scores)[1] == 500);                 // 500 pushed to second

    // A tie with the best score is not a new best: it lands below the existing
    // entry, so the UI must not claim NEW BEST! for it.
    CHECK(scores_record(&scores, 900) == SCORES_PLACEMENT_TOP5);
    scores_load(&scores);
    CHECK(scores_best(&scores) == 900);
    CHECK(scores_table(&scores)[1] == 900);                 // the tie sits second

    // A hand-edited, unsorted file is sorted on load.
    FILE *f = fopen(path, "w");
    if (f) { fprintf(f, "150\n900\n300\n"); fclose(f); }
    scores_load(&scores);
    const int *t2 = scores_table(&scores);
    CHECK(t2[0] == 900 && t2[1] == 300 && t2[2] == 150);

    // A failed write is reported separately from placement: the score makes
    // the table but does not survive a restart when the config dir is
    // unwritable. A regular file blocks the directory portably (a file
    // cannot become a dir on Linux or Windows).
    FILE *bf = fopen("tetris3d_blocker.tmp", "w");
    if (bf) { fputs("x", bf); fclose(bf); }
    scores_set_path(&scores, "tetris3d_blocker.tmp/scores.txt");
    scores_load(&scores);
    CHECK(scores_best(&scores) == 0);
    CHECK(scores_record(&scores, 500) != SCORES_PLACEMENT_NONE); // placement ...
    CHECK(scores_last_save_ok(&scores) == false);              // ... but the write failed
    scores_set_path(&scores, path);                              // back to the writable path
    CHECK(scores_record(&scores, 400) != SCORES_PLACEMENT_NONE);
    CHECK(scores_last_save_ok(&scores) == true);               // and the write succeeds
    remove("tetris3d_blocker.tmp");

    // Regression: missing parent directories are created, so scores persist
    // even when the whole config tree does not exist yet (fresh
    // XDG_CONFIG_HOME / ~/.config). Exercises config_make_parent_dirs()
    // through the injected-path seam with a deep nonexistent tree.
    const char *deep = "tetris3d_deep_test.tmp/does/not/exist/scores.txt";
    remove(deep);                        // clean slate (file may linger)
    scores_set_path(&scores, deep);
    scores_load(&scores);
    CHECK(scores_best(&scores) == 0);
    CHECK(scores_record(&scores, 777) != SCORES_PLACEMENT_NONE);
    scores_load(&scores);
    CHECK(scores_best(&scores) == 777);

    // Clean up: file first, then directories deepest-first.
    remove(deep);
    rmdir_one("tetris3d_deep_test.tmp/does/not/exist");
    rmdir_one("tetris3d_deep_test.tmp/does/not");
    rmdir_one("tetris3d_deep_test.tmp/does");
    rmdir_one("tetris3d_deep_test.tmp");

    remove(path);
    printf("scores tests run: %d, failed: %d\n", g_run, g_failed);
    return g_failed ? 1 : 0;
}
