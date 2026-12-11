#include "render3d.h"

// Classic tetromino colors, indexed by piece type.
static const Color PIECE_COLORS[TETROMINO_COUNT] = {
    [TETROMINO_I] = (Color){   0, 240, 240, 255 },  // cyan
    [TETROMINO_O] = (Color){ 240, 240,   0, 255 },  // yellow
    [TETROMINO_T] = (Color){ 160,   0, 240, 255 },  // purple
    [TETROMINO_S] = (Color){   0, 240,   0, 255 },  // green
    [TETROMINO_Z] = (Color){ 240,   0,   0, 255 },  // red
    [TETROMINO_J] = (Color){   0,   0, 240, 255 },  // blue
    [TETROMINO_L] = (Color){ 240, 160,   0, 255 },  // orange
};

Color tetromino_color(TetrominoType type) {
    return PIECE_COLORS[type];
}

#define CUBE_SIZE 0.92f

// World position of the center of a board cell. x is centered on the board,
// y increases upward (row 0 = top), and the playfield lies in the z = 0 plane.
static Vector3 cell_center(int col, int row) {
    return (Vector3){
        (float)col - (BOARD_WIDTH - 1) / 2.0f,
        (BOARD_HEIGHT - 1) / 2.0f - (float)row,
        0.0f
    };
}

static void draw_tray(void) {
    const float halfW = BOARD_WIDTH / 2.0f;
    const float halfH = BOARD_HEIGHT / 2.0f;
    const Color frame = (Color){ 45, 50, 80, 255 };
    const Color back  = (Color){ 22, 25, 40, 255 };

    DrawCube((Vector3){ 0, 0, -0.8f }, BOARD_WIDTH + 1.2f, BOARD_HEIGHT + 1.2f, 0.5f, back);
    DrawCube((Vector3){ -halfW - 0.35f, 0, 0 }, 0.6f, BOARD_HEIGHT + 1.2f, 1.2f, frame);
    DrawCube((Vector3){  halfW + 0.35f, 0, 0 }, 0.6f, BOARD_HEIGHT + 1.2f, 1.2f, frame);
    DrawCube((Vector3){ 0, -halfH - 0.35f, 0 }, BOARD_WIDTH + 1.2f, 0.6f, 1.2f, frame);
}

static void draw_locked(const Game *g) {
    for (int row = 0; row < BOARD_HEIGHT; row++)
        for (int col = 0; col < BOARD_WIDTH; col++) {
            int v = g->cells[row][col];
            if (v > 0)
                DrawCube(cell_center(col, row), CUBE_SIZE, CUBE_SIZE, CUBE_SIZE, PIECE_COLORS[v - 1]);
        }
}

// Draws a piece's filled cells as solid cubes.
static void draw_piece_solid(const Game *g, TetrominoType type, int rot, int x, int y, Color color) {
    int box = tetromino_box_size(type);
    const int *m = tetromino_matrix(type, rot);
    for (int i = 0; i < box; i++)
        for (int j = 0; j < box; j++)
            if (m[i * box + j]) {
                int col = x + j, row = y + i;
                if (col >= 0 && col < BOARD_WIDTH && row >= 0 && row < BOARD_HEIGHT)
                    DrawCube(cell_center(col, row), CUBE_SIZE, CUBE_SIZE, CUBE_SIZE, color);
            }
}

// Wireframe outline at the piece's landing spot (the "ghost").
static void draw_ghost(const Game *g) {
    int gy = g->cur_y;
    while (game_is_valid_position(g, g->current, g->cur_rot, g->cur_x, gy + 1)) gy++;
    if (gy == g->cur_y) return; // already resting; nothing to preview

    int box = tetromino_box_size(g->current);
    const int *m = tetromino_matrix(g->current, g->cur_rot);
    Color c = tetromino_color(g->current);
    for (int i = 0; i < box; i++)
        for (int j = 0; j < box; j++)
            if (m[i * box + j]) {
                int col = g->cur_x + j, row = gy + i;
                if (col >= 0 && col < BOARD_WIDTH && row >= 0 && row < BOARD_HEIGHT)
                    DrawCubeWires(cell_center(col, row), CUBE_SIZE, CUBE_SIZE, CUBE_SIZE, c);
            }
}

void render3d_draw_playfield(const Game *g) {
    draw_tray();
    draw_locked(g);
    draw_ghost(g);
    draw_piece_solid(g, g->current, g->cur_rot, g->cur_x, g->cur_y, tetromino_color(g->current));
}

Camera3D render3d_make_camera(void) {
    Camera3D cam = { 0 };
    cam.position = (Vector3){ 8.0f, 4.0f, 30.0f };  // slightly right + above, for a 3/4 view
    cam.target = (Vector3){ 0.0f, 0.0f, 0.0f };
    cam.up = (Vector3){ 0.0f, 1.0f, 0.0f };
    cam.fovy = 45.0f;
    cam.projection = CAMERA_PERSPECTIVE;
    return cam;
}