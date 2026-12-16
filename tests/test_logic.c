// Unit tests for the platform-independent game logic. No raylib / no display.
#include <stdio.h>
#include <string.h>
#include "game.h"
#include "tetromino.h"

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

static void test_piece_shapes(void) {
    for (int t = 0; t < TETROMINO_COUNT; t++) {
        TetrominoType type = (TetrominoType)t;
        int box = tetromino_box_size(type);
        CHECK(box == 2 || box == 3 || box == 4);
        for (int r = 0; r < ROTATION_COUNT; r++) {
            const int *m = tetromino_matrix(type, r);
            int cells = 0;
            for (int i = 0; i < box * box; i++) cells += m[i];
            CHECK(cells == 4); // every tetromino has exactly 4 cells
        }
    }
}

static void test_seven_bag(void) {
    TetrominoBag bag;
    tetromino_bag_init(&bag, 12345u);
    int seen[TETROMINO_COUNT] = { 0 };
    for (int i = 0; i < TETROMINO_COUNT; i++) {
        TetrominoType p = tetromino_bag_next(&bag);
        CHECK(p >= TETROMINO_I && p < TETROMINO_COUNT);
        seen[p]++;
    }
    for (int i = 0; i < TETROMINO_COUNT; i++) CHECK(seen[i] == 1);

    // The next bag must also be a complete permutation.
    int seen2[TETROMINO_COUNT] = { 0 };
    for (int i = 0; i < TETROMINO_COUNT; i++) seen2[tetromino_bag_next(&bag)]++;
    for (int i = 0; i < TETROMINO_COUNT; i++) CHECK(seen2[i] == 1);
}

static void test_line_clear_single(void) {
    Game g;
    game_init(&g, 1u);
    for (int x = 0; x < BOARD_WIDTH; x++) g.cells[BOARD_ROWS - 1][x] = 1;
    int cleared = game_clear_lines(&g);
    CHECK(cleared == 1);
    bool empty = true;
    for (int x = 0; x < BOARD_WIDTH; x++) if (g.cells[BOARD_ROWS - 1][x]) empty = false;
    CHECK(empty);
}

static void test_line_clear_shifts_rows_down(void) {
    Game g;
    game_init(&g, 1u);
    g.cells[BOARD_ROWS - 2][3] = 7; // marker in the row above the bottom
    for (int x = 0; x < BOARD_WIDTH; x++) g.cells[BOARD_ROWS - 1][x] = 1;
    int cleared = game_clear_lines(&g);
    CHECK(cleared == 1);
    CHECK(g.cells[BOARD_ROWS - 1][3] == 7); // marker shifted down one row
}

static void test_hard_drop_locks_and_scores(void) {
    Game g;
    game_init(&g, 1u);
    int score0 = g.score;
    game_hard_drop(&g);
    int filled = 0;
    for (int y = 0; y < BOARD_ROWS; y++)
        for (int x = 0; x < BOARD_WIDTH; x++)
            if (g.cells[y][x]) filled++;
    CHECK(filled == 4);        // one tetromino contributes 4 cells
    CHECK(g.score > score0);   // hard drop awards points
    CHECK(g.game_over == false);
}

static void test_blocked_spawn_is_invalid(void) {
    Game g;
    game_init(&g, 1u);
    // Occupy the top spawn region so a fresh piece cannot appear there.
    for (int y = 0; y < 3; y++)
        for (int x = 0; x < BOARD_WIDTH; x++)
            g.cells[y][x] = 1;
    TetrominoType t = TETROMINO_T;
    int box = tetromino_box_size(t);
    int sx = (BOARD_WIDTH - box) / 2;
    CHECK(!game_is_valid_position(&g, t, 0, sx, 0));
}

static void test_clear_records_event(void) {
    Game g;
    game_init(&g, 1u);
    CHECK(g.lock_serial == 0);
    for (int x = 0; x < BOARD_WIDTH; x++) g.cells[BOARD_ROWS - 1][x] = 1;
    int cleared = game_clear_lines(&g);
    CHECK(cleared == 1);
    CHECK(g.last_cleared == 1);
    CHECK(g.last_clear_rows[0] == BOARD_ROWS - 1);
}

static void test_lock_increments_serial(void) {
    Game g;
    game_init(&g, 1u);
    game_hard_drop(&g);
    CHECK(g.lock_serial == 1);
    CHECK(g.last_cleared == 0);
    game_hard_drop(&g);
    CHECK(g.lock_serial == 2);
    CHECK(g.last_lock_type >= TETROMINO_I && g.last_lock_type < TETROMINO_COUNT);
}

static void test_move_and_rotate_status(void) {
    Game g;
    game_init(&g, 1u);
    CHECK(game_move_left(&g) == true);       // room to the left at spawn
    CHECK(game_rotate_cw(&g) == true);       // open board, rotation succeeds
    for (int i = 0; i < 12; i++) game_move_left(&g);
    CHECK(game_move_left(&g) == false);      // against the wall
}

static void test_hold_piece(void) {
    Game g;
    game_init(&g, 1u);
    CHECK(g.hold_piece == -1);
    CHECK(g.hold_used == false);
    TetrominoType first = g.current;
    TetrominoType nxt = g.next;
    CHECK(game_hold(&g) == true);
    CHECK(g.hold_piece == (int)first);
    CHECK(g.current == nxt);              // next was promoted
    CHECK(g.hold_used == true);
    CHECK(game_hold(&g) == false);        // only once per piece
    game_hard_drop(&g);                   // lock resets the hold allowance
    CHECK(g.hold_used == false);
    CHECK(game_hold(&g) == true);         // swap back
    CHECK(g.current == first);
    CHECK(g.hold_piece >= 0);
    CHECK(g.hold_piece != (int)first);    // now holds the previously current piece
}

static void test_multi_line_clear_records_original_rows(void) {
    Game g;
    game_init(&g, 1u);
    // Fill the bottom three rows -> a triple clear.
    for (int y = BOARD_ROWS - 3; y < BOARD_ROWS; y++)
        for (int x = 0; x < BOARD_WIDTH; x++)
            g.cells[y][x] = 1;
    int cleared = game_clear_lines(&g);
    CHECK(cleared == 3);
    CHECK(g.last_cleared == 3);
    // Rows must be recorded bottom-first, in their original positions.
    CHECK(g.last_clear_rows[0] == BOARD_ROWS - 1);
    CHECK(g.last_clear_rows[1] == BOARD_ROWS - 2);
    CHECK(g.last_clear_rows[2] == BOARD_ROWS - 3);
    bool empty = true;
    for (int y = 0; y < BOARD_ROWS; y++)
        for (int x = 0; x < BOARD_WIDTH; x++)
            if (g.cells[y][x]) empty = false;
    CHECK(empty);
}

static void test_tetris_clears_four_rows(void) {
    Game g;
    game_init(&g, 1u);
    for (int y = BOARD_ROWS - 4; y < BOARD_ROWS; y++)
        for (int x = 0; x < BOARD_WIDTH; x++)
            g.cells[y][x] = 2;
    int cleared = game_clear_lines(&g);
    CHECK(cleared == 4);
    CHECK(g.last_clear_rows[0] == BOARD_ROWS - 1);
    CHECK(g.last_clear_rows[1] == BOARD_ROWS - 2);
    CHECK(g.last_clear_rows[2] == BOARD_ROWS - 3);
    CHECK(g.last_clear_rows[3] == BOARD_ROWS - 4);
}

static void test_apply_score_clamps_large_clears(void) {
    Game g;
    game_init(&g, 1u);
    for (int y = 0; y < BOARD_ROWS; y++)
        for (int x = 0; x < BOARD_WIDTH; x++)
            g.cells[y][x] = 1;
    g.score = 0;
    int level0 = g.level;
    game_hard_drop(&g);                 // locks into a full board -> 22-row clear
    CHECK(g.score == 800 * level0);     // clamped to the 4-line score, no OOB read
}

static void test_lock_above_board_tops_out(void) {
    Game g;
    game_init(&g, 1u);
    g.current = TETROMINO_T;
    // Fill row 1 (inside the hidden buffer) so a T-piece sitting one row above
    // the board cannot fall and locks entirely above the visible field ->
    // lock out (game over).
    for (int x = 0; x < BOARD_WIDTH; x++) g.cells[1][x] = 1;
    g.cur_y = -1;
    CHECK(game_is_valid_position(&g, TETROMINO_T, 0, g.cur_x, -1) == true);
    game_hard_drop(&g);
    CHECK(g.game_over == true);
}

// Roadmap item 4 + the spawn rule: a piece whose one-row spawn drop is
// blocked stays inside the hidden rows; locking there (lock out) ends the
// game. A spawn position that overlaps the stack ends the game immediately.
static void test_lock_out_tops_out(void) {
    Game g;
    game_init(&g, 1u);
    // Stack up to the spawn level: row HIDDEN_ROWS filled (with a hole so
    // nothing clears) blocks the spawn drop. Put the current piece back at
    // the spawn position: valid there (the hidden rows are empty), grounded
    // with the drop blocked -> it must lock entirely inside the hidden rows.
    for (int x = 1; x < BOARD_WIDTH; x++) g.cells[HIDDEN_ROWS][x] = 1;
    g.cur_y = 0;
    CHECK(game_is_valid_position(&g, g.current, g.cur_rot, g.cur_x, g.cur_y));
    CHECK(!game_is_valid_position(&g, g.current, g.cur_rot, g.cur_x, g.cur_y + 1));
    game_hard_drop(&g);                 // locks entirely in the hidden rows
    CHECK(g.game_over == true);
}

static void test_rotation_floor_kick(void) {
    Game g;
    game_init(&g, 1u);
    g.current = TETROMINO_T;
    g.cur_rot = 0;
    g.cur_y = BOARD_ROWS - 2;   // T's bottom row rests on the floor (row 21)
    CHECK(game_is_valid_position(&g, TETROMINO_T, 0, g.cur_x, g.cur_y) == true);
    CHECK(game_rotate_cw(&g) == true);   // in-place rot1 hits the floor; kicks up
    CHECK(g.cur_rot == 1);
    CHECK(g.cur_y >= 0);
}

static void test_rotation_wall_kick(void) {
    Game g;
    game_init(&g, 1u);
    g.current = TETROMINO_I;
    g.cur_rot = 1;              // vertical I in column x+2
    g.cur_x = 7;                // column 9 -> against the right wall
    g.cur_y = 0;
    CHECK(game_is_valid_position(&g, TETROMINO_I, 1, 7, 0) == true);  // vertical fits
    CHECK(game_rotate_cw(&g) == true);   // horizontal would hit the wall; kicks left
    CHECK(g.cur_rot == 2);
    CHECK(g.cur_x == 6);         // kicked away from the wall
}

// Brute-force check of the kick tables: on an empty board (walls + floor
// only), every position where a rotation is impossible in place must become
// possible through at least one of the five kick offsets. This is the
// property that makes "standard rotations near walls/floor never fail".
static void test_kicks_cover_empty_board(void) {
    Game empty;
    memset(empty.cells, 0, sizeof(empty.cells));
    for (int t = 0; t < TETROMINO_COUNT; t++) {
        for (int from = 0; from < ROTATION_COUNT; from++) {
            for (int d = 0; d < 2; d++) {
                int to = (from + (d == 0 ? 1 : ROTATION_COUNT - 1)) % ROTATION_COUNT;
                for (int x = -4; x <= BOARD_WIDTH + 3; x++) {
                    for (int y = -5; y < BOARD_ROWS; y++) {
                        if (!game_is_valid_position(&empty, (TetrominoType)t, from, x, y))
                            continue;
                        if (game_is_valid_position(&empty, (TetrominoType)t, to, x, y))
                            continue;                      // in-place works
                        int kicks[KICK_COUNT][2];
                        tetromino_kicks((TetrominoType)t, from, to, kicks);
                        bool covered = false;
                        for (int k = 0; k < KICK_COUNT && !covered; k++)
                            covered = game_is_valid_position(&empty, (TetrominoType)t, to,
                                                             x + kicks[k][0], y + kicks[k][1]);
                        CHECK(covered);
                    }
                }
            }
        }
    }
}

// Roadmap item 3: the canonical SRS kick tables are well-formed, and the I
// piece really uses its own table (distinct from the shared JLSTZ one).
static void test_kick_table_structure(void) {
    for (int t = 0; t < TETROMINO_COUNT; t++) {
        for (int from = 0; from < ROTATION_COUNT; from++) {
            for (int to = 0; to < ROTATION_COUNT; to++) {
                if (from == to) continue;
                int kicks[KICK_COUNT][2];
                tetromino_kicks((TetrominoType)t, from, to, kicks);
                CHECK(kicks[0][0] == 0 && kicks[0][1] == 0);  // in-place tried first
            }
        }
    }
    int a[KICK_COUNT][2], b[KICK_COUNT][2];
    tetromino_kicks(TETROMINO_I, 0, 1, a);
    tetromino_kicks(TETROMINO_T, 0, 1, b);
    bool differs = false;
    for (int k = 0; k < KICK_COUNT; k++)
        if (a[k][0] != b[k][0] || a[k][1] != b[k][1]) differs = true;
    CHECK(differs);
}

// The canonical T floor kick: flat on the floor, rotating clockwise, the
// first two offsets hit the floor and the piece kicks up-left by one.
static void test_floor_kick_jlstz(void) {
    Game g;
    game_init(&g, 1u);
    g.current = TETROMINO_T;
    g.cur_rot = 0;
    while (game_is_valid_position(&g, TETROMINO_T, 0, g.cur_x, g.cur_y + 1))
        g.cur_y += 1;                       // ground the T (bar on the floor)
    int x0 = g.cur_x, y0 = g.cur_y;
    CHECK(game_is_valid_position(&g, TETROMINO_T, 0, x0, y0));
    CHECK(game_rotate_cw(&g) == true);
    CHECK(g.cur_rot == 1);
    CHECK(g.cur_x == x0 - 1);               // board kick (-1, -1): left 1, up 1
    CHECK(g.cur_y == y0 - 1);
}

// The canonical I floor kick: the vertical bar needs two rows of headroom,
// so a flat I on the floor rotating clockwise kicks right 1, up 2.
static void test_floor_kick_i(void) {
    Game g;
    game_init(&g, 1u);
    g.current = TETROMINO_I;
    g.cur_rot = 0;
    while (game_is_valid_position(&g, TETROMINO_I, 0, g.cur_x, g.cur_y + 1))
        g.cur_y += 1;                       // ground the I (bar on the floor)
    int x0 = g.cur_x, y0 = g.cur_y;
    CHECK(game_rotate_cw(&g) == true);
    CHECK(g.cur_rot == 1);
    CHECK(g.cur_x == x0 + 1);               // board kick (+1, -2): right 1, up 2
    CHECK(g.cur_y == y0 - 2);
}

// With every kick position blocked, the rotation fails and leaves the piece
// untouched (no partial kicks, no teleporting).
static void test_rotation_fails_when_blocked(void) {
    Game g;
    game_init(&g, 1u);
    g.current = TETROMINO_T;
    g.cur_rot = 0;
    g.cur_x = 2;
    g.cur_y = 5;
    // Fill the whole board except the T's own four cells.
    for (int y = 0; y < BOARD_HEIGHT; y++)
        for (int x = 0; x < BOARD_WIDTH; x++)
            g.cells[y][x] = 1;
    g.cells[5][3] = 0; g.cells[6][2] = 0; g.cells[6][3] = 0; g.cells[6][4] = 0;
    CHECK(game_is_valid_position(&g, TETROMINO_T, 0, 2, 5));
    CHECK(game_rotate_cw(&g) == false);
    CHECK(g.cur_rot == 0);
    CHECK(g.cur_x == 2);
    CHECK(g.cur_y == 5);
}

static void test_gravity_timing(void) {
    Game g;
    game_init(&g, 1u);
    float interval = g.drop_interval;
    CHECK(g.cur_y == 1);               // the spawn rule already dropped one row
    game_update(&g, interval * 0.5f);
    CHECK(g.cur_y == 1);               // not yet time to fall
    game_update(&g, interval * 0.6f);  // cumulative 1.1 * interval -> falls once
    CHECK(g.cur_y == 2);
    CHECK(g.drop_timer > 0.0f && g.drop_timer < interval);  // remainder kept, < one interval
}

static void test_gravity_large_dt_steps_multiple_rows(void) {
    Game g;
    game_init(&g, 1u);
    float interval = g.drop_interval;
    // A large dt steps the piece down floor(3.5) = 3 rows (not just one), and
    // the leftover timer stays below one interval. The piece starts one row
    // lower than a zero-based board because of the spawn rule.
    game_update(&g, interval * 3.5f);
    CHECK(g.cur_y == 4);
    CHECK(g.drop_timer >= 0.0f && g.drop_timer < interval);
}

static void test_soft_drop_scores_and_locks(void) {
    Game g;
    game_init(&g, 1u);
    int score0 = g.score;
    game_soft_drop(&g);
    CHECK(g.cur_y == 2);               // spawn rule put it at row 1; +1 drop
    CHECK(g.score == score0 + 1);      // soft drop awards 1 point per row
    // Soft-drop to the floor. With the lock delay (roadmap item 2) the piece
    // stays grounded instead of locking on the last soft drop.
    for (int i = 0; i < BOARD_ROWS; i++) game_soft_drop(&g);
    CHECK(g.lock_serial == 0);         // grounded, waiting out the delay
    game_update(&g, LOCK_DELAY);       // delay expires -> lock
    int filled = 0;
    for (int y = 0; y < BOARD_ROWS; y++)
        for (int x = 0; x < BOARD_WIDTH; x++)
            if (g.cells[y][x]) filled++;
    CHECK(filled == 4);                // the locked piece left 4 cells behind
    CHECK(g.game_over == false);
}

// Roadmap item 2: lock delay. A grounded piece gets LOCK_DELAY seconds on the
// ground to slide or rotate; move/rotate resets are capped at MAX_LOCK_RESETS
// per piece, and reaching a new lowest row restores the budget. Hard drop
// still locks instantly.
static void test_lock_delay(void) {
    Game g;

    // Ground the piece by hand (walk it down to the floor).
    #define GROUND_PIECE() \
        do { \
            while (game_is_valid_position(&g, g.current, g.cur_rot, g.cur_x, g.cur_y + 1)) \
                g.cur_y += 1; \
        } while (0)

    // A grounded piece does not lock instantly; it locks when the delay expires.
    game_init(&g, 1u);
    GROUND_PIECE();
    game_update(&g, LOCK_DELAY - 0.1f);
    CHECK(g.lock_serial == 0);         // still waiting
    game_update(&g, 0.1f);             // cumulative >= LOCK_DELAY
    CHECK(g.lock_serial == 1);         // locked now

    // Moving resets the lock timer while budget remains.
    game_init(&g, 1u);
    GROUND_PIECE();
    game_update(&g, 0.4f);
    CHECK(g.lock_serial == 0);
    CHECK(game_move_left(&g) || game_move_right(&g));
    CHECK(g.lock_timer == 0.0f);       // the move restarted the timer
    game_update(&g, 0.4f);
    CHECK(g.lock_serial == 0);         // would have locked without the reset
    game_update(&g, 0.1f);
    CHECK(g.lock_serial == 1);

    // Rotating resets too, and the budget is capped at MAX_LOCK_RESETS.
    game_init(&g, 1u);
    for (int i = 0; i < MAX_LOCK_RESETS; i++)
        CHECK(game_rotate_cw(&g));     // open board: every rotation succeeds
    CHECK(g.lock_resets == MAX_LOCK_RESETS);
    CHECK(game_rotate_cw(&g));         // one more succeeds ...
    CHECK(g.lock_resets == MAX_LOCK_RESETS);  // ... but spends no reset

    // Descending to a new lowest row restores the reset budget.
    game_init(&g, 1u);
    for (int i = 0; i < 5; i++) game_rotate_cw(&g);
    CHECK(g.lock_resets == 5);
    game_soft_drop(&g);
    CHECK(g.lock_resets == 0);         // descent restored the budget

    // Hard drop bypasses the delay entirely.
    game_init(&g, 1u);
    GROUND_PIECE();
    game_hard_drop(&g);
    CHECK(g.lock_serial == 1);

    #undef GROUND_PIECE
}

static void test_game_over_transition(void) {
    Game g;
    game_init(&g, 1u);
    // Block the next piece's spawn cells (without filling whole rows, so
    // nothing clears) -> promoting it must end the game.
    TetrominoType nxt = g.next;
    int box = tetromino_box_size(nxt);
    int sx = (BOARD_WIDTH - box) / 2;
    const int *m = tetromino_matrix(nxt, 0);
    for (int i = 0; i < box; i++)
        for (int j = 0; j < box; j++)
            if (m[i * box + j]) g.cells[i][j + sx] = 1;
    game_hard_drop(&g);
    CHECK(g.game_over == true);
}

static void test_tetromino_cells_match_matrix(void) {
    for (int t = 0; t < TETROMINO_COUNT; t++) {
        TetrominoType type = (TetrominoType)t;
        int box = tetromino_box_size(type);
        for (int r = 0; r < ROTATION_COUNT; r++) {
            const int *m = tetromino_matrix(type, r);
            int mcount = 0;
            for (int i = 0; i < box; i++)
                for (int j = 0; j < box; j++)
                    if (m[i * box + j]) mcount++;
            int ccount = 0;
            const int *cells = tetromino_cells(type, r, &ccount);
            CHECK(ccount == 4);
            CHECK(ccount == mcount);
            for (int k = 0; k < ccount; k++) {
                int i = cells[k * 2], j = cells[k * 2 + 1];
                CHECK(i >= 0 && i < box && j >= 0 && j < box);
                CHECK(m[i * box + j] == 1);   // each offset is a filled matrix cell
            }
        }
    }
}

static void test_drop_distance_rests_on_floor(void) {
    Game g;
    game_init(&g, 1u);
    int y0 = g.cur_y;
    int dist = game_drop_distance(&g);
    CHECK(dist >= 0 && dist < BOARD_ROWS);
    g.cur_y = y0 + dist;
    // After dropping, the position is valid and one more row down is blocked.
    CHECK(game_is_valid_position(&g, g.current, g.cur_rot, g.cur_x, g.cur_y) == true);
    CHECK(game_is_valid_position(&g, g.current, g.cur_rot, g.cur_x, g.cur_y + 1) == false);
}

static int count_filled(const Game *g) {
    int n = 0;
    for (int y = 0; y < BOARD_ROWS; y++)
        for (int x = 0; x < BOARD_WIDTH; x++)
            if (g->cells[y][x]) n++;
    return n;
}

// Drive the game with pseudo-random inputs for many pieces under a fixed seed
// and assert the board/score invariants hold after every lock. Catches
// bookkeeping regressions (clear rows, filled-count, score monotonicity).
static void test_fuzz_invariants(void) {
    Game g;
    game_init(&g, 2024u);
    unsigned int rng = 13579u;          // LCG state (reproducible)
    int violations = 0;
    int locks = 0, games = 0;
    int prev_score = g.score, prev_lines = g.lines;
    int prev_serial = g.lock_serial;
    int locked_cells = 0, cleared_cells = 0, lost_cells = 0;

    for (int step = 0; step < 60000 && games < 400; step++) {
        if (g.game_over) {
            // Top out: start a fresh game and keep fuzzing (accumulates pieces).
            games++;
            rng = rng * 1664525u + 1013904223u;
            game_init(&g, rng);
            prev_score = g.score; prev_lines = g.lines; prev_serial = g.lock_serial;
            locked_cells = 0; cleared_cells = 0; lost_cells = 0;
            continue;
        }
        rng = rng * 1664525u + 1013904223u;
        unsigned int r = (rng >> 16) & 0xFF;
        switch (r & 7) {
            case 0: case 1: game_move_left(&g); break;
            case 2: case 3: game_move_right(&g); break;
            case 4: game_rotate_cw(&g); break;
            case 5: game_rotate_ccw(&g); break;
            case 6: game_soft_drop(&g); break;
            default:       game_hard_drop(&g); break;
        }
        if ((r >> 3) & 1) game_update(&g, 0.03f);
        if ((r >> 4) & 1) game_hold(&g);

        // Cell values stay in range [0, TETROMINO_COUNT].
        for (int y = 0; y < BOARD_ROWS; y++)
            for (int x = 0; x < BOARD_WIDTH; x++) {
                int v = g.cells[y][x];
                if (v < 0 || v > TETROMINO_COUNT) violations++;
            }
        // Score and lines never decrease.
        if (g.score < prev_score) violations++;
        if (g.lines < prev_lines) violations++;
        prev_score = g.score;
        prev_lines = g.lines;

        // On each lock, check clear-row bookkeeping and filled-count consistency.
        if (g.lock_serial != prev_serial) {
            prev_serial = g.lock_serial;
            locks++;
            cleared_cells += g.last_cleared * BOARD_WIDTH;
            lost_cells += g.last_lock_lost;   // cells locked above the board
            if (g.last_cleared > 0) {
                for (int i = 0; i < g.last_cleared && i < 4; i++) {
                    int row = g.last_clear_rows[i];
                    if (row < 0 || row >= BOARD_ROWS) violations++;
                    for (int j = i + 1; j < g.last_cleared && j < 4; j++)
                        if (g.last_clear_rows[j] == row) violations++;  // distinct
                }
            }
            if (!g.game_over) {
                // A non-top-out lock adds 4 cells minus any lost above the board.
                locked_cells += 4 - g.last_lock_lost;
                if (count_filled(&g) != locked_cells - cleared_cells) violations++;
            } else {
                // Topped out / blocked spawn: reconcile instead of asserting.
                locked_cells = count_filled(&g) + cleared_cells + lost_cells;
            }
        }
    }
    CHECK(locks > 1000);       // the fuzz run played thousands of pieces
    CHECK(violations == 0);
    printf("  fuzz: %d locks over %d games, %d violations\n", locks, games + 1, violations);
}

// Review #4 (Medium): a soft drop locking a grounded piece could be followed
// by a hard drop locking the freshly spawned piece in the same frame -- two
// locks, but the main loop consumes only the last lock's effects. The policy
// now lives in game_drop_inputs(): hard drop has priority, and a lock stops
// further drop processing for the frame.
static void test_drop_inputs_same_frame(void) {
    Game g;
    float timer;
    int before;
    bool locked;

    // Ground every spawned piece: fill rows 1..bottom except column 0 (the
    // hole keeps no row full, so locks cannot clear lines). The spawn rule
    // puts pieces at rows 1-2, so each one rests on the filled rows.
    #define FILL_GROUND() \
        do { \
            for (int r = 1; r < BOARD_ROWS; r++) \
                for (int c = 1; c < BOARD_WIDTH; c++) \
                    g.cells[r][c] = 1; \
        } while (0)

    // Case 1: both inputs on a grounded piece -> exactly one lock (hard drop
    // wins; the soft drop is skipped). Before the fix this locked twice.
    game_init(&g, 42);
    FILL_GROUND();
    timer = 0.0f;
    before = g.lock_serial;
    locked = game_drop_inputs(&g, true, true, true, &timer, 0.016f);
    CHECK(locked == true);
    CHECK(g.lock_serial == before + 1);

    // Case 2: soft drop alone on a grounded piece no longer locks instantly
    // (lock delay, roadmap item 2) -- and it locks once the delay expires.
    game_init(&g, 42);
    FILL_GROUND();
    timer = 0.0f;
    before = g.lock_serial;
    locked = game_drop_inputs(&g, true, true, false, &timer, 0.016f);
    CHECK(locked == false);
    CHECK(g.lock_serial == before);
    game_update(&g, LOCK_DELAY);
    CHECK(g.lock_serial == before + 1);

    // Case 3: hard drop alone on an empty board falls to the floor and locks.
    game_init(&g, 42);
    timer = 0.0f;
    before = g.lock_serial;
    locked = game_drop_inputs(&g, false, false, true, &timer, 0.016f);
    CHECK(locked == true);
    CHECK(g.lock_serial == before + 1);

    // Case 4: held soft drop fires on the countdown and re-arms the repeat.
    game_init(&g, 42);
    timer = 0.0f;
    before = g.lock_serial;
    locked = game_drop_inputs(&g, true, false, false, &timer, 0.05f);
    CHECK(locked == false);              // piece only moved one cell
    CHECK(g.lock_serial == before);
    CHECK(timer > 0.0f);                 // re-armed for the next interval

    // Case 5: game over swallows drop inputs entirely.
    g.game_over = true;
    before = g.lock_serial;
    locked = game_drop_inputs(&g, true, true, true, &timer, 0.016f);
    CHECK(locked == false);
    CHECK(g.lock_serial == before);

    #undef FILL_GROUND
}

int main(void) {
    printf("Running game-logic tests...\n");
    test_piece_shapes();
    test_seven_bag();
    test_line_clear_single();
    test_line_clear_shifts_rows_down();
    test_hard_drop_locks_and_scores();
    test_blocked_spawn_is_invalid();
    test_clear_records_event();
    test_lock_increments_serial();
    test_move_and_rotate_status();
    test_hold_piece();
    test_multi_line_clear_records_original_rows();
    test_tetris_clears_four_rows();
    test_apply_score_clamps_large_clears();
    test_lock_above_board_tops_out();
    test_lock_out_tops_out();
    test_rotation_floor_kick();
    test_rotation_wall_kick();
    test_kick_table_structure();
    test_kicks_cover_empty_board();
    test_floor_kick_jlstz();
    test_floor_kick_i();
    test_rotation_fails_when_blocked();
    test_gravity_timing();
    test_gravity_large_dt_steps_multiple_rows();
    test_soft_drop_scores_and_locks();
    test_lock_delay();
    test_drop_inputs_same_frame();
    test_game_over_transition();
    test_tetromino_cells_match_matrix();
    test_drop_distance_rests_on_floor();
    test_fuzz_invariants();
    printf("tests run: %d, failed: %d\n", g_run, g_failed);
    return g_failed ? 1 : 0;
}
