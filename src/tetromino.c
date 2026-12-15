#include "tetromino.h"
#include <string.h>

// Spawn orientations (row 0 = top, col 0 = left). 1 = filled cell.
// Stored in a 4x4 grid; only the top-left box x box region is meaningful.
static const int SPAWN[TETROMINO_COUNT][4][4] = {
    /* I */ { {0,0,0,0}, {1,1,1,1}, {0,0,0,0}, {0,0,0,0} },
    /* O */ { {1,1,0,0}, {1,1,0,0}, {0,0,0,0}, {0,0,0,0} },
    /* T */ { {0,1,0,0}, {1,1,1,0}, {0,0,0,0}, {0,0,0,0} },
    /* S */ { {0,1,1,0}, {1,1,0,0}, {0,0,0,0}, {0,0,0,0} },
    /* Z */ { {1,1,0,0}, {0,1,1,0}, {0,0,0,0}, {0,0,0,0} },
    /* J */ { {1,0,0,0}, {1,1,1,0}, {0,0,0,0}, {0,0,0,0} },
    /* L */ { {0,0,1,0}, {1,1,1,0}, {0,0,0,0}, {0,0,0,0} },
};

static const int BOX_SIZE[TETROMINO_COUNT] = { 4, 2, 3, 3, 3, 3, 3 };

// Precomputed rotation states, flattened row-major (only box*box entries used).
static int MATRICES[TETROMINO_COUNT][ROTATION_COUNT][16];
// Precomputed filled-cell offsets (row, col) per rotation, for fast collisions.
static int CELLS[TETROMINO_COUNT][ROTATION_COUNT][8];   // 4 cells x (row, col)
static int CELL_COUNT[TETROMINO_COUNT][ROTATION_COUNT];
static int g_built = 0;

// Rotate an n x n matrix (flat) 90 degrees clockwise: dst[i][j] = src[n-1-j][i].
static void rotate_cw(const int *src, int *dst, int n) {
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++)
            dst[i * n + j] = src[(n - 1 - j) * n + i];
}

static void tetromino_build(void) {
    if (g_built) return;
    for (int t = 0; t < TETROMINO_COUNT; t++) {
        int b = BOX_SIZE[t];
        int cur[16] = { 0 };
        for (int i = 0; i < b; i++)
            for (int j = 0; j < b; j++)
                cur[i * b + j] = SPAWN[t][i][j];
        for (int r = 0; r < ROTATION_COUNT; r++) {
            for (int k = 0; k < b * b; k++)
                MATRICES[t][r][k] = cur[k];
            // Record the filled-cell offsets for fast collision scans.
            int cnt = 0;
            for (int i = 0; i < b && cnt < 4; i++)
                for (int j = 0; j < b && cnt < 4; j++)
                    if (cur[i * b + j]) {
                        CELLS[t][r][cnt * 2] = i;
                        CELLS[t][r][cnt * 2 + 1] = j;
                        cnt++;
                    }
            CELL_COUNT[t][r] = cnt;
            int nxt[16] = { 0 };
            rotate_cw(cur, nxt, b);
            memcpy(cur, nxt, sizeof(cur));
        }
    }
    g_built = 1;
}

int tetromino_box_size(TetrominoType type) {
    tetromino_build();
    return BOX_SIZE[type];
}

const int *tetromino_matrix(TetrominoType type, int rotation) {
    tetromino_build();
    int r = ((rotation % ROTATION_COUNT) + ROTATION_COUNT) % ROTATION_COUNT;
    return MATRICES[type][r];
}

const int *tetromino_cells(TetrominoType type, int rotation, int *count) {
    tetromino_build();
    int r = ((rotation % ROTATION_COUNT) + ROTATION_COUNT) % ROTATION_COUNT;
    *count = CELL_COUNT[type][r];
    return CELLS[type][r];
}

// ----- SRS wall kick tables (roadmap item 3) --------------------------------
// Canonical data from the Tetris wiki (tetris.wiki/SRS), indexed
// [from][to][offset][x|y] in *wiki* coordinates: x right, y UP. Rotation
// states: 0 = spawn, 1 = clockwise, 2 = 180, 3 = counter-clockwise, matching
// the matrices built above. The I piece has its own table; J/L/S/T/Z share
// one (O is rotation-invariant and simply uses the shared table).
// tetromino_kicks() converts to board coordinates (y down) on output.
static const int KICKS_JLSTZ[4][4][KICK_COUNT][2] = {
    /* from 0 */ {
        /* to 0 */ { {0,0}, {0,0}, {0,0}, {0,0}, {0,0} },
        /* to 1 */ { {0,0}, {-1,0}, {-1,+1}, {0,-2}, {-1,-2} },
        /* to 2 */ { {0,0}, {0,0}, {0,0}, {0,0}, {0,0} },
        /* to 3 */ { {0,0}, {+1,0}, {+1,+1}, {0,-2}, {+1,-2} },
    },
    /* from 1 */ {
        /* to 0 */ { {0,0}, {+1,0}, {+1,-1}, {0,+2}, {+1,+2} },
        /* to 1 */ { {0,0}, {0,0}, {0,0}, {0,0}, {0,0} },
        /* to 2 */ { {0,0}, {+1,0}, {+1,-1}, {0,+2}, {+1,+2} },
        /* to 3 */ { {0,0}, {0,0}, {0,0}, {0,0}, {0,0} },
    },
    /* from 2 */ {
        /* to 0 */ { {0,0}, {0,0}, {0,0}, {0,0}, {0,0} },
        /* to 1 */ { {0,0}, {-1,0}, {-1,+1}, {0,-2}, {-1,-2} },
        /* to 2 */ { {0,0}, {0,0}, {0,0}, {0,0}, {0,0} },
        /* to 3 */ { {0,0}, {+1,0}, {+1,+1}, {0,-2}, {+1,-2} },
    },
    /* from 3 */ {
        /* to 0 */ { {0,0}, {-1,0}, {-1,-1}, {0,+2}, {-1,+2} },
        /* to 1 */ { {0,0}, {0,0}, {0,0}, {0,0}, {0,0} },
        /* to 2 */ { {0,0}, {-1,0}, {-1,-1}, {0,+2}, {-1,+2} },
        /* to 3 */ { {0,0}, {0,0}, {0,0}, {0,0}, {0,0} },
    },
};

static const int KICKS_I[4][4][KICK_COUNT][2] = {
    /* from 0 */ {
        /* to 0 */ { {0,0}, {0,0}, {0,0}, {0,0}, {0,0} },
        /* to 1 */ { {0,0}, {-2,0}, {+1,0}, {-2,-1}, {+1,+2} },
        /* to 2 */ { {0,0}, {0,0}, {0,0}, {0,0}, {0,0} },
        /* to 3 */ { {0,0}, {-1,0}, {+2,0}, {-1,+2}, {+2,-1} },
    },
    /* from 1 */ {
        /* to 0 */ { {0,0}, {+2,0}, {-1,0}, {+2,+1}, {-1,-2} },
        /* to 1 */ { {0,0}, {0,0}, {0,0}, {0,0}, {0,0} },
        /* to 2 */ { {0,0}, {-1,0}, {+2,0}, {-1,+2}, {+2,-1} },
        /* to 3 */ { {0,0}, {0,0}, {0,0}, {0,0}, {0,0} },
    },
    /* from 2 */ {
        /* to 0 */ { {0,0}, {0,0}, {0,0}, {0,0}, {0,0} },
        /* to 1 */ { {0,0}, {+1,0}, {-2,0}, {+1,-2}, {-2,+1} },
        /* to 2 */ { {0,0}, {0,0}, {0,0}, {0,0}, {0,0} },
        /* to 3 */ { {0,0}, {+2,0}, {-1,0}, {+2,+1}, {-1,-2} },
    },
    /* from 3 */ {
        /* to 0 */ { {0,0}, {+1,0}, {-2,0}, {+1,-2}, {-2,+1} },
        /* to 1 */ { {0,0}, {0,0}, {0,0}, {0,0}, {0,0} },
        /* to 2 */ { {0,0}, {-2,0}, {+1,0}, {-2,-1}, {+1,+2} },
        /* to 3 */ { {0,0}, {0,0}, {0,0}, {0,0}, {0,0} },
    },
};

void tetromino_kicks(TetrominoType type, int from, int to, int out[KICK_COUNT][2]) {
    const int (*table)[4][KICK_COUNT][2] =
        (type == TETROMINO_I) ? KICKS_I : KICKS_JLSTZ;
    int f = ((from % ROTATION_COUNT) + ROTATION_COUNT) % ROTATION_COUNT;
    int t = ((to % ROTATION_COUNT) + ROTATION_COUNT) % ROTATION_COUNT;
    for (int k = 0; k < KICK_COUNT; k++) {
        out[k][0] = table[f][t][k][0];        // dx is the same in both frames
        out[k][1] = -table[f][t][k][1];       // wiki y-up -> board y-down
    }
}

// ----- 7-bag randomizer -----

static unsigned int xorshift32(unsigned int *state) {
    unsigned int x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

void tetromino_bag_init(TetrominoBag *bag, unsigned int seed) {
    bag->seed = seed ? seed : 0x243F6A88u;
    bag->index = 0;
    for (int i = 0; i < TETROMINO_COUNT; i++)
        bag->bag[i] = (TetrominoType)i;
    // Fisher-Yates shuffle so each bag is a random permutation of all 7 pieces.
    for (int i = TETROMINO_COUNT - 1; i > 0; i--) {
        unsigned int r = xorshift32(&bag->seed);
        int j = (int)(r % (unsigned int)(i + 1));
        TetrominoType tmp = bag->bag[i];
        bag->bag[i] = bag->bag[j];
        bag->bag[j] = tmp;
    }
}

TetrominoType tetromino_bag_next(TetrominoBag *bag) {
    if (bag->index >= TETROMINO_COUNT) {
        // Refill and reshuffle, carrying the advanced seed so bags differ.
        tetromino_bag_init(bag, bag->seed);
    }
    return bag->bag[bag->index++];
}
