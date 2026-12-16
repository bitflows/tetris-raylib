#include "config.h"
#include "raylib.h"
#include <stdlib.h>   // getenv
#include <string.h>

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

void config_copy_str(char *dst, size_t dstsz, const char *src) {
    if (dstsz == 0) return;
    size_t len = 0;
    dst[0] = '\0';
    append_str(dst, dstsz, &len, src);
}

void config_resolve_path(char *out, size_t outsz, const char *override,
                         const char *rel_path) {
    if (outsz == 0) return;
    out[0] = '\0';
    size_t len = 0;
    if (override && override[0]) {   // test injection
        append_str(out, outsz, &len, override);
        return;
    }
    // Config file base directory, created per platform. Forward slashes work
    // on Windows too.
    const char *base = NULL;
#if defined(_WIN32)
    base = getenv("APPDATA");
#else
    char cfg[512];   // declared here: unused on Windows (MSVC C4101)
    base = getenv("XDG_CONFIG_HOME");
    if (!base || !*base) {
        const char *home = getenv("HOME");
        if (home && *home) {
            size_t clen = 0;
            append_str(cfg, sizeof(cfg), &clen, home);
            append_str(cfg, sizeof(cfg), &clen, "/.config");
            base = cfg;
        }
    }
#endif
    if (!base || !*base) base = ".";
    append_str(out, outsz, &len, base);
    append_str(out, outsz, &len, "/");
    append_str(out, outsz, &len, rel_path);
}

void config_make_parent_dirs(const char *file_path) {
    char p[1024];
    size_t n = strlen(file_path);
    if (n >= sizeof(p)) n = sizeof(p) - 1;
    memcpy(p, file_path, n);
    p[n] = '\0';
    char *slash = strrchr(p, '/');
    if (!slash) return;   // no directory component: nothing to create
    *slash = '\0';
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