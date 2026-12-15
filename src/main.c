#include "raylib.h"
#include "game.h"
#include "render3d.h"
#include "audio.h"
#include "scores.h"
#include "tetromino.h"
#include "flow.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

// ----- application context (roadmap item 9) --------------------------------
// Everything that used to live in file-level variables now lives in one App
// struct that main() owns and passes into the frame functions: input timing,
// effects bookkeeping, flow state, and the scores/audio/renderer contexts.
// The pure logic (flow.c decisions, game.c policy) stays side-effect free.
typedef struct {
    FlowShift left_shift, right_shift;  // DAS/ARR auto-shift timers (timing pure: flow.c)
    int last_move_dir;                  // -1 left / +1 right: direction pressed most recently
    float soft_drop_timer;              // held soft-drop repeat countdown (policy in game.c)
    int seen_serial;                    // last-consumed game.lock_serial
    float flash;                        // line-clear screen flash timer (seconds)
    bool was_over;                      // previous game_over state (death-event edge)
    bool glow_off;                      // NOGLOW env: skip bloom composite (read once)
    FlowState flow_state;               // menu / play
    ScoresPlacement placement;          // last game's leaderboard result
    bool save_ok;                       // whether that placement's score persisted
    Scores scores;                      // high-score table
    Audio audio;                        // audio device/sounds/music
    Render3D r3d;                       // renderer state
} App;

// Seed for a new game: wall-clock seconds mixed with millisecond-resolution
// elapsed time, so restarting within the same second still varies the sequence.
static unsigned int game_seed(void) {
    return (unsigned int)time(NULL) ^ (unsigned int)(GetTime() * 1000.0f);
}

static void start_game(App *app, Game *g) {
    game_init(g, game_seed());
    app->seen_serial = g->lock_serial;
    app->flash = 0.0f;
    app->was_over = false;
    app->placement = SCORES_PLACEMENT_NONE;
    app->save_ok = false;
    render3d_reset_fx(&app->r3d);
    app->flow_state = FLOW_PLAY;
    audio_music_resume(&app->audio);
}

static void handle_input(App *app, Game *g, float dt) {
    // The menu -> play -> game-over flow, the pause rules and the music rules
    // are pure decisions in flow.c (roadmap item 5); main.c just applies them.
    FlowActions a = flow_actions(app->flow_state, g->game_over, g->paused,
                                 IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE),
                                 IsKeyPressed(KEY_R),
                                 IsKeyPressed(KEY_P),
                                 IsKeyPressed(KEY_M));

    // Apply music before restarting: the menu toggles music before starting
    // (and start_game resumes it), matching the old inline ordering.
    if (a.music_stop) audio_music_stop(&app->audio);
    if (a.music_resume) audio_music_resume(&app->audio);
    if (a.music_toggle) audio_toggle_music(&app->audio);

    if (a.toggled_pause) g->paused = !g->paused;
    if (a.start_game) {
        start_game(app, g);
        return;
    }
    if (app->flow_state == FLOW_MENU || g->game_over || g->paused) return;

    if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A)) app->last_move_dir = -1;
    if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) app->last_move_dir = 1;
    bool left_down = IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_A);
    bool right_down = IsKeyDown(KEY_RIGHT) || IsKeyDown(KEY_D);
    if (left_down && right_down) {
        // Both held at once: only the most recently pressed direction acts,
        // so the piece does not jitter at 2x speed.
        if (app->last_move_dir == -1) right_down = false;
        else if (app->last_move_dir == 1) left_down = false;
    }
    // DAS/ARR timing is pure (flow.c); the move and its sound happen here.
    if (flow_shift_step(&app->left_shift, left_down, dt)) {
        if (game_move_left(g)) audio_move(&app->audio);
    }
    if (flow_shift_step(&app->right_shift, right_down, dt)) {
        if (game_move_right(g)) audio_move(&app->audio);
    }

    if ((IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W) || IsKeyPressed(KEY_X)) && game_rotate_cw(g))
        audio_rotate(&app->audio);
    if (IsKeyPressed(KEY_Z) && game_rotate_ccw(g))
        audio_rotate(&app->audio);
    if (IsKeyPressed(KEY_C) || IsKeyPressed(KEY_LEFT_SHIFT)) {
        if (game_hold(g)) audio_rotate(&app->audio);
    }
    // Drop inputs: soft drop is immediate on press and repeats while held;
    // hard drop has priority. The one-lock-per-frame policy lives in
    // game_drop_inputs() so it is unit-tested headlessly. Camera shake is
    // owned by the lock event in the main loop, not by the drop sounds.
    bool soft_down = IsKeyDown(KEY_DOWN) || IsKeyDown(KEY_S);
    bool soft_pressed = IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S);
    bool hard_pressed = IsKeyPressed(KEY_SPACE);
    game_drop_inputs(g, soft_down, soft_pressed, hard_pressed, &app->soft_drop_timer, dt);
    if (hard_pressed) audio_drop(&app->audio);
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
static void draw_menu(App *app, float time) {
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
    if (scores_best(&app->scores) > 0) {
        const int *t = scores_table(&app->scores);
        DrawText("HIGH SCORES", SCREEN_W - 240, 170, 20, LIGHTGRAY);
        for (int i = 0; i < SCORE_SLOTS; i++) {
            char b[32];
            snprintf(b, sizeof(b), "%d.  %d", i + 1, t[i]);
            DrawText(b, SCREEN_W - 240, 202 + i * 26, 20, t[i] > 0 ? RAYWHITE : GRAY);
        }
    }
}

static void draw_overlays(App *app, const Game *g) {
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
            app->placement == SCORES_PLACEMENT_BEST ? "NEW BEST!" :
            app->placement == SCORES_PLACEMENT_TOP5 ? "TOP 5!" : NULL;
        if (label && app->save_ok)
            snprintf(buf, sizeof(buf), "%s  Score %d   -   press R to play again", label, g->score);
        else if (label)
            // Placement is real, but the write failed (e.g. unwritable config
            // dir): say so instead of implying the score was saved (review #4).
            snprintf(buf, sizeof(buf), "%s (not saved)  Score %d   -   press R to play again", label, g->score);
        else
            snprintf(buf, sizeof(buf), "Score %d   Best %d   -   press R to restart", g->score, scores_best(&app->scores));
        DrawText(buf, SCREEN_W / 2 - MeasureText(buf, 22) / 2, SCREEN_H / 2 - 10, 22, RAYWHITE);
    }
}

// Consume the lock/clear event and drive the presentation effects (shake,
// SFX, particles, flash). Shared by the interactive loop and the scripted
// screenshot mode so both exercise the identical event path.
static void consume_lock_event(App *app, Game *g) {
    if (g->lock_serial != app->seen_serial) {
        app->seen_serial = g->lock_serial;
        render3d_shake(&app->r3d, 0.10f);
        if (g->last_cleared > 0) {
            audio_clear(&app->audio, g->last_cleared);
            Color c = tetromino_color(g->last_lock_type);
            for (int i = 0; i < g->last_cleared && i < 4; i++)
                render3d_emit_line_burst(&app->r3d, g->last_clear_rows[i], c);
            render3d_shake(&app->r3d, 0.30f + 0.20f * (float)g->last_cleared);
            app->flash = 0.25f + 0.10f * (float)g->last_cleared;
            if (app->flash > 0.55f) app->flash = 0.55f;
        } else {
            audio_lock(&app->audio);
        }
    }
}

// One full frame: scene pass (background + 3D playfield + optional menu),
// quarter-res glow pass, then the composite with HUD/overlays. Shared by the
// interactive loop and the scripted screenshot mode.
static void render_composite(App *app, Game *g, float time, bool show_menu,
                             RenderTexture2D scene, RenderTexture2D glow,
                             Shader glow_shader, Camera3D camera) {
    // Pass 1: render the scene (background + 3D playfield + menu) full-res.
    BeginTextureMode(scene);
        ClearBackground((Color){ 6, 7, 14, 255 });
        render3d_draw_background(&app->r3d, SCREEN_W, SCREEN_H, time);
        BeginMode3D(camera);
            render3d_draw_playfield(&app->r3d, g);
            render3d_draw_particles(&app->r3d);
        EndMode3D();
        if (show_menu) draw_menu(app, time);
    EndTextureMode();

    // Pass 2: downsample + blur the scene into the quarter-res glow target.
    BeginTextureMode(glow);
        ClearBackground(BLACK);
        BeginShaderMode(glow_shader);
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
        if (!app->glow_off) {
            BeginBlendMode(BLEND_ADDITIVE);
            DrawTexturePro(glow.texture,
                (Rectangle){ 0, 0, (float)glow.texture.width, (float)glow.texture.height },
                (Rectangle){ 0, 0, (float)SCREEN_W, (float)SCREEN_H },
                (Vector2){ 0, 0 }, 0.0f, WHITE);
            EndBlendMode();
        }
        if (app->flow_state == FLOW_PLAY) {
            if (app->flash > 0.0f)
                DrawRectangle(0, 0, SCREEN_W, SCREEN_H, Fade(WHITE, app->flash * 0.6f));
            draw_hud(g);
            draw_overlays(app, g);
        }
    EndDrawing();
}

// ----- scripted screenshot mode (roadmap item 8) ---------------------------
// TETRIS_SHOT=<path>: run a fixed scenario at a fixed timestep with a seeded
// RNG (deterministic stars/particles), export the final frame as a PNG and
// exit (non-zero on failure). CI compares it against a checked-in reference
// using TETRIS_DIFF below. The scenario: a forced I piece completes the
// pre-filled bottom row (line clear + effects), then hard drops build a small
// stack; the capture frame shows the stack, a falling piece, its ghost and
// the HUD.
#define SHOT_FRAMES 150

static int run_shot_mode(App *app, Game *g, const char *path,
                         RenderTexture2D scene, RenderTexture2D glow,
                         Shader glow_shader) {
    const float dt = 1.0f / 60.0f;
    game_init(g, 20240607u);              // fixed seed -> reproducible piece order
    app->flow_state = FLOW_PLAY;
    app->seen_serial = g->lock_serial;
    app->flash = 0.0f;
    // Bottom row filled except a 4-wide gap (cols 3-6): the forced I piece
    // completes it for a deterministic line clear.
    for (int x = 0; x < BOARD_WIDTH; x++)
        if (x < 3 || x > 6) g->cells[BOARD_ROWS - 1][x] = 1;

    Camera3D camera = render3d_make_camera();
    for (int frame = 0; frame < SHOT_FRAMES; frame++) {
        switch (frame) {
            case 1:   // forced I piece -> completes the bottom row -> clear
                g->current = TETROMINO_I;
                g->cur_rot = 0;
                g->cur_x = (BOARD_WIDTH - 4) / 2;
                g->cur_y = 0;
                game_hard_drop(g);
                break;
            case 45:  game_hard_drop(g); break;
            case 60:  game_move_left(g); break;
            case 61:  game_move_left(g); break;
            case 62:  game_rotate_cw(g); break;
            case 63:  game_hard_drop(g); break;
            case 90:  game_hold(g); break;
            case 91:  game_hard_drop(g); break;
            case 120: game_move_right(g); break;
            default: break;
        }
        game_update(g, dt);
        consume_lock_event(app, g);
        if (app->flash > 0.0f) {
            app->flash -= dt * 1.6f;
            if (app->flash < 0.0f) app->flash = 0.0f;
        }
        render3d_update_particles(&app->r3d, dt);
        camera = render3d_camera(&app->r3d, dt);
        render_composite(app, g, (float)frame * dt, false, scene, glow, glow_shader, camera);
    }

    Image img = LoadImageFromScreen();
    if (img.data == NULL) {
        printf("shot mode: screen capture failed\n");
        return 1;
    }
    bool ok = ExportImage(img, path);
    UnloadImage(img);
    printf("shot mode: %s -> %s\n", ok ? "saved" : "export failed", path);
    return ok ? 0 : 1;
}

// TETRIS_DIFF=a.png,b.png: load both images and compare with a small
// tolerance: a pixel counts as different when any RGB channel deviates by
// more than 12/255, and the frame fails when more than 0.5% of pixels
// differ. CPU-only -- runs without a window. Returns the exit code.
static int run_image_diff(const char *arg) {
    char path_a[512], path_b[512];
    const char *comma = strchr(arg, ',');
    if (!comma) {
        printf("diff: expected \"a.png,b.png\", got \"%s\"\n", arg);
        return 1;
    }
    size_t la = (size_t)(comma - arg);
    if (la >= sizeof(path_a)) la = sizeof(path_a) - 1;
    memcpy(path_a, arg, la);
    path_a[la] = '\0';
    snprintf(path_b, sizeof(path_b), "%s", comma + 1);

    Image ia = LoadImage(path_a);
    Image ib = LoadImage(path_b);
    if (ia.data == NULL || ib.data == NULL) {
        printf("diff: could not load %s or %s\n", path_a, path_b);
        if (ia.data) UnloadImage(ia);
        if (ib.data) UnloadImage(ib);
        return 1;
    }

    int rc = 0;
    if (ia.width != ib.width || ia.height != ib.height) {
        printf("diff: size mismatch %dx%d vs %dx%d\n",
               ia.width, ia.height, ib.width, ib.height);
        rc = 1;
    } else {
        const Color *pa = ia.data, *pb = ib.data;
        int total = ia.width * ia.height, diff = 0, max_delta = 0;
        for (int i = 0; i < total; i++) {
            int d = 0;
            for (int c = 0; c < 3; c++) {
                int v = ((const unsigned char *)pa)[i * 4 + c];
                int w = ((const unsigned char *)pb)[i * 4 + c];
                int dd = v > w ? v - w : w - v;
                if (dd > d) d = dd;
            }
            if (d > max_delta) max_delta = d;
            if (d > 12) diff++;
        }
        float pct = 100.0f * (float)diff / (float)total;
        printf("diff: %d/%d pixels differ (%.3f%%), max channel delta %d\n",
               diff, total, pct, max_delta);
        if (pct > 0.5f) {
            printf("diff: FAIL -- frame changed beyond tolerance\n");
            rc = 1;
        } else {
            printf("diff: ok -- frame matches within tolerance\n");
        }
    }
    UnloadImage(ia);
    UnloadImage(ib);
    return rc;
}

int main(void) {
    // Image comparison mode (screenshot test): CPU-only, no window needed.
    const char *diff_arg = getenv("TETRIS_DIFF");
    if (diff_arg) return run_image_diff(diff_arg);

    // The one App instance for the whole run (roadmap item 9): zeroed, then
    // the pieces that need explicit setup (menu state, shift timers).
    App app;
    memset(&app, 0, sizeof(app));
    app.flow_state = FLOW_MENU;
    flow_shift_init(&app.left_shift);
    flow_shift_init(&app.right_shift);

    InitWindow(SCREEN_W, SCREEN_H, "Tetris 3D");
    // Lock the window to the design resolution: the render target and HUD anchors
    // are fixed at SCREEN_W/H, so a resizable window would misplace the scene.
    SetWindowMinSize(SCREEN_W, SCREEN_H);
    SetWindowMaxSize(SCREEN_W, SCREEN_H);
    SetTargetFPS(60);
    SetExitKey(KEY_ESCAPE);
    // Scripted screenshot mode (roadmap item 8): seed the RNG *before* the
    // background is generated so stars/particles are reproducible across runs.
    const char *shot_path = getenv("TETRIS_SHOT");
    if (shot_path) SetRandomSeed(0x5EEDu);
    render3d_init(&app.r3d);
    render3d_init_background(&app.r3d, SCREEN_W, SCREEN_H);
    audio_init(&app.audio);
    scores_load(&app.scores);
    app.glow_off = (getenv("NOGLOW") != NULL);   // hoisted: was re-read every frame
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
    app.seen_serial = game.lock_serial;

    int shot_rc = 0;
    if (shot_path) {
        shot_rc = run_shot_mode(&app, &game, shot_path, scene, glow, glowShader);
    } else {
        while (!WindowShouldClose()) {
            float dt = GetFrameTime();
            if (dt > 0.1f) dt = 0.1f;   // clamp after alt-tab / lag spikes
            float time = (float)GetTime();   // explicit: GetTime() returns double (MSVC C4244)
            if (exit_at > 0.0f && time >= exit_at) break;
            audio_update(&app.audio);

            handle_input(&app, &game, dt);
            if (app.flow_state == FLOW_PLAY) game_update(&game, dt);

            consume_lock_event(&app, &game);
            if (game.game_over && !app.was_over) {
                audio_music_stop(&app.audio);
                audio_game_over(&app.audio);
                app.placement = scores_record(&app.scores, game.score);
                app.save_ok = scores_last_save_ok(&app.scores);
            }
            app.was_over = game.game_over;
            if (app.flash > 0.0f) {
                app.flash -= dt * 1.6f;
                if (app.flash < 0.0f) app.flash = 0.0f;
            }
            if (!game.paused) render3d_update_particles(&app.r3d, dt);
            camera = render3d_camera(&app.r3d, dt);
            render_composite(&app, &game, time, app.flow_state == FLOW_MENU,
                             scene, glow, glowShader, camera);
        }
    }

    audio_shutdown(&app.audio);
    UnloadRenderTexture(scene);
    UnloadRenderTexture(glow);
    UnloadShader(glowShader);
    render3d_unload_background(&app.r3d);
    CloseWindow();
    return shot_rc;
}
