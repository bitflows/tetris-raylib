#ifndef TETRIS_CONFIG_H
#define TETRIS_CONFIG_H

#include <stddef.h>

// Config-file storage plumbing shared by the persistence modules (scores,
// settings): the platform-specific user config directory, parent-directory
// creation, and truncating string copies. Pure helpers, no state of their own.

// Resolve the storage path for `rel_path` (e.g. "tetris3d/scores.txt") under
// the user config directory (%APPDATA on Windows, $XDG_CONFIG_HOME or
// ~/.config elsewhere, "." as a last resort). When `override` is non-empty it
// is used verbatim instead (test injection). Truncates into out (outsz bytes)
// and always NUL-terminates.
void config_resolve_path(char *out, size_t outsz, const char *override,
                         const char *rel_path);

// Copy src into dst (dstsz bytes), truncating if needed; always NUL-terminated.
void config_copy_str(char *dst, size_t dstsz, const char *src);

// Create `file_path`'s parent directories, walking each missing component in
// order so every MakeDirectory() call only ever needs its own parent to exist
// (persistence must not depend on MakeDirectory()'s recursion behavior).
void config_make_parent_dirs(const char *file_path);

#endif // TETRIS_CONFIG_H