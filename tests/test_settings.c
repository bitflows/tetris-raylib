// Unit tests for the settings module. Uses an injected temp path
// (settings_set_path) so it never touches the real user-config directory.
// Links raylib for its file IO but needs no window/display.
#include "settings.h"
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
    printf("Running settings tests...\n");
    // The settings state lives in a context: the test owns it, so no
    // module-global state is shared or leaked between runs.
    Settings settings = { 0 };
    const char *path = "tetris3d_settings_test.tmp";   // relative: works on Linux + Windows
    settings_set_path(&settings, path);
    remove(path);                                    // start clean

    settings_load(&settings);
    CHECK(settings.music_on == true);                // no file -> default (music on)

    // Round-trip: save the default, reload, still on.
    CHECK(settings_save(&settings) == true);
    CHECK(settings_last_save_ok(&settings) == true);
    settings_load(&settings);
    CHECK(settings.music_on == true);

    // Off persists across a reload.
    settings.music_on = false;
    CHECK(settings_save(&settings) == true);
    settings_load(&settings);
    CHECK(settings.music_on == false);

    // A corrupt file falls back to the defaults without crashing.
    FILE *f = fopen(path, "w");
    if (f) { fputs("garbage\nno equals here\n???\n", f); fclose(f); }
    settings_load(&settings);
    CHECK(settings.music_on == true);

    // Explicit values parse: music=0 off, anything nonzero on.
    f = fopen(path, "w");
    if (f) { fputs("music=0\n", f); fclose(f); }
    settings_load(&settings);
    CHECK(settings.music_on == false);
    f = fopen(path, "w");
    if (f) { fputs("music=1\n", f); fclose(f); }
    settings_load(&settings);
    CHECK(settings.music_on == true);

    // Unknown keys are ignored (forward compatibility).
    f = fopen(path, "w");
    if (f) { fputs("volume=0.5\nmusic=0\nfuture=xyz\n", f); fclose(f); }
    settings_load(&settings);
    CHECK(settings.music_on == false);

    // Volume: defaults to 0.7 with no file, round-trips through save/load,
    // and out-of-range hand-edited values are clamped to [0, 1].
    remove(path);
    settings_load(&settings);
    CHECK(settings.volume > 0.69f && settings.volume < 0.71f);
    settings.volume = 0.5f;
    CHECK(settings_save(&settings) == true);
    settings_load(&settings);
    CHECK(settings.volume > 0.49f && settings.volume < 0.51f);
    f = fopen(path, "w");
    if (f) { fputs("volume=5\nmusic=1\n", f); fclose(f); }
    settings_load(&settings);
    CHECK(settings.volume == 1.0f);           // clamped high
    f = fopen(path, "w");
    if (f) { fputs("volume=-2\n", f); fclose(f); }
    settings_load(&settings);
    CHECK(settings.volume == 0.0f);           // clamped low

    // Window geometry: round-trips through save/load; malformed or
    // out-of-range values are ignored (fields stay 0 = "not saved").
    settings.win_w = 1280; settings.win_h = 720;
    settings.win_x = 100;  settings.win_y = 50;
    CHECK(settings_save(&settings) == true);
    settings_load(&settings);
    CHECK(settings.win_w == 1280 && settings.win_h == 720);
    CHECK(settings.win_x == 100 && settings.win_y == 50);
    f = fopen(path, "w");
    if (f) { fputs("window=abc\nmusic=1\n", f); fclose(f); }
    settings_load(&settings);
    CHECK(settings.win_w == 0 && settings.win_h == 0);
    f = fopen(path, "w");
    if (f) { fputs("window=99999x100+0+0\n", f); fclose(f); }
    settings_load(&settings);
    CHECK(settings.win_w == 0);               // out-of-range size ignored

    // A failed write is reported separately: the preference is kept in
    // memory but does not survive a restart when the config dir is
    // unwritable. A regular file blocks the directory portably (a file
    // cannot become a dir on Linux or Windows).
    FILE *bf = fopen("tetris3d_blocker.tmp", "w");
    if (bf) { fputs("x", bf); fclose(bf); }
    settings_set_path(&settings, "tetris3d_blocker.tmp/settings.txt");
    settings.music_on = true;
    CHECK(settings_save(&settings) == false);
    CHECK(settings_last_save_ok(&settings) == false);
    settings_set_path(&settings, path);              // back to the writable path
    CHECK(settings_save(&settings) == true);
    CHECK(settings_last_save_ok(&settings) == true);
    remove("tetris3d_blocker.tmp");

    // Regression: missing parent directories are created, so settings persist
    // even when the whole config tree does not exist yet (fresh
    // XDG_CONFIG_HOME / ~/.config). Deep nonexistent tree through the
    // injected-path seam.
    const char *deep = "tetris3d_deep_test.tmp/does/not/exist/settings.txt";
    settings_set_path(&settings, deep);
    settings.music_on = false;
    CHECK(settings_save(&settings) == true);
    settings_load(&settings);
    CHECK(settings.music_on == false);

    // Clean up: file first, then directories deepest-first.
    remove(deep);
    rmdir_one("tetris3d_deep_test.tmp/does/not/exist");
    rmdir_one("tetris3d_deep_test.tmp/does/not");
    rmdir_one("tetris3d_deep_test.tmp/does");
    rmdir_one("tetris3d_deep_test.tmp");

    remove(path);
    printf("settings tests run: %d, failed: %d\n", g_run, g_failed);
    return g_failed ? 1 : 0;
}