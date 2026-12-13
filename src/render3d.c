#include "render3d.h"
#include <math.h>
#include <string.h>

// ----- piece colors -------------------------------------------------------
// Nested-brace initializers (not compound literals) so the array is a constant
// initializer, which -Wpedantic requires for static storage.
static const Color PIECE_COLORS[TETROMINO_COUNT] = {
    [TETROMINO_I] = {   0, 240, 240, 255 },  // cyan
    [TETROMINO_O] = { 240, 240,   0, 255 },  // yellow
    [TETROMINO_T] = { 160,   0, 240, 255 },  // purple
    [TETROMINO_S] = {   0, 240,   0, 255 },  // green
    [TETROMINO_Z] = { 240,   0,   0, 255 },  // red
    [TETROMINO_J] = {  40,  90, 255, 255 },  // blue
    [TETROMINO_L] = { 255, 150,   0, 255 },  // orange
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

static void draw_piece_solid(TetrominoType type, int rot, int x, int y, Color color) {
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
    draw_piece_solid(g->current, g->cur_rot, g->cur_x, g->cur_y, tetromino_color(g->current));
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

// ----- effects: particle bursts + camera shake ----------------------------
#define MAX_PARTICLES 320

typedef struct {
    Vector3 pos;
    Vector3 vel;
    Color color;
    float size;
    float life;
    float max_life;
    bool active;
} Particle;

static Particle particles[MAX_PARTICLES];
static int particle_cursor = 0;
static float shake_energy = 0.0f;

static Particle *spawn_particle(void) {
    for (int i = 0; i < MAX_PARTICLES; i++) {
        int idx = (particle_cursor + i) % MAX_PARTICLES;
        if (!particles[idx].active) {
            particle_cursor = (idx + 1) % MAX_PARTICLES;
            return &particles[idx];
        }
    }
    Particle *p = &particles[particle_cursor];
    particle_cursor = (particle_cursor + 1) % MAX_PARTICLES;
    return p;
}

void render3d_emit_line_burst(int row, Color color) {
    if (row < 0 || row >= BOARD_HEIGHT) return;
    for (int i = 0; i < 26; i++) {
        Particle *p = spawn_particle();
        p->active = true;
        p->pos = cell_center(GetRandomValue(0, BOARD_WIDTH - 1), row);
        p->vel = (Vector3){
            (float)GetRandomValue(-30, 30) / 10.0f,
            (float)GetRandomValue(10, 70) / 10.0f,
            (float)GetRandomValue(-5, 25) / 10.0f
        };
        float mix = (float)GetRandomValue(0, 100) / 100.0f;
        p->color = lerp_color(color, WHITE, mix * 0.7f);
        p->max_life = p->life = 0.45f + (float)GetRandomValue(0, 50) / 100.0f;
        p->size = 0.09f + (float)GetRandomValue(0, 12) / 100.0f;
    }
}

void render3d_update_particles(float dt) {
    for (int i = 0; i < MAX_PARTICLES; i++) {
        Particle *p = &particles[i];
        if (!p->active) continue;
        p->life -= dt;
        if (p->life <= 0.0f) { p->active = false; continue; }
        p->vel.y -= 3.4f * dt;               // gentle gravity
        p->pos.x += p->vel.x * dt;
        p->pos.y += p->vel.y * dt;
        p->pos.z += p->vel.z * dt;
    }
}

void render3d_draw_particles(void) {
    for (int i = 0; i < MAX_PARTICLES; i++) {
        Particle *p = &particles[i];
        if (!p->active) continue;
        float f = p->life / p->max_life;     // 1 -> 0
        Color c = {
            (unsigned char)(p->color.r * f),
            (unsigned char)(p->color.g * f),
            (unsigned char)(p->color.b * f),
            255
        };
        float s = p->size * (0.4f + 0.6f * f);
        DrawCube(p->pos, s, s, s, c);
    }
}

void render3d_shake(float amount) {
    shake_energy += amount;
    if (shake_energy > 1.2f) shake_energy = 1.2f;
}

Camera3D render3d_camera(float dt) {
    Camera3D cam = render3d_make_camera();
    if (shake_energy > 0.0f) {
        shake_energy -= dt * 2.2f;
        if (shake_energy < 0.0f) shake_energy = 0.0f;
        float s = shake_energy * 0.35f;
        cam.position.x += (float)GetRandomValue(-100, 100) / 100.0f * s;
        cam.position.y += (float)GetRandomValue(-100, 100) / 100.0f * s;
    }
    return cam;
}

void render3d_reset_fx(void) {
    memset(particles, 0, sizeof(particles));
    particle_cursor = 0;
    shake_energy = 0.0f;
}