#include "render3d.h"
#include "raymath.h"      // MatrixIdentity() for DrawMesh (raylib.h has the types, not the math fns)
#include <math.h>
#include <string.h>
#include <stdlib.h>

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

// ----- locked-board mesh cache ---------------------------------------------
// The locked-block solids only change on lock/clear, but the scene is redrawn
// every frame. Cache them in one GPU mesh (rebuilt only when lock_serial
// changes) and draw with a single DrawMesh; the edge wireframes stay in the
// immediate path because they are cheap and preserve the current look.
static Mesh locked_mesh = { 0 };
static Material locked_material = { 0 };
static int locked_serial = -1;
static bool locked_mesh_loaded = false;
static bool locked_material_loaded = false;

static void free_locked_mesh(void) {
    if (locked_mesh_loaded) {
        UnloadMesh(locked_mesh);   // frees GPU buffers and the CPU-side arrays
        locked_mesh = (Mesh){ 0 };
        locked_mesh_loaded = false;
    }
}

static void rebuild_locked_mesh(const Game *g) {
    free_locked_mesh();
    locked_serial = g->lock_serial;

    // Only the visible playfield is drawn: rows above it (the hidden spawn
    // buffer) have no on-screen position.
    int count = 0;
    for (int r = HIDDEN_ROWS; r < BOARD_ROWS; r++)
        for (int c = 0; c < BOARD_WIDTH; c++)
            if (g->cells[r][c] > 0) count++;
    if (count == 0) return;

    if (!locked_material_loaded) {
        locked_material = LoadMaterialDefault();   // white diffuse -> vertex colors show
        locked_material_loaded = true;
    }

    // Unit-cube template (positions, normals, indices) reused for every cell.
    Mesh tmpl = GenMeshCube(CUBE_SIZE, CUBE_SIZE, CUBE_SIZE);
    int verts = count * 24;
    int tris = count * 12;
    float *pos = (float *)malloc((size_t)verts * 3 * sizeof(float));
    float *nrm = (float *)malloc((size_t)verts * 3 * sizeof(float));
    unsigned char *col = (unsigned char *)malloc((size_t)verts * 4 * sizeof(unsigned char));
    unsigned short *idx = (unsigned short *)malloc((size_t)tris * 3 * sizeof(unsigned short));
    if (!pos || !nrm || !col || !idx) {
        free(pos); free(nrm); free(col); free(idx);
        UnloadMesh(tmpl);
        return;   // allocation failed: degrade to wireframes only
    }

    int voff = 0, ioff = 0;
    for (int r = HIDDEN_ROWS; r < BOARD_ROWS; r++)
        for (int c = 0; c < BOARD_WIDTH; c++) {
            int v = g->cells[r][c];
            if (v <= 0) continue;
            Vector3 center = cell_center(c, r - HIDDEN_ROWS);
            Color pc = PIECE_COLORS[v - 1];
            for (int k = 0; k < 24; k++) {
                pos[(voff + k) * 3 + 0] = tmpl.vertices[k * 3 + 0] + center.x;
                pos[(voff + k) * 3 + 1] = tmpl.vertices[k * 3 + 1] + center.y;
                pos[(voff + k) * 3 + 2] = tmpl.vertices[k * 3 + 2] + center.z;
                nrm[(voff + k) * 3 + 0] = tmpl.normals[k * 3 + 0];
                nrm[(voff + k) * 3 + 1] = tmpl.normals[k * 3 + 1];
                nrm[(voff + k) * 3 + 2] = tmpl.normals[k * 3 + 2];
                col[(voff + k) * 4 + 0] = pc.r;
                col[(voff + k) * 4 + 1] = pc.g;
                col[(voff + k) * 4 + 2] = pc.b;
                col[(voff + k) * 4 + 3] = pc.a;
            }
            for (int k = 0; k < 36; k++)
                idx[ioff + k] = (unsigned short)(tmpl.indices[k] + voff);
            voff += 24;
            ioff += 36;
        }
    UnloadMesh(tmpl);

    locked_mesh.vertices = pos;
    locked_mesh.normals = nrm;
    locked_mesh.colors = col;
    locked_mesh.indices = idx;
    locked_mesh.vertexCount = verts;
    locked_mesh.triangleCount = tris;
    UploadMesh(&locked_mesh, false);
    locked_mesh_loaded = true;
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
    free_locked_mesh();
    if (locked_material_loaded) {
        UnloadMaterial(locked_material);
        locked_material = (Material){ 0 };
        locked_material_loaded = false;
    }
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
    // Solids come from a cached mesh, rebuilt only when the board changes.
    if (g->lock_serial != locked_serial) rebuild_locked_mesh(g);
    if (locked_mesh_loaded)
        DrawMesh(locked_mesh, locked_material, MatrixIdentity());
    // Edge wireframes stay immediate (cheap, and keep the current block look).
    for (int row = HIDDEN_ROWS; row < BOARD_ROWS; row++)
        for (int col = 0; col < BOARD_WIDTH; col++) {
            int v = g->cells[row][col];
            if (v > 0)
                DrawCubeWires(cell_center(col, row - HIDDEN_ROWS), CUBE_SIZE, CUBE_SIZE, CUBE_SIZE,
                              brighten(PIECE_COLORS[v - 1], 0.45f));
        }
}

static void draw_piece_solid(TetrominoType type, int rot, int x, int y, Color color) {
    int box = tetromino_box_size(type);
    const int *m = tetromino_matrix(type, rot);
    for (int i = 0; i < box; i++)
        for (int j = 0; j < box; j++)
            if (m[i * box + j]) {
                int col = x + j, row = y + i;
                // Hidden spawn-buffer rows have no on-screen position: the
                // piece becomes visible as it drops into the field.
                if (col >= 0 && col < BOARD_WIDTH && row >= HIDDEN_ROWS && row < BOARD_ROWS)
                    draw_block(cell_center(col, row - HIDDEN_ROWS), color);
            }
}

static void draw_ghost(const Game *g) {
    int dist = game_drop_distance(g);
    if (dist == 0) return;
    int gy = g->cur_y + dist;

    int box = tetromino_box_size(g->current);
    const int *m = tetromino_matrix(g->current, g->cur_rot);
    Color c = tetromino_color(g->current);
    for (int i = 0; i < box; i++)
        for (int j = 0; j < box; j++)
            if (m[i * box + j]) {
                int col = g->cur_x + j, row = gy + i;
                if (col >= 0 && col < BOARD_WIDTH && row >= HIDDEN_ROWS && row < BOARD_ROWS)
                    DrawCubeWires(cell_center(col, row - HIDDEN_ROWS), CUBE_SIZE, CUBE_SIZE, CUBE_SIZE, c);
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
    // `row` is an absolute board row (hidden rows first); only visible rows
    // have a particle position.
    int display = row - HIDDEN_ROWS;
    if (display < 0 || display >= BOARD_HEIGHT) return;
    for (int i = 0; i < 26; i++) {
        Particle *p = spawn_particle();
        p->active = true;
        p->pos = cell_center(GetRandomValue(0, BOARD_WIDTH - 1), display);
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
    locked_serial = -1;   // force the locked-board mesh to rebuild for the new game
}
