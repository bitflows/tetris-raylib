#include "raylib.h"
#include "game.h"
#include "render3d.h"
#include "audio.h"
#include "scores.h"
#include "tetromino.h"
#include "flow.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <math.h>

#define SCREEN_W 1280
#define SCREEN_H 720

// Glow post-processing fragment shader (GLSL 330). Runs at quarter resolution:
// it downsamples the full-res scene and blurs only the bright parts, outputting
// the glow alone (composited additively over the scene afterwards). ~16x fewer
// texture fetches than blurring at full res. Uses the default vertex shader and
// is embedded as a string (no external files -> self-contained cross-platform).
// The scene size is baked in from SCREEN_W/H so the kernel UV offsets stay right.
static Shader load_glow_shader(void) {
    static char src[1024];
    snprintf(src, sizeof(src),
        "#version 330\n"
        "in vec2 fragTexCoord;\n"
        "in vec4 fragColor;\n"
        "uniform sampler2D texture0;\n"
        "uniform vec4 colDiffuse;\n"
        "out vec4 finalColor;\n"
        "const vec2 size = vec2(%d.0, %d.0);\n"
        "const float quality = 2.0;\n"
        "const float threshold = 0.30;\n"
        "const float intensity = 1.6;\n"
        "void main() {\n"
        "    vec4 sum = vec4(0.0);\n"
        "    vec2 sizeFactor = vec2(1.0) / size * quality;\n"
        "    const int range = 3;\n"
        "    for (int x = -range; x <= range; x++)\n"
        "        for (int y = -range; y <= range; y++)\n"
        "            sum += texture(texture0, fragTexCoord + vec2(x, y) * sizeFactor);\n"
        "    vec4 blurred = sum / 49.0;\n"
        "    vec3 glow = max(blurred.rgb - vec3(threshold), vec3(0.0));\n"
        "    finalColor = vec4(glow * intensity, 1.0) * colDiffuse;\n"
        "}\n",
        SCREEN_W, SCREEN_H);
    return LoadShaderFromMemory(NULL, src);
}

// ----- horizontal auto-shift state (DAS/ARR timing is pure: see flow.c) ----
static FlowShift left_shift, right_shift;
static int last_move_dir = 0;   // -1 left / +1 right: direction pressed most recently
static float soft_drop_timer = 0.0f;   // held soft-drop repeat countdown (policy in game.c)

// ----- effects state (driven by lock/clear events) -----
static int seen_serial = 0;   // last-consumed game.lock_serial
static float flash = 0.0f;    // line-clear screen flash timer (seconds)
static bool was_over = false; // previous game_over state (for the death event)
static bool glow_off = false; // NOGLOW env: skip bloom composite (read once at startup)

// ----- game states -----
static FlowState flow_state = FLOW_MENU;
static ScoresPlacement placement = SCORES_PLACEMENT_NONE; // last game's leaderboard result
static bool save_ok = false;    // whether that placement's score actually persisted

// Seed for a new game: wall-clock seconds mixed with millisecond-resolution
// elapsed time, so restarting within the same second still varies the sequence.
static unsigned int game_seed(void) {
    return (unsigned int)time(NULL) ^ (unsigned int)(GetTime() * 1000.0f);
}

static void start_game(Game *g) {
    game_init(g, game_seed());
    seen_serial = g->lock_serial;
    flash = 0.0f;
    was_over = false;
    placement = SCORES_PLACEMENT_NONE;
    save_ok = false;
    render3d_reset_fx();
    flow_state = FLOW_PLAY;
    audio_music_resume();
}

static void handle_input(Game *g, float dt) {
    // The menu -> play -> game-over flow, the pause rules and the music rules
    // are pure decisions in flow.c (roadmap item 5); main.c just applies them.
    FlowActions a = flow_actions(flow_state, g->game_over, g->paused,
                                 IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE),
                                 IsKeyPressed(KEY_R),
                                 IsKeyPressed(KEY_P),
                                 IsKeyPressed(KEY_M));

    // Apply music before restarting: the menu toggles music before starting
    // (and start_game resumes it), matching the old inline ordering.
    if (a.music_stop) audio_music_stop();
    if (a.music_resume) audio_music_resume();
    if (a.music_toggle) audio_toggle_music();

    if (a.toggled_pause) g->paused = !g->paused;
    if (a.start_game) {
        start_game(g);
        return;
    }
    if (flow_state == FLOW_MENU || g->game_over || g->paused) return;

    if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A)) last_move_dir = -1;
    if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) last_move_dir = 1;
    bool left_down = IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_A);
    bool right_down = IsKeyDown(KEY_RIGHT) || IsKeyDown(KEY_D);
    if (left_down && right_down) {
        // Both held at once: only the most recently pressed direction acts,
        // so the piece does not jitter at 2x speed.
        if (last_move_dir == -1) right_down = false;
        else if (last_move_dir == 1) left_down = false;
    }
    // DAS/ARR timing is pure (flow.c); the move and its sound happen here.
    if (flow_shift_step(&left_shift, left_down, dt)) {
        if (game_move_left(g)) audio_move();
    }
    if (flow_shift_step(&right_shift, right_down, dt)) {
        if (game_move_right(g)) audio_move();
    }

    if ((IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W) || IsKeyPressed(KEY_X)) && game_rotate_cw(g))
        audio_rotate();
    if (IsKeyPressed(KEY_Z) && game_rotate_ccw(g))
        audio_rotate();
    if (IsKeyPressed(KEY_C) || IsKeyPressed(KEY_LEFT_SHIFT)) {
        if (game_hold(g)) audio_rotate();
    }
    // Drop inputs: soft drop is immediate on press and repeats while held;
    // hard drop has priority. The one-lock-per-frame policy lives in
    // game_drop_inputs() so it is unit-tested headlessly. Camera shake is
    // owned by the lock event in the main loop, not by the drop sounds.
    bool soft_down = IsKeyDown(KEY_DOWN) || IsKeyDown(KEY_S);
    bool soft_pressed = IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S);
    bool hard_pressed = IsKeyPressed(KEY_SPACE);
    game_drop_inputs(g, soft_down, soft_pressed, hard_pressed, &soft_drop_timer, dt);
    if (hard_pressed) audio_drop();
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

static void draw_hold_preview(const Game *g) {
    DrawText("HOLD", 24, 128, 16, LIGHTGRAY);
    if (g->hold_piece < 0) {
        DrawRectangleLines(24, 152, 84, 64, (Color){ 60, 66, 100, 255 });
        return;
    }
    TetrominoType t = (TetrominoType)g->hold_piece;
    int box = tetromino_box_size(t);
    const int *m = tetromino_matrix(t, 0);
    const int cell = 20;
    Color c = tetromino_color(t);
    float alpha = g->hold_used ? 0.35f : 1.0f;   // dimmed while hold is spent
    for (int i = 0; i < box; i++)
        for (int j = 0; j < box; j++)
            if (m[i * box + j])
                DrawRectangle(24 + j * cell, 152 + i * cell, cell - 2, cell - 2,
                              Fade(c, alpha));
}

static void draw_hud(const Game *g) {
    DrawText(TextFormat("SCORE  %d", g->score), 24, 24, 22, RAYWHITE);
    DrawText(TextFormat("LEVEL  %d", g->level), 24, 56, 22, RAYWHITE);
    DrawText(TextFormat("LINES  %d", g->lines), 24, 88, 22, RAYWHITE);
    draw_hold_preview(g);
    draw_next_preview(g);
    DrawText("Move: Arrows/A-D   Rotate: Up/W/X (Z = ccw)   Hard drop: Space   Soft: Down/S   Hold: C   Pause: P   Music: M",
             24, SCREEN_H - 28, 15, GRAY);
}

// Title screen. Drawn into the scene (before bloom) so the title glows.
static void draw_menu(float time) {
    DrawRectangle(0, 0, SCREEN_W, SCREEN_H, Fade(BLACK, 0.45f));
    const char *title = "TETRIS 3D";
    DrawText(title, SCREEN_W / 2 - MeasureText(title, 72) / 2, 170, 72, RAYWHITE);
    float pulse = 0.55f + 0.45f * sinf(time * 2.5f);
    const char *prompt = "PRESS ENTER TO START";
    DrawText(prompt, SCREEN_W / 2 - MeasureText(prompt, 26) / 2, 320, 26, Fade(RAYWHITE, pulse));
    const char *line1 = "Arrows/A-D move   Up/W/X rotate   Z ccw   Space hard drop";
    const char *line2 = "Down/S soft drop   C hold   P pause   M music   Esc quit";
    DrawText(line1, SCREEN_W / 2 - MeasureText(line1, 18) / 2, 430, 18, GRAY);
    DrawText(line2, SCREEN_W / 2 - MeasureText(line2, 18) / 2, 458, 18, GRAY);
    if (scores_best() > 0) {
        const int *t = scores_table();
        DrawText("HIGH SCORES", SCREEN_W - 240, 170, 20, LIGHTGRAY);
        for (int i = 0; i < SCORE_SLOTS; i++) {
            char b[32];
            snprintf(b, sizeof(b), "%d.  %d", i + 1, t[i]);
            DrawText(b, SCREEN_W - 240, 202 + i * 26, 20, t[i] > 0 ? RAYWHITE : GRAY);
        }
    }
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
        char buf[96];
        const char *label =
            placement == SCORES_PLACEMENT_BEST ? "NEW BEST!" :
            placement == SCORES_PLACEMENT_TOP5 ? "TOP 5!" : NULL;
        if (label && save_ok)
            snprintf(buf, sizeof(buf), "%s  Score %d   -   press R to play again", label, g->score);
        else if (label)
            // Placement is real, but the write failed (e.g. unwritable config
            // dir): say so instead of implying the score was saved (review #4).
            snprintf(buf, sizeof(buf), "%s (not saved)  Score %d   -   press R to play again", label, g->score);
        else
            snprintf(buf, sizeof(buf), "Score %d   Best %d   -   press R to restart", g->score, scores_best());
        DrawText(buf, SCREEN_W / 2 - MeasureText(buf, 22) / 2, SCREEN_H / 2 - 10, 22, RAYWHITE);
    }
}

int main(void) {
    InitWindow(SCREEN_W, SCREEN_H, "Tetris 3D");
    // Lock the window to the design resolution: the render target and HUD anchors
    // are fixed at SCREEN_W/H, so a resizable window would misplace the scene.
    SetWindowMinSize(SCREEN_W, SCREEN_H);
    SetWindowMaxSize(SCREEN_W, SCREEN_H);
    SetTargetFPS(60);
    SetExitKey(KEY_ESCAPE);
    render3d_init_background(SCREEN_W, SCREEN_H);
    audio_init();
    scores_load();
    flow_shift_init(&left_shift);
    flow_shift_init(&right_shift);
    glow_off = (getenv("NOGLOW") != NULL);   // hoisted: was re-read every frame
    // Optional graceful self-exit for smoke tests / coverage runs: close the
    // window after N seconds. A clean exit also flushes gcov coverage data
    // (a killed process would not).
    const char *exit_after = getenv("TETRIS_EXIT_AFTER");
    float exit_at = exit_after ? (float)atof(exit_after) : 0.0f;

    // Post-processing: render the scene full-res, blur a quarter-res copy of it,
    // then composite the scene with the glow additively.
    RenderTexture2D scene = LoadRenderTexture(SCREEN_W, SCREEN_H);
    RenderTexture2D glow = LoadRenderTexture(SCREEN_W / 4, SCREEN_H / 4);
    Shader glowShader = load_glow_shader();

    Camera3D camera = render3d_make_camera();
    Game game;
    game_init(&game, game_seed());
    seen_serial = game.lock_serial;

    while (!WindowShouldClose()) {
        float dt = GetFrameTime();
        if (dt > 0.1f) dt = 0.1f;   // clamp after alt-tab / lag spikes
        float time = (float)GetTime();   // explicit: GetTime() returns double (MSVC C4244)
        if (exit_at > 0.0f && time >= exit_at) break;
        audio_update();

        handle_input(&game, dt);
        if (flow_state == FLOW_PLAY) game_update(&game, dt);

        // Consume lock/clear events and drive the effects.
        if (game.lock_serial != seen_serial) {
            seen_serial = game.lock_serial;
            render3d_shake(0.10f);
            if (game.last_cleared > 0) {
                audio_clear(game.last_cleared);
                Color c = tetromino_color(game.last_lock_type);
                for (int i = 0; i < game.last_cleared && i < 4; i++)
                    render3d_emit_line_burst(game.last_clear_rows[i], c);
                render3d_shake(0.30f + 0.20f * (float)game.last_cleared);
                flash = 0.25f + 0.10f * (float)game.last_cleared;
                if (flash > 0.55f) flash = 0.55f;
            } else {
                audio_lock();
            }
        }
        if (game.game_over && !was_over) {
            audio_music_stop();
            audio_game_over();
            placement = scores_record(game.score);
            save_ok = scores_last_save_ok();
        }
        was_over = game.game_over;
        if (flash > 0.0f) {
            flash -= dt * 1.6f;
            if (flash < 0.0f) flash = 0.0f;
        }
        if (!game.paused) render3d_update_particles(dt);
        camera = render3d_camera(dt);

        // Pass 1: render the scene (background + 3D playfield + menu) full-res.
        BeginTextureMode(scene);
            ClearBackground((Color){ 6, 7, 14, 255 });
            render3d_draw_background(SCREEN_W, SCREEN_H, time);
            BeginMode3D(camera);
                render3d_draw_playfield(&game);
                render3d_draw_particles();
            EndMode3D();
            if (flow_state == FLOW_MENU) draw_menu(time);
        EndTextureMode();

        // Pass 2: downsample + blur the scene into the quarter-res glow target.
        BeginTextureMode(glow);
            ClearBackground(BLACK);
            BeginShaderMode(glowShader);
                DrawTexturePro(scene.texture,
                    (Rectangle){ 0, 0, (float)scene.texture.width, (float)scene.texture.height },
                    (Rectangle){ 0, 0, (float)glow.texture.width, (float)glow.texture.height },
                    (Vector2){ 0, 0 }, 0.0f, WHITE);
            EndShaderMode();
        EndTextureMode();

        // Pass 3: composite — scene upright, then the glow added on top.
        BeginDrawing();
            ClearBackground((Color){ 6, 7, 14, 255 });
            // The scene render texture is y-flipped; a negative source height un-flips it.
            DrawTextureRec(scene.texture,
                (Rectangle){ 0, 0, (float)scene.texture.width, -(float)scene.texture.height },
                (Vector2){ 0, 0 }, WHITE);
            // The glow texture's flip cancels during pass 2, so it composites upright
            // with a positive source; stretch the quarter-res glow to the full screen.
            // Set NOGLOW=1 in the environment to skip the glow (weak GPUs / A-B tests).
            if (!glow_off) {
                BeginBlendMode(BLEND_ADDITIVE);
                DrawTexturePro(glow.texture,
                    (Rectangle){ 0, 0, (float)glow.texture.width, (float)glow.texture.height },
                    (Rectangle){ 0, 0, (float)SCREEN_W, (float)SCREEN_H },
                    (Vector2){ 0, 0 }, 0.0f, WHITE);
                EndBlendMode();
            }
            if (flow_state == FLOW_PLAY) {
                if (flash > 0.0f)
                    DrawRectangle(0, 0, SCREEN_W, SCREEN_H, Fade(WHITE, flash * 0.6f));
                draw_hud(&game);
                draw_overlays(&game);
            }
        EndDrawing();
    }

    audio_shutdown();
    UnloadRenderTexture(scene);
    UnloadRenderTexture(glow);
    UnloadShader(glowShader);
    render3d_unload_background();
    CloseWindow();
    return 0;
}
