#ifndef TETRIS_SETTINGS_H
#define TETRIS_SETTINGS_H

#include <stdbool.h>

// Persistent user settings, stored as plain key=value text in the user's
// config directory: <cfg>/tetris3d/settings.txt. All functions are safe no-ops
// if the file cannot be read/written (defaults apply).
//
// State lives in a Settings context passed into every function (same pattern
// as Scores): callers own the state, tests can run independent instances.

#define SETTINGS_DEFAULT_VOLUME 0.7f   // master volume when nothing is saved

typedef struct {
    bool music_on;              // music preference (M key); default: on
    float volume;               // master volume 0..1; default: 0.7
    int win_w, win_h;           // last window size (0 = not saved)
    int win_x, win_y;           // last window position (0,0 = not saved)
    char override_path[1024];   // non-empty -> use instead of config dir
    bool last_save_ok;          // result of the most recent save attempt
} Settings;

// Load from disk. A missing or unparseable file leaves the defaults
// (music on, volume 0.7); only keys the module understands are applied, and
// the volume is clamped to [0, 1]. Window geometry keys keep their defaults
// (0) when missing or out of range.
void settings_load(Settings *s);

// Persist the current values; returns whether the write reached disk and
// records the result in last_save_ok.
bool settings_save(Settings *s);

bool settings_last_save_ok(const Settings *s);

// Override the storage path (tests inject a temp file this way). Pass NULL to
// revert to the default user-config location.
void settings_set_path(Settings *s, const char *path);

#endif // TETRIS_SETTINGS_H