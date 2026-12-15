#ifndef TETRIS_SCORES_H
#define TETRIS_SCORES_H

#include <stdbool.h>

// Persistent high-score table (top 5), stored as plain text in the user's
// config directory: <cfg>/tetris3d/scores.txt. All functions are safe no-ops
// if the file cannot be read/written.

#define SCORE_SLOTS 5

void scores_load(void);          // load the table from disk
int scores_best(void);           // best score (0 if none recorded)
bool scores_record(int score);   // insert + persist; true if it made the top 5
bool scores_last_save_ok(void);  // whether scores_record()'s write reached disk
const int *scores_table(void);   // SCORE_SLOTS entries, descending, 0 = empty

// Override the storage path (tests inject a temp file this way). Pass NULL to
// revert to the default user-config location.
void scores_set_path(const char *path);

#endif // TETRIS_SCORES_H
