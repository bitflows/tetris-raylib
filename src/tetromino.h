#ifndef TETRIS_TETROMINO_H
#define TETRIS_TETROMINO_H

// The seven classic tetrominoes.
typedef enum {
    TETROMINO_I = 0,
    TETROMINO_O,
    TETROMINO_T,
    TETROMINO_S,
    TETROMINO_Z,
    TETROMINO_J,
    TETROMINO_L,
    TETROMINO_COUNT
} TetrominoType;

// SRS has four rotation states per piece: spawn, clockwise, 180, counter-clockwise.
#define ROTATION_COUNT 4

// 7-bag randomizer: deals each of the seven pieces exactly once per "bag".
typedef struct {
    TetrominoType bag[TETROMINO_COUNT];
    int index;
    unsigned int seed;
} TetrominoBag;

// Bounding-box size for a piece (2 for O, 3 for T/S/Z/J/L, 4 for I).
int tetromino_box_size(TetrominoType type);

// Filled-cell matrix for a piece at a given rotation, flattened row-major.
// Read as matrix[row * box + col]; row increases downward (+y), col rightward (+x).
// Only the first box*box entries are meaningful.
const int *tetromino_matrix(TetrominoType type, int rotation);

// Filled-cell offsets for a piece at a given rotation: a flat list of *count
// (row, col) pairs — exactly 4 — for fast collision scans (avoids walking the
// whole box). Offsets are relative to the piece's bounding box.
const int *tetromino_cells(TetrominoType type, int rotation, int *count);

void tetromino_bag_init(TetrominoBag *bag, unsigned int seed);
TetrominoType tetromino_bag_next(TetrominoBag *bag);

#endif // TETRIS_TETROMINO_H
