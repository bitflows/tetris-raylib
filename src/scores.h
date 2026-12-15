#ifndef TETRIS_SCORES_H
#define TETRIS_SCORES_H

#include <stdbool.h>

// Persistent high-score table (top 5), stored as plain text in the user's
// config directory: <cfg>/tetris3d/scores.txt. All functions are safe no-ops
// if the file cannot be read/written.

#define SCORE_SLOTS 5

// Where a recorded score landed. Only first place is a "new best"; the other
// top-5 slots report TOP5 so the UI can tell them apart (roadmap item 1).
typedef enum {
    SCORES_PLACEMENT_NONE = 0,   // did not make the top 5
    SCORES_PLACEMENT_TOP5,       // made the top 5, but not first place
    SCORES_PLACEMENT_BEST        // first place: strictly better than all before
} ScoresPlacement;

void scores_load(void);                    // load the table from disk
int scores_best(void);                     // best score (0 if none recorded)
ScoresPlacement scores_record(int score);  // insert + persist; where it landed
bool scores_last_save_ok(void);            // whether scores_record()'s write reached disk
const int *scores_table(void);             // SCORE_SLOTS entries, descending, 0 = empty

// Override the storage path (tests inject a temp file this way). Pass NULL to
// revert to the default user-config location.
void scores_set_path(const char *path);

#endif // TETRIS_SCORES_H
