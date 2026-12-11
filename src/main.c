#include "raylib.h"
#include "game.h"
#include "render3d.h"
#include "tetromino.h"
#include <stdio.h>
#include <time.h>

#define SCREEN_W 1280
#define SCREEN_H 720

// ----- horizontal auto-shift (DAS / ARR) -----
static const float DAS = 0.16f;   // delay before auto-repeat begins
static const float ARR = 0.045f;  // repeat interval while held

typedef struct {
    bool held;
    float timer;
    float next;
} HorizontalShift;

static HorizontalShift left_shift = { false, 0.0f, DAS };
static HorizontalShift right_shift = { false, 0.0f, DAS };

static void update_horizontal_shift(HorizontalShift *s, Game *g, bool down, bool to_left, float dt) {
    if (!down) {
        s->held = false;
        s->timer = 0.0f;
        s->next = DAS;
        return;
    }
    if (!s->held) {
        if (to_left) game_move_left(g); else game_move_right(g);
        s->held = true;
        s->timer = 0.0f;
        s->next = DAS;
        return;
    }
    s->timer += dt;
    if (s->timer >= s->next) {
        if (to_left) game_move_left(g); else game_move_right(g);
        s->next = ARR;
        s->timer = 0.0f;
    }
}

static void handle_input(Game *g, float dt) {
    if (g->game_over) {
        if (IsKeyPressed(KEY_R)) game_init(g, (unsigned int)time(NULL));
        return;
    }
    if (IsKeyPressed(KEY_P)) g->paused = !g->paused;
    if (g->paused) return;

    update_horizontal_shift(&left_shift, g, IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_A), true, dt);
    update_horizontal_shift(&right_shift, g, IsKeyDown(KEY_RIGHT) || IsKeyDown(KEY_D), false, dt);

    if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W) || IsKeyPressed(KEY_X)) game_rotate_cw(g);
    if (IsKeyPressed(KEY_Z)) game_rotate_ccw(g);
    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) game_soft_drop(g);
    if (IsKeyPressed(KEY_SPACE)) game_hard_drop(g);
}

// ----- 2D HUD -----
static void draw_next_preview(const Game *g) {
    int box = tetromino_box_size(g->next);
    const int *m = tetromino_matrix(g->next, 0);
    const int cell = 20;
    int px = SCREEN_W - box * cell - 40;
    int py = 64;
    DrawText("NEXT", px, py - 28, 16, LIGHTGRAY);
    Color c = tetromino_color(g->next);
    for (int i = 0; i < box; i++)
        for (int j = 0; j < box; j++)
            if (m[i * box + j])
                DrawRectangle(px + j * cell, py + i * cell, cell - 2, cell - 2, c);
}

static void draw_hud(const Game *g) {
    DrawText(TextFormat("SCORE  %d", g->score), 24, 24, 22, RAYWHITE);
    DrawText(TextFormat("LEVEL  %d", g->level), 24, 56, 22, RAYWHITE);
    DrawText(TextFormat("LINES  %d", g->lines), 24, 88, 22, RAYWHITE);
    draw_next_preview(g);
    DrawText("Move: Arrows/A-D   Rotate: Up/W/X (Z = ccw)   Hard drop: Space   Soft: Down/S   Pause: P",
             24, SCREEN_H - 28, 15, GRAY);
}

static void draw_overlays(const Game *g) {
    if (g->paused && !g->game_over) {
        DrawRectangle(0, 0, SCREEN_W, SCREEN_H, Fade(BLACK, 0.5f));
        const char *msg = "PAUSED";
        DrawText(msg, SCREEN_W / 2 - MeasureText(msg, 40) / 2, SCREEN_H / 2 - 20, 40, RAYWHITE);
    }
    if (g->game_over) {
        DrawRectangle(0, 0, SCREEN_W, SCREEN_H, Fade(BLACK, 0.65f));
        const char *msg = "GAME OVER";
        DrawText(msg, SCREEN_W / 2 - MeasureText(msg, 48) / 2, SCREEN_H / 2 - 70, 48, RED);
        char buf[64];
        snprintf(buf, sizeof(buf), "Score %d   -   press R to restart", g->score);
        DrawText(buf, SCREEN_W / 2 - MeasureText(buf, 22) / 2, SCREEN_H / 2 - 10, 22, RAYWHITE);
    }
}

int main(void) {
    InitWindow(SCREEN_W, SCREEN_H, "Tetris 3D");
    SetTargetFPS(60);
    SetExitKey(KEY_ESCAPE);
    render3d_init_background(SCREEN_W, SCREEN_H);

    Camera3D camera = render3d_make_camera();
    Game game;
    game_init(&game, (unsigned int)time(NULL));

    while (!WindowShouldClose()) {
        float dt = GetFrameTime();
        float time = GetTime();

        handle_input(&game, dt);
        game_update(&game, dt);

        BeginDrawing();
            ClearBackground((Color){ 6, 7, 14, 255 });
            render3d_draw_background(SCREEN_W, SCREEN_H, time);
            BeginMode3D(camera);
                render3d_draw_playfield(&game);
            EndMode3D();
            draw_hud(&game);
            draw_overlays(&game);
        EndDrawing();
    }

    render3d_unload_background();
    CloseWindow();
    return 0;
}