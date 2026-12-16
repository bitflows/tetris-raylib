#include "game.h"
#include <string.h>
#include <stdint.h>
#include <limits.h>

// Gravity speed per level (seconds per cell). Gets faster as levels rise.
static float drop_interval_for_level(int level) {
    float seconds = 0.8f;
    for (int i = 1; i < level; i++) seconds *= 0.8f;
    if (seconds < 0.05f) seconds = 0.05f;
    return seconds;
}

bool game_is_valid_position(const Game *g, TetrominoType t, int rot, int x, int y) {
    // Scan only the 4 filled cells (precomputed) rather than the whole box.
    int count = 0;
    const int *cells = tetromino_cells(t, rot, &count);
    for (int k = 0; k < count; k++) {
        int by = y + cells[k * 2];
        int bx = x + cells[k * 2 + 1];
        if (bx < 0 || bx >= BOARD_WIDTH) return false;   // side walls
        if (by >= BOARD_ROWS) return false;              // floor
        if (by >= 0 && g->cells[by][bx]) return false;   // locked cells
    }
    return true;
}

int game_drop_distance(const Game *g) {
    int dist = 0;
    while (game_is_valid_position(g, g->current, g->cur_rot, g->cur_x, g->cur_y + dist + 1))
        dist++;
    return dist;
}

// ----- lock delay helpers (roadmap item 2) ---------------------------------

// True if the current piece rests on the stack/floor (cannot fall one row).
static bool piece_grounded(const Game *g) {
    return !game_is_valid_position(g, g->current, g->cur_rot, g->cur_x, g->cur_y + 1);
}

// Board row of the piece's lowest filled cell.
static int piece_lowest_row(const Game *g) {
    int count = 0;
    const int *cells = tetromino_cells(g->current, g->cur_rot, &count);
    int lowest = g->cur_y;
    for (int k = 0; k < count; k++) {
        int row = g->cur_y + cells[k * 2];
        if (row > lowest) lowest = row;
    }
    return lowest;
}

// Call after the piece moves down: reaching a new lowest row restarts the
// lock delay and restores the move/rotate reset budget (guideline-style).
static void note_descent(Game *g) {
    int lowest = piece_lowest_row(g);
    if (lowest > g->lowest_row) {
        g->lowest_row = lowest;
        g->lock_resets = 0;
        g->lock_timer = 0.0f;
    }
}

// Call on a successful move/rotate: resets the lock timer while budget
// remains. Airborne moves consume budget too (the timer is idle anyway), so
// spamming moves in the air cannot buy infinite ground time later.
static void consume_lock_reset(Game *g) {
    if (g->lock_resets < MAX_LOCK_RESETS) {
        g->lock_resets++;
        g->lock_timer = 0.0f;
    }
}

int game_clear_lines(Game *g) {
    // Pass 1: mark the full rows (hidden rows included -- a full row in the
    // spawn buffer clears and shifts the stack down like any other). Scanning
    // bottom-up means the recorded rows are bottom-first, and we record their
    // original (pre-shift) indices.
    bool full[BOARD_ROWS];
    int rows[4];
    int cleared = 0;
    for (int y = BOARD_ROWS - 1; y >= 0; y--) {
        full[y] = true;
        for (int x = 0; x < BOARD_WIDTH; x++) {
            if (!g->cells[y][x]) { full[y] = false; break; }
        }
        if (full[y]) {
            if (cleared < 4) rows[cleared] = y;
            cleared++;
        }
    }
    // Pass 2: compact once. Surviving rows fall down (order preserved) and the
    // vacated rows at the top are cleared. This also avoids the old O(rows^2)
    // memcpys and records each cleared row exactly once, in original coords.
    int write = BOARD_ROWS - 1;
    for (int y = BOARD_ROWS - 1; y >= 0; y--) {
        if (!full[y]) {
            if (write != y)
                memcpy(g->cells[write], g->cells[y], sizeof(g->cells[y]));
            write--;
        }
    }
    while (write >= 0) {
        memset(g->cells[write], 0, sizeof(g->cells[write]));
        write--;
    }
    for (int i = 0; i < 4; i++)
        g->last_clear_rows[i] = (i < cleared) ? rows[i] : 0;
    g->last_cleared = cleared;
    return cleared;
}

// Add points, clamped at INT_MAX: a marathon session could signed-overflow
// the int score (~26k tetrises at level 100); clamping keeps it defined
// (docs/SECURITY.md S6). Score stays int-sized for display and the scores table.
static void score_add(Game *g, int64_t delta) {
    int64_t s = (int64_t)g->score + delta;
    g->score = (s > INT_MAX) ? INT_MAX : (int)s;
}

static void apply_score(Game *g, int cleared) {
    static const int line_scores[5] = { 0, 100, 300, 500, 800 };
    int idx = cleared;
    if (idx < 0) idx = 0;
    if (idx > 4) idx = 4;   // game_clear_lines is public and can clear more than 4
    score_add(g, (int64_t)line_scores[idx] * g->level);
    g->lines += cleared;
    int new_level = g->lines / 10 + 1;
    if (new_level != g->level) {
        g->level = new_level;
        g->drop_interval = drop_interval_for_level(g->level);
    }
}

// Place a freshly drawn piece at the spawn position and reset its per-piece
// state. Blocked spawn position -> game over (block out). Per the guideline
// spawn rule the piece drops one row immediately when possible, so it is at
// least partially visible right away instead of sitting invisible in the
// hidden buffer rows until the first gravity step.
static void spawn_piece(Game *g, TetrominoType type) {
    g->current = type;
    g->cur_rot = 0;
    int box = tetromino_box_size(type);
    g->cur_x = (BOARD_WIDTH - box) / 2;
    g->cur_y = 0;
    g->drop_timer = 0.0f;
    g->lock_timer = 0.0f;
    g->lock_resets = 0;
    if (!game_is_valid_position(g, g->current, g->cur_rot, g->cur_x, g->cur_y)) {
        g->game_over = true;
    } else if (game_is_valid_position(g, g->current, g->cur_rot,
                                      g->cur_x, g->cur_y + 1)) {
        g->cur_y += 1;   // guideline spawn rule: one row down at spawn
    }
    g->lowest_row = piece_lowest_row(g);
}

// Promote the next piece to current (used by lock and by an empty hold).
static void take_next_piece(Game *g) {
    TetrominoType type = g->next;
    g->next = tetromino_bag_next(&g->bag);
    spawn_piece(g, type);
}

static void spawn_next(Game *g) {
    take_next_piece(g);
}

static void lock_piece(Game *g) {
    g->last_lock_type = g->current;
    int box = tetromino_box_size(g->current);
    const int *m = tetromino_matrix(g->current, g->cur_rot);
    // Lock out (roadmap item 4): the piece locks entirely above the visible
    // playfield -> game over. Cells inside the hidden rows are kept; cells
    // above the board top are lost.
    bool all_hidden = true;
    int lost = 0;
    for (int i = 0; i < box; i++) {
        for (int j = 0; j < box; j++) {
            if (m[i * box + j]) {
                int bx = g->cur_x + j;
                int by = g->cur_y + i;
                if (by < 0) {
                    lost++;
                } else if (bx >= 0 && bx < BOARD_WIDTH && by < BOARD_ROWS) {
                    g->cells[by][bx] = (int)g->current + 1;
                    if (by >= HIDDEN_ROWS) all_hidden = false;
                }
            }
        }
    }
    if (all_hidden) g->game_over = true;
    g->last_lock_lost = lost;
    int cleared = game_clear_lines(g);
    g->lock_serial++;
    apply_score(g, cleared);
    g->hold_used = false;
    spawn_next(g);
}

void game_init(Game *g, unsigned int seed) {
    memset(g->cells, 0, sizeof(g->cells));
    tetromino_bag_init(&g->bag, seed);
    TetrominoType first = tetromino_bag_next(&g->bag);
    g->next = tetromino_bag_next(&g->bag);
    spawn_piece(g, first);
    g->score = 0;
    g->lines = 0;
    g->level = 1;
    g->drop_interval = drop_interval_for_level(1);
    g->game_over = false;
    g->paused = false;
    g->lock_serial = 0;
    g->last_cleared = 0;
    g->last_lock_lost = 0;
    memset(g->last_clear_rows, 0, sizeof(g->last_clear_rows));
    g->last_lock_type = TETROMINO_I;
    g->hold_piece = -1;
    g->hold_used = false;
}

void game_update(Game *g, float dt) {
    if (g->game_over || g->paused) return;
    g->drop_timer += dt;
    // Step gravity in whole intervals so a large dt (lag spike) advances the
    // piece the correct number of rows instead of discarding the surplus.
    // A grounded piece is not locked here: the lock delay below gives it
    // LOCK_DELAY seconds on the ground first (roadmap item 2).
    while (g->drop_timer >= g->drop_interval) {
        g->drop_timer -= g->drop_interval;
        if (game_is_valid_position(g, g->current, g->cur_rot, g->cur_x, g->cur_y + 1)) {
            g->cur_y += 1;
            note_descent(g);
        }
    }
    if (piece_grounded(g)) {
        g->lock_timer += dt;
        if (g->lock_timer >= LOCK_DELAY)
            lock_piece(g);
    } else {
        g->lock_timer = 0.0f;
    }
}

bool game_move_left(Game *g) {
    if (g->game_over || g->paused) return false;
    if (game_is_valid_position(g, g->current, g->cur_rot, g->cur_x - 1, g->cur_y)) {
        g->cur_x -= 1;
        consume_lock_reset(g);
        return true;
    }
    return false;
}

bool game_move_right(Game *g) {
    if (g->game_over || g->paused) return false;
    if (game_is_valid_position(g, g->current, g->cur_rot, g->cur_x + 1, g->cur_y)) {
        g->cur_x += 1;
        consume_lock_reset(g);
        return true;
    }
    return false;
}

// Attempt a rotation with the full SRS wall kicks (roadmap item 3): try the
// five canonical kick offsets for the transition in order; the first position
// that fits wins. The I piece uses its own kick table (see tetromino.c).
static bool try_rotate(Game *g, int new_rot) {
    int kicks[KICK_COUNT][2];
    tetromino_kicks(g->current, g->cur_rot, new_rot, kicks);
    for (int k = 0; k < KICK_COUNT; k++) {
        int nx = g->cur_x + kicks[k][0];
        int ny = g->cur_y + kicks[k][1];
        if (game_is_valid_position(g, g->current, new_rot, nx, ny)) {
            g->cur_rot = new_rot;
            g->cur_x = nx;
            g->cur_y = ny;
            consume_lock_reset(g);
            return true;
        }
    }
    return false;
}

bool game_rotate_cw(Game *g) {
    if (g->game_over || g->paused) return false;
    return try_rotate(g, (g->cur_rot + 1) % ROTATION_COUNT);
}

bool game_rotate_ccw(Game *g) {
    if (g->game_over || g->paused) return false;
    return try_rotate(g, (g->cur_rot + ROTATION_COUNT - 1) % ROTATION_COUNT);
}

void game_soft_drop(Game *g) {
    if (g->game_over || g->paused) return;
    // Soft drop only moves the piece down; a grounded piece waits for the lock
    // delay instead of locking instantly (roadmap item 2). Hard drop remains
    // the only input that locks on demand.
    if (game_is_valid_position(g, g->current, g->cur_rot, g->cur_x, g->cur_y + 1)) {
        g->cur_y += 1;
        score_add(g, 1);
        g->drop_timer = 0.0f;
        note_descent(g);
    }
}

void game_hard_drop(Game *g) {
    if (g->game_over || g->paused) return;
    int dist = game_drop_distance(g);
    g->cur_y += dist;
    score_add(g, (int64_t)dist * 2);
    lock_piece(g);
}

#define SOFT_DROP_REPEAT 0.045f   // held soft-drop repeat interval (s)

// One frame of drop inputs; see game.h for the policy rationale (hard drop
// priority + one lock per frame). The policy lives here rather than in the
// input layer so it is unit-testable without a window.
bool game_drop_inputs(Game *g, bool soft_held, bool soft_pressed,
                      bool hard_pressed, float *soft_timer, float dt) {
    if (g->paused || g->game_over) return false;

    bool locked = false;
    if (hard_pressed) {
        int before = g->lock_serial;
        game_hard_drop(g);
        locked = (g->lock_serial != before);
    }

    if (!soft_held) {
        *soft_timer = 0.0f;
        return locked;
    }
    if (locked) return true;    // hard drop already locked this frame

    // Soft drop: immediate on press, then repeats while held (not edge-only).
    int before = g->lock_serial;
    if (soft_pressed) {
        game_soft_drop(g);
        *soft_timer = SOFT_DROP_REPEAT;
    } else {
        *soft_timer -= dt;
        if (*soft_timer <= 0.0f) {
            game_soft_drop(g);
            *soft_timer = SOFT_DROP_REPEAT;
        }
    }
    return g->lock_serial != before;
}

bool game_hold(Game *g) {
    if (g->game_over || g->paused || g->hold_used) return false;
    if (g->hold_piece < 0) {
        // Empty hold: stash the current piece, promote the next one.
        g->hold_piece = (int)g->current;
        take_next_piece(g);
    } else {
        // Swap: the held piece becomes current, the old current is stashed.
        TetrominoType held = (TetrominoType)g->hold_piece;
        g->hold_piece = (int)g->current;
        spawn_piece(g, held);
    }
    g->hold_used = true;
    return true;
}
