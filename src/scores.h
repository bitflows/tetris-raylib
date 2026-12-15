#ifndef TETRIS_SCORES_H
#define TETRIS_SCORES_H

#include <stdbool.h>

// Persistent high-score table (top 5), stored as plain text in the user's
// config directory: <cfg>/tetris3d/scores.txt. All functions are safe no-ops
// if the file cannot be read/written.
//
// State lives in a Scores context passed into every function (roadmap item
// 9) instead of file-level globals: callers own the state, tests can run
// independent tables, and nothing is hidden behind module-static variables.

#define SCORE_SLOTS 5

// Where a recorded score landed. Only first place is a "new best"; the other
// top-5 slots report TOP5 so the UI can tell them apart (roadmap item 1).
typedef enum {
    SCORES_PLACEMENT_NONE = 0,   // did not make the top 5
    SCORES_PLACEMENT_TOP5,       // made the top 5, but not first place
    SCORES_PLACEMENT_BEST        // first place: strictly better than all before
} ScoresPlacement;

typedef struct {
    int table[SCORE_SLOTS];          // descending; 0 = empty slot
    char override_path[1024];        // non-empty -> use instead of config dir
    bool last_save_ok;               // result of the most recent save attempt
} Scores;

void scores_load(Scores *s);                   // load the table from disk
int scores_best(const Scores *s);              // best score (0 if none recorded)
ScoresPlacement scores_record(Scores *s, int score); // insert + persist; where it landed
bool scores_last_save_ok(const Scores *s);     // whether scores_record()'s write reached disk
const int *scores_table(const Scores *s);      // SCORE_SLOTS entries, descending, 0 = empty

// Override the storage path (tests inject a temp file this way). Pass NULL to
// revert to the default user-config location.
void scores_set_path(Scores *s, const char *path);

#endif // TETRIS_SCORES_H