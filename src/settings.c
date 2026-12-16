#include "settings.h"
#include "config.h"
#include "raylib.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if !defined(_WIN32)
#include <sys/stat.h>   // chmod: owner-only settings file (docs/SECURITY.md S4b)
#endif

static const char *settings_path(const Settings *s) {
    static char path[1024];
    config_resolve_path(path, sizeof(path), s->override_path, "tetris3d/settings.txt");
    return path;
}

void settings_set_path(Settings *s, const char *path) {
    config_copy_str(s->override_path, sizeof(s->override_path), path ? path : "");
}

bool settings_save(Settings *s) {
    char buf[96];
    int n = snprintf(buf, sizeof(buf), "music=%d\nvolume=%.2f\n",
                     s->music_on ? 1 : 0, (double)s->volume);
    if (n <= 0 || n >= (int)sizeof(buf)) return false;
    // Window geometry is saved only when a real size was captured (0 means
    // "not saved", e.g. in test/shot runs that never opened the window).
    if (s->win_w > 0 && s->win_h > 0) {
        int m = snprintf(buf + n, sizeof(buf) - (size_t)n, "window=%dx%d+%d+%d\n",
                         s->win_w, s->win_h, s->win_x, s->win_y);
        if (m > 0) n += m;
    }
    const char *p = settings_path(s);
    config_make_parent_dirs(p);
    bool ok = SaveFileData(p, buf, n);
#if !defined(_WIN32)
    // Owner-only permissions (docs/SECURITY.md S4b, belt-and-braces): other
    // local users/processes need no read access to a music preference.
    if (ok) chmod(p, 0600);
#endif
    s->last_save_ok = ok;
    return ok;
}

void settings_load(Settings *s) {
    s->music_on = true;                    // default: music on (first-run behaviour)
    s->volume = SETTINGS_DEFAULT_VOLUME;   // default: 0.7
    s->win_w = s->win_h = s->win_x = s->win_y = 0;   // default: geometry not saved
    const char *p = settings_path(s);
    if (!FileExists(p)) return;   // first run: no warning spam
    // Size pre-check: LoadFileData reads the whole file before the parse
    // clamp, so a hostile multi-GB settings.txt would spike memory
    // (docs/SECURITY.md S4a, same rationale as scores_load).
    int size = GetFileLength(p);
    if (size <= 0 || size > 4096) return;
    unsigned char *data = LoadFileData(p, &size);
    if (!data) return;
    char buf[256];
    if (size > (int)sizeof(buf) - 1) size = (int)sizeof(buf) - 1;
    memcpy(buf, data, (size_t)size);
    buf[size] = '\0';
    UnloadFileData(data);

    // key=value lines; only "music" is understood, anything else is ignored
    // (forward compatibility with future settings keys).
    char *line = buf;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        char *eq = strchr(line, '=');
        if (eq) {
            *eq = '\0';
            if (strcmp(line, "music") == 0) {
                s->music_on = (strtol(eq + 1, NULL, 10) != 0);
            } else if (strcmp(line, "volume") == 0) {
                float v = strtof(eq + 1, NULL);
                if (v < 0.0f) v = 0.0f;
                if (v > 1.0f) v = 1.0f;   // clamp hand-edited/out-of-range values
                s->volume = v;
            } else if (strcmp(line, "window") == 0) {
                int w = 0, h = 0, x = 0, y = 0;
                if (sscanf(eq + 1, "%d x %d + %d + %d", &w, &h, &x, &y) == 4 &&
                    w > 0 && w <= 8192 && h > 0 && h <= 8192) {
                    s->win_w = w;
                    s->win_h = h;
                    s->win_x = x;
                    s->win_y = y;
                }
            }
        }
        line = nl ? nl + 1 : NULL;
    }
}

bool settings_last_save_ok(const Settings *s) {
    return s->last_save_ok;
}