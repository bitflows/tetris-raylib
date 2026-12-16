#ifndef TETRIS_GAME_H
#define TETRIS_GAME_H

#include <stdbool.h>
#include "tetromino.h"

#define BOARD_WIDTH  10
#define BOARD_HEIGHT 20                    // visible rows
#define HIDDEN_ROWS  2                     // buffer rows above the visible field
#define BOARD_ROWS (BOARD_HEIGHT + HIDDEN_ROWS)   // total grid height

// Pieces spawn inside the hidden rows (above the visible field) and, per the
// guideline spawn rule, drop one row immediately when possible so they are
// visible right away; a piece that locks entirely above the visible field is
// a lock out (game over), and a blocked spawn position ends the game too
// (roadmap item 4). Row indices below are absolute: 0..HIDDEN_ROWS-1 hidden,
// HIDDEN_ROWS..BOARD_ROWS-1 visible.

// Lock delay (roadmap item 2): a piece that cannot fall does not lock
// immediately -- it gets LOCK_DELAY seconds on the ground to slide or rotate
// first. Each successful move/rotate resets that timer, but only up to
// MAX_LOCK_RESETS times per piece (guideline-style); reaching a new lowest
// row restores the budget. Hard drop always locks instantly.
#define LOCK_DELAY       0.5f
#define MAX_LOCK_RESETS  15

typedef struct {
    // Grid, hidden rows first. 0 = empty, otherwise the tetromino type + 1
    // (used for coloring). Rows HIDDEN_ROWS..BOARD_ROWS-1 are the visible
    // playfield; rows 0..HIDDEN_ROWS-1 are the spawn buffer above it.
    int cells[BOARD_ROWS][BOARD_WIDTH];

    TetrominoType current;   // piece currently falling
    TetrominoType next;      // preview of the following piece
    int cur_rot;             // current rotation state (0..3)
    int cur_x, cur_y;        // top-left of the current piece's bounding box

    TetrominoBag bag;        // 7-bag randomizer

    int score;
    int lines;
    int level;

    float drop_interval;     // seconds per gravity step
    float drop_timer;        // accumulator toward the next gravity step

    // Lock delay state for the current piece (see LOCK_DELAY above).
    float lock_timer;        // seconds the piece has been grounded
    int lock_resets;         // move/rotate resets consumed for this piece
    int lowest_row;          // deepest row reached; a new low restores resets

    // Lock/clear events for presentation effects (read-only for the renderer).
    int lock_serial;              // incremented on every piece lock
    int last_cleared;             // lines cleared by the most recent lock
    int last_clear_rows[4];       // rows cleared by the most recent lock
    TetrominoType last_lock_type; // type of the most recently locked piece
    int last_lock_lost;           // cells the most recent lock lost above the board

    // Hold piece.
    int hold_piece;               // held piece type (-1 = none)
    bool hold_used;               // hold already used for the current piece

    bool game_over;
    bool paused;
} Game;

void game_init(Game *g, unsigned int seed);
void game_update(Game *g, float dt);          // gravity + locking
bool game_move_left(Game *g);                 // true if the move happened
bool game_move_right(Game *g);                // true if the move happened
bool game_rotate_cw(Game *g);                 // true if the rotation happened
bool game_rotate_ccw(Game *g);                // true if the rotation happened
void game_soft_drop(Game *g);
void game_hard_drop(Game *g);
// Apply one frame of drop inputs: hard drop has priority, and if a piece
// locks this frame the soft drop is skipped -- otherwise a held soft drop
// would immediately nudge the freshly spawned piece down a row in the same
// frame. (Before lock delay existed, soft drop could also lock a grounded
// piece, so two locks could happen in one frame while the main loop
// consumed only the last lock's effects.)
// soft_timer is the held-repeat countdown, updated in place.
// Returns true if a piece locked.
bool game_drop_inputs(Game *g, bool soft_held, bool soft_pressed,
                      bool hard_pressed, float *soft_timer, float dt);
bool game_hold(Game *g);          // hold or swap the current piece (once per piece)

// True if piece `t` at rotation `rot` placed with bounding-box top-left (x, y)
// does not overlap walls, the floor, or already-locked cells. Cells above the
// top of the board (y < 0) are allowed (pieces enter from above).
bool game_is_valid_position(const Game *g, TetrominoType t, int rot, int x, int y);

// Number of rows the current piece can fall before colliding (floor/stack/wall).
int game_drop_distance(const Game *g);

// Clears any fully-filled rows and shifts the rows above down. Returns count.
int game_clear_lines(Game *g);

#endif // TETRIS_GAME_H
