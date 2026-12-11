#include "render3d.h"
#include <math.h>

// ----- piece colors -------------------------------------------------------
static const Color PIECE_COLORS[TETROMINO_COUNT] = {
    [TETROMINO_I] = (Color){   0, 240, 240, 255 },  // cyan
    [TETROMINO_O] = (Color){ 240, 240,   0, 255 },  // yellow
    [TETROMINO_T] = (Color){ 160,   0, 240, 255 },  // purple
    [TETROMINO_S] = (Color){   0, 240,   0, 255 },  // green
    [TETROMINO_Z] = (Color){ 240,   0,   0, 255 },  // red
    [TETROMINO_J] = (Color){  40,  90, 255, 255 },  // blue
    [TETROMINO_L] = (Color){ 255, 150,   0, 255 },  // orange
};

Color tetromino_color(TetrominoType type) {
    return PIECE_COLORS[type];
}

#define CUBE_SIZE 0.92f

static Vector3 cell_center(int col, int row) {
    return (Vector3){
        (float)col - (BOARD_WIDTH - 1) / 2.0f,
        (BOARD_HEIGHT - 1) / 2.0f - (float)row,
        0.0f
    };
}

static Color lerp_color(Color a, Color b, float t) {
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return (Color){
        (unsigned char)(a.r + (b.r - a.r) * t),
        (unsigned char)(a.g + (b.g - a.g) * t),
        (unsigned char)(a.b + (b.b - a.b) * t),
        255
    };
}

// Move a color toward white (used for edge highlights / rim light).
static Color brighten(Color c, float amount) {
    return (Color){
        (unsigned char)(c.r + (255 - c.r) * amount),
        (unsigned char)(c.g + (255 - c.g) * amount),
        (unsigned char)(c.b + (255 - c.b) * amount),
        c.a
    };
}

// ----- background: gradient + twinkling starfield -------------------------
#define STAR_COUNT 140

typedef struct {
    float x, y;      // position as a screen fraction (0..1)
    float size;      // pixel size
    float phase;     // twinkle phase offset
    float speed;     // twinkle speed
    float alpha;     // base brightness
} Star;

static Star stars[STAR_COUNT];
static Texture2D bgGradient = { 0 };

void render3d_init_background(int screenW, int screenH) {
    (void)screenW;
    // Vertical gradient baked into a 1-pixel-wide texture, stretched at draw time.
    Image img = GenImageColor(1, screenH, BLACK);
    Color top = (Color){ 16, 20, 48, 255 };
    Color bottom = (Color){ 3, 4, 10, 255 };
    int denom = screenH > 1 ? screenH - 1 : 1;
    for (int y = 0; y < screenH; y++)
        ImageDrawPixel(&img, 0, y, lerp_color(top, bottom, (float)y / denom));
    bgGradient = LoadTextureFromImage(img);
    UnloadImage(img);

    for (int i = 0; i < STAR_COUNT; i++) {
        stars[i].x = (float)GetRandomValue(0, 1000) / 1000.0f;
        stars[i].y = (float)GetRandomValue(0, 1000) / 1000.0f;
        stars[i].size = (float)GetRandomValue(1, 3);
        stars[i].phase = (float)GetRandomValue(0, 628) / 100.0f;
        stars[i].speed = (float)GetRandomValue(40, 180) / 100.0f;
        stars[i].alpha = (float)GetRandomValue(30, 100) / 100.0f;
    }
}

void render3d_draw_background(int screenW, int screenH, float time) {
    DrawTexturePro(bgGradient,
                   (Rectangle){ 0, 0, 1, (float)screenH },
                   (Rectangle){ 0, 0, (float)screenW, (float)screenH },
                   (Vector2){ 0, 0 }, 0.0f, WHITE);

    for (int i = 0; i < STAR_COUNT; i++) {
        Star *s = &stars[i];
        float twinkle = 0.5f + 0.5f * sinf(time * s->speed + s->phase);
        Color c = Fade(WHITE, s->alpha * twinkle);
        int px = (int)(s->x * screenW);
        int py = (int)(s->y * screenH);
        DrawRectangle(px, py, (int)s->size, (int)s->size, c);
    }
}

void render3d_unload_background(void) {
    UnloadTexture(bgGradient);
    bgGradient = (Texture2D){ 0 };
}

// ----- playfield ----------------------------------------------------------
static void draw_grid(void) {
    const float z = -0.55f;                 // just behind the cells
    const float halfW = BOARD_WIDTH / 2.0f;
    const float halfH = BOARD_HEIGHT / 2.0f;
    const Color gc = (Color){ 52, 60, 100, 255 };
    for (int x = -BOARD_WIDTH / 2; x <= BOARD_WIDTH / 2; x++)
        DrawLine3D((Vector3){ (float)x, -halfH, z }, (Vector3){ (float)x, halfH, z }, gc);
    for (int y = -BOARD_HEIGHT / 2; y <= BOARD_HEIGHT / 2; y++)
        DrawLine3D((Vector3){ -halfW, (float)y, z }, (Vector3){ halfW, (float)y, z }, gc);
}

static void draw_tray(void) {
    const float halfW = BOARD_WIDTH / 2.0f;
    const float halfH = BOARD_HEIGHT / 2.0f;
    const Color frame = (Color){ 45, 52, 88, 255 };
    const Color back = (Color){ 20, 24, 44, 255 };

    DrawCube((Vector3){ 0, 0, -0.8f }, BOARD_WIDTH + 1.2f, BOARD_HEIGHT + 1.2f, 0.5f, back);
    DrawCube((Vector3){ -halfW - 0.35f, 0, 0 }, 0.6f, BOARD_HEIGHT + 1.2f, 1.2f, frame);
    DrawCube((Vector3){ halfW + 0.35f, 0, 0 }, 0.6f, BOARD_HEIGHT + 1.2f, 1.2f, frame);
    DrawCube((Vector3){ 0, -halfH - 0.35f, 0 }, BOARD_WIDTH + 1.2f, 0.6f, 1.2f, frame);

    draw_grid();
}

// A single block: solid cube plus a bright edge highlight so cells read clearly.
static void draw_block(Vector3 pos, Color color) {
    DrawCube(pos, CUBE_SIZE, CUBE_SIZE, CUBE_SIZE, color);
    DrawCubeWires(pos, CUBE_SIZE, CUBE_SIZE, CUBE_SIZE, brighten(color, 0.45f));
}

static void draw_locked(const Game *g) {
    for (int row = 0; row < BOARD_HEIGHT; row++)
        for (int col = 0; col < BOARD_WIDTH; col++) {
            int v = g->cells[row][col];
            if (v > 0)
                draw_block(cell_center(col, row), PIECE_COLORS[v - 1]);
        }
}

static void draw_piece_solid(const Game *g, TetrominoType type, int rot, int x, int y, Color color) {
    int box = tetromino_box_size(type);
    const int *m = tetromino_matrix(type, rot);
    for (int i = 0; i < box; i++)
        for (int j = 0; j < box; j++)
            if (m[i * box + j]) {
                int col = x + j, row = y + i;
                if (col >= 0 && col < BOARD_WIDTH && row >= 0 && row < BOARD_HEIGHT)
                    draw_block(cell_center(col, row), color);
            }
}

static void draw_ghost(const Game *g) {
    int gy = g->cur_y;
    while (game_is_valid_position(g, g->current, g->cur_rot, g->cur_x, gy + 1)) gy++;
    if (gy == g->cur_y) return;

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
    cam.position = (Vector3){ 8.0f, 4.0f, 30.0f };
    cam.target = (Vector3){ 0.0f, 0.0f, 0.0f };
    cam.up = (Vector3){ 0.0f, 1.0f, 0.0f };
    cam.fovy = 45.0f;
    cam.projection = CAMERA_PERSPECTIVE;
    return cam;
}