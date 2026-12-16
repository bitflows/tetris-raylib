#include "raylib.h"
#include "game.h"
#include "render3d.h"
#include "audio.h"
#include "scores.h"
#include "settings.h"
#include "tetromino.h"
#include "flow.h"
#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include <stdint.h>

#define SCREEN_W 1280
#define SCREEN_H 720

// Glow post-processing fragment shader (GLSL 330). Runs at quarter resolution:
// it downsamples the full-res scene and blurs only the bright parts, outputting
// the glow alone (composited additively over the scene afterwards). ~16x fewer
// texture fetches than blurring at full res. Uses the default vertex shader and
// is embedded as a string (no external files -> self-contained cross-platform).
// The blur kernel size is the `size` uniform (the scene texture dimensions),
// set per frame by the caller, so it stays right across window resizes.
static Shader load_glow_shader(void) {
    return LoadShaderFromMemory(NULL,
        "#version 330\n"
        "in vec2 fragTexCoord;\n"
        "in vec4 fragColor;\n"
        "uniform sampler2D texture0;\n"
        "uniform vec4 colDiffuse;\n"
        "uniform vec2 size;\n"
        "out vec4 finalColor;\n"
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
        "}\n");
}

// ----- view targets (roadmap item 13) ----------------------------------------
// The scene/glow render textures follow the window's framebuffer size, so a
// resized or HiDPI window renders at full sharpness with the correct camera
// aspect (raylib derives the projection aspect from the current framebuffer,
// which BeginTextureMode() points at the scene target). view_update()
// recreates the targets only when the size actually changes.
typedef struct {
    RenderTexture2D scene;
    RenderTexture2D glow;
    Shader glow_shader;
    int glow_size_loc;   // shader location of the blur-kernel "size" uniform (-1: skip)
    int w, h;            // current target size (0 = not created yet)
} View;

static void view_set_glow_size(const View *v) {
    if (v->glow_size_loc < 0 || v->w <= 0) return;
    Vector2 size = { (float)v->w, (float)v->h };
    SetShaderValue(v->glow_shader, v->glow_size_loc, &size, SHADER_UNIFORM_VEC2);
}

static void view_update(View *v, int w, int h) {
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (v->w == w && v->h == h && v->scene.texture.id != 0) return;
    if (v->scene.texture.id != 0) {
        UnloadRenderTexture(v->scene);
        UnloadRenderTexture(v->glow);
    }
    v->scene = LoadRenderTexture(w, h);
    v->glow = LoadRenderTexture(w / 4 > 0 ? w / 4 : 1, h / 4 > 0 ? h / 4 : 1);
    v->w = w;
    v->h = h;
}

static void view_init(View *v) {
    v->w = 0;
    v->glow_shader = load_glow_shader();
    v->glow_size_loc = GetShaderLocation(v->glow_shader, "size");
    view_update(v, GetRenderWidth(), GetRenderHeight());
}

static void view_unload(View *v) {
    if (v->scene.texture.id != 0) {
        UnloadRenderTexture(v->scene);
        UnloadRenderTexture(v->glow);
        v->scene = (RenderTexture2D){ 0 };
        v->glow = (RenderTexture2D){ 0 };
    }
    if (v->glow_shader.id != 0) UnloadShader(v->glow_shader);
    v->w = 0;
}

// Procedural window icon (roadmap item 14): a T tetromino in its classic
// purple on the game's dark background, with the usual 1 px grid gaps.
// Generated at startup -- no asset files, keeping the build self-contained.
static void set_window_icon(void) {
    const int N = 32;
    Image img = GenImageColor(N, N, (Color){ 6, 7, 14, 255 });
    const Color purple = { 160, 0, 240, 255 };   // tetromino_color(TETROMINO_T)
    static const int shape[3][3] = {
        { 1, 1, 1 },
        { 0, 1, 0 },
        { 0, 0, 0 },
    };
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            if (shape[r][c])
                // 10 px slots with 9 px fills leave a 1 px gap; the 3x3 block
                // sits centered in the 32 px icon (1 px margin).
                ImageDrawRectangle(&img, 1 + c * 10, 1 + r * 10, 9, 9, purple);
    SetWindowIcon(img);
    UnloadImage(img);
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
    bool trace;                         // TETRIS_TRACE env: event trace on stdout
    FlowState flow_state;               // menu / play
    ScoresPlacement placement;          // last game's leaderboard result
    bool save_ok;                       // whether that placement's score persisted
    Scores scores;                      // high-score table
    Settings settings;                  // persisted user settings (music preference)
    Audio audio;                        // audio device/sounds/music
    float toast_timer;                  // transient toast timer (seconds)
    char toast_msg[1088];               // toast text: holds long messages/paths
    bool shot_pending;                  // F2 pressed: capture after EndDrawing
    Render3D r3d;                       // renderer state
} App;

// Seed for a new game: wall-clock seconds mixed with millisecond-resolution
// elapsed time, so restarting within the same second still varies the sequence.
static unsigned int game_seed(void) {
    return (unsigned int)time(NULL) ^ (unsigned int)(GetTime() * 1000.0f);
}

// Optional event trace (TETRIS_TRACE=1): state-relevant events go to stdout,
// flushed immediately, so the CI smoke can assert outcomes (Enter starts
// play, a hard drop locks, game over, restart) instead of only "exited
// cleanly". Off by default; one fixed-format line per event.
static void trace_event(App *app, const char *line) {
    if (app->trace) {
        fputs(line, stdout);
        fflush(stdout);
    }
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
    trace_event(app, "trace: state=play\n");
}

// F2 (roadmap item 14): save the current frame as a PNG in the config dir.
// Called from the main loop right after EndDrawing (not during input
// handling): LoadImageFromScreen there would read the previous frame, whose
// buffer was already swapped out -- stale or undefined on some drivers.
// The toast reports success or failure afterwards. Screenshots always use
// the real config dir (settings override injection is for the settings file
// itself, not for screenshots).
static void take_screenshot(App *app) {
    char path[1024];
    config_resolve_path(path, sizeof(path), NULL, "tetris3d/screenshot.png");
    config_make_parent_dirs(path);   // ExportImage does not create dirs
    Image img = LoadImageFromScreen();
    bool ok = false;
    if (img.data != NULL) {
        ok = ExportImage(img, path);
        UnloadImage(img);
    }
    if (ok) snprintf(app->toast_msg, sizeof(app->toast_msg), "Screenshot saved: %s", path);
    else    snprintf(app->toast_msg, sizeof(app->toast_msg), "Screenshot failed");
    app->toast_timer = 2.5f;
}

// True if (x, y) lies inside any connected monitor's bounds. Monitor queries
// need the window to exist, so this is only called after InitWindow: it keeps
// a restored window from opening off-screen (e.g. after unplugging a monitor).
static bool position_on_monitors(int x, int y) {
    int n = GetMonitorCount();
    for (int m = 0; m < n; m++) {
        Vector2 pos = GetMonitorPosition(m);
        if (x >= (int)pos.x && x < (int)pos.x + GetMonitorWidth(m) &&
            y >= (int)pos.y && y < (int)pos.y + GetMonitorHeight(m))
            return true;
    }
    return false;
}

static void handle_input(App *app, Game *g, float dt) {
    // Gamepad (roadmap item 14, optional): merged with the keyboard so either
    // input works. Start maps to the start, pause and restart slots -- flow.c
    // disambiguates by state (game over accepts only the restart slot).
    // Movement/soft-drop merge further below.
    const int pad = 0;
    const bool pad_ok = IsGamepadAvailable(pad);

    // Raw input -> actions is a pure mapping (flow.c) so the rules that once
    // broke are unit-tested headlessly: Alt+Enter must not start the game,
    // and gamepad Start must restart after game over.
    InputRaw raw = { 0 };
    raw.enter = IsKeyPressed(KEY_ENTER);
    raw.space = IsKeyPressed(KEY_SPACE);
    raw.r_key = IsKeyPressed(KEY_R);
    raw.p_key = IsKeyPressed(KEY_P);
    raw.m_key = IsKeyPressed(KEY_M);
    raw.f11 = IsKeyPressed(KEY_F11);
    raw.alt = IsKeyDown(KEY_LEFT_ALT);
    raw.vol_up = IsKeyPressed(KEY_EQUAL) || IsKeyPressed(KEY_KP_ADD);
    raw.vol_down = IsKeyPressed(KEY_MINUS) || IsKeyPressed(KEY_KP_SUBTRACT);
    raw.pad_start = pad_ok && IsGamepadButtonPressed(pad, GAMEPAD_BUTTON_MIDDLE_RIGHT);
    const InputMapped map = input_map(&raw);

    // Fullscreen toggle works in every state (roadmap item 14): the render
    // targets follow the framebuffer size via view_update() each frame.
    if (map.fullscreen) {
        ToggleFullscreen();
        trace_event(app, "trace: fullscreen\n");
    }

    // F2 (roadmap item 14): request a screenshot; the capture runs after
    // EndDrawing (see the main loop). Works in every state, like the other
    // system keys.
    if (IsKeyPressed(KEY_F2)) app->shot_pending = true;

    // Master volume (roadmap item 14): = / - (or the keypad equivalents),
    // clamped to [0, 1], applied immediately and persisted with a toast.
    float vol_delta = 0.0f;
    if (map.vol_up) vol_delta = 0.1f;
    else if (map.vol_down) vol_delta = -0.1f;
    if (vol_delta != 0.0f) {
        float v = app->settings.volume + vol_delta;
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        app->settings.volume = v;
        SetMasterVolume(v);
        settings_save(&app->settings);
        snprintf(app->toast_msg, sizeof(app->toast_msg), "Volume: %d%%",
                 (int)(v * 100.0f + 0.5f));
        app->toast_timer = 1.5f;
    }

    // The menu -> play -> game-over flow, the pause rules and the music rules
    // are pure decisions in flow.c (roadmap item 5); main.c just applies the
    // mapped actions.
    FlowActions a = flow_actions(app->flow_state, g->game_over, g->paused,
                                 map.start, map.restart, map.pause, map.music);

    // Apply music before restarting: the menu toggles music before starting
    // (and start_game resumes it), matching the old inline ordering.
    if (a.music_stop) audio_music_stop(&app->audio);
    if (a.music_resume) audio_music_resume(&app->audio);
    if (a.music_toggle) {
        audio_toggle_music(&app->audio);
        // Persist the preference (roadmap item 14): the Audio context holds
        // it for this session; settings mirrors it to disk.
        app->settings.music_on = app->audio.music_on;
        settings_save(&app->settings);
    }

    if (a.toggled_pause) g->paused = !g->paused;
    if (a.start_game) {
        start_game(app, g);
        return;
    }
    if (app->flow_state == FLOW_MENU || g->game_over || g->paused) return;

    if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A) ||
        (pad_ok && IsGamepadButtonPressed(pad, GAMEPAD_BUTTON_LEFT_FACE_LEFT)))
        app->last_move_dir = -1;
    if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D) ||
        (pad_ok && IsGamepadButtonPressed(pad, GAMEPAD_BUTTON_LEFT_FACE_RIGHT)))
        app->last_move_dir = 1;
    bool left_down = IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_A) ||
        (pad_ok && (IsGamepadButtonDown(pad, GAMEPAD_BUTTON_LEFT_FACE_LEFT) ||
                    GetGamepadAxisMovement(pad, GAMEPAD_AXIS_LEFT_X) < -0.3f));
    bool right_down = IsKeyDown(KEY_RIGHT) || IsKeyDown(KEY_D) ||
        (pad_ok && (IsGamepadButtonDown(pad, GAMEPAD_BUTTON_LEFT_FACE_RIGHT) ||
                    GetGamepadAxisMovement(pad, GAMEPAD_AXIS_LEFT_X) > 0.3f));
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

    if ((IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W) || IsKeyPressed(KEY_X) ||
         (pad_ok && IsGamepadButtonPressed(pad, GAMEPAD_BUTTON_RIGHT_FACE_DOWN))) &&
        game_rotate_cw(g))
        audio_rotate(&app->audio);
    if ((IsKeyPressed(KEY_Z) ||
         (pad_ok && IsGamepadButtonPressed(pad, GAMEPAD_BUTTON_RIGHT_FACE_LEFT))) &&
        game_rotate_ccw(g))
        audio_rotate(&app->audio);
    if (IsKeyPressed(KEY_C) || IsKeyPressed(KEY_LEFT_SHIFT) ||
        (pad_ok && IsGamepadButtonPressed(pad, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT))) {
        if (game_hold(g)) audio_rotate(&app->audio);
    }
    // Drop inputs: soft drop is immediate on press and repeats while held;
    // hard drop has priority. The one-lock-per-frame policy lives in
    // game_drop_inputs() so it is unit-tested headlessly. Camera shake is
    // owned by the lock event in the main loop, not by the drop sounds.
    bool soft_down = IsKeyDown(KEY_DOWN) || IsKeyDown(KEY_S) ||
        (pad_ok && (IsGamepadButtonDown(pad, GAMEPAD_BUTTON_LEFT_FACE_DOWN) ||
                    GetGamepadAxisMovement(pad, GAMEPAD_AXIS_LEFT_Y) > 0.3f));
    bool soft_pressed = IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S) ||
        (pad_ok && IsGamepadButtonPressed(pad, GAMEPAD_BUTTON_LEFT_FACE_DOWN));
    bool hard_pressed = IsKeyPressed(KEY_SPACE) ||
        (pad_ok && IsGamepadButtonPressed(pad, GAMEPAD_BUTTON_RIGHT_FACE_UP));
    game_drop_inputs(g, soft_down, soft_pressed, hard_pressed, &app->soft_drop_timer, dt);
    if (hard_pressed) audio_drop(&app->audio);
}

// ----- 2D HUD -----
// All HUD sizes/offsets are given in design-resolution units and scaled by `s`
// (roadmap item 13): the HiDPI factor framebuffer-vs-window on high-DPI
// displays, 1.0 elsewhere. Anchors are relative to the current frame size
// (w/h), so everything stays put after a window resize.

static void draw_next_preview(const Game *g, int w, float s) {
    int box = tetromino_box_size(g->next);
    const int *m = tetromino_matrix(g->next, 0);
    int cell = (int)(20.0f * s);
    int gap = cell / 10;                     // 2 px at design scale
    int px = w - box * cell - (int)(40.0f * s);
    int py = (int)(64.0f * s);
    DrawText("NEXT", px, py - (int)(28.0f * s), (int)(16.0f * s), LIGHTGRAY);
    Color c = tetromino_color(g->next);
    for (int i = 0; i < box; i++)
        for (int j = 0; j < box; j++)
            if (m[i * box + j])
                DrawRectangle(px + j * cell, py + i * cell, cell - gap, cell - gap, c);
}

static void draw_hold_preview(const Game *g, float s) {
    int x = (int)(24.0f * s);
    int py = (int)(152.0f * s);
    int cell = (int)(20.0f * s);
    int gap = cell / 10;
    DrawText("HOLD", x, (int)(128.0f * s), (int)(16.0f * s), LIGHTGRAY);
    if (g->hold_piece < 0) {
        DrawRectangleLines(x, py, (int)(84.0f * s), (int)(64.0f * s), (Color){ 60, 66, 100, 255 });
        return;
    }
    TetrominoType t = (TetrominoType)g->hold_piece;
    int box = tetromino_box_size(t);
    const int *m = tetromino_matrix(t, 0);
    Color c = tetromino_color(t);
    float alpha = g->hold_used ? 0.35f : 1.0f;   // dimmed while hold is spent
    for (int i = 0; i < box; i++)
        for (int j = 0; j < box; j++)
            if (m[i * box + j])
                DrawRectangle(x + j * cell, py + i * cell, cell - gap, cell - gap,
                              Fade(c, alpha));
}

static void draw_hud(const Game *g, int w, int h, float s) {
    int x = (int)(24.0f * s);
    int fs = (int)(22.0f * s);
    DrawText(TextFormat("SCORE  %d", g->score), x, (int)(24.0f * s), fs, RAYWHITE);
    DrawText(TextFormat("LEVEL  %d", g->level), x, (int)(56.0f * s), fs, RAYWHITE);
    DrawText(TextFormat("LINES  %d", g->lines), x, (int)(88.0f * s), fs, RAYWHITE);
    draw_hold_preview(g, s);
    draw_next_preview(g, w, s);
    DrawText("Move: Arrows/A-D   Rotate: Up/W/X (Z = ccw)   Hard drop: Space   Soft: Down/S   Hold: C   Pause: P   Music: M",
             x, h - (int)(28.0f * s), (int)(15.0f * s), GRAY);
}

// Title screen. Drawn into the scene (before bloom) so the title glows.
static void draw_menu(App *app, float time, int w, int h, float s) {
    DrawRectangle(0, 0, w, h, Fade(BLACK, 0.45f));
    const char *title = "TETRIS 3D";
    int tf = (int)(72.0f * s);
    DrawText(title, w / 2 - MeasureText(title, tf) / 2, (int)(170.0f * s), tf, RAYWHITE);
    float pulse = 0.55f + 0.45f * sinf(time * 2.5f);
    const char *prompt = "PRESS ENTER TO START";
    int pf = (int)(26.0f * s);
    DrawText(prompt, w / 2 - MeasureText(prompt, pf) / 2, (int)(320.0f * s), pf, Fade(RAYWHITE, pulse));
    const char *line1 = "Arrows/A-D move   Up/W/X rotate   Z ccw   Space hard drop";
    const char *line2 = "Down/S soft drop   C hold   P pause   M music   Esc quit";
    int lf = (int)(18.0f * s);
    DrawText(line1, w / 2 - MeasureText(line1, lf) / 2, (int)(430.0f * s), lf, GRAY);
    DrawText(line2, w / 2 - MeasureText(line2, lf) / 2, (int)(458.0f * s), lf, GRAY);
    if (scores_best(&app->scores) > 0) {
        const int *t = scores_table(&app->scores);
        int hx = w - (int)(240.0f * s);
        int hf = (int)(20.0f * s);
        DrawText("HIGH SCORES", hx, (int)(170.0f * s), hf, LIGHTGRAY);
        for (int i = 0; i < SCORE_SLOTS; i++) {
            char b[32];
            snprintf(b, sizeof(b), "%d.  %d", i + 1, t[i]);
            DrawText(b, hx, (int)((202.0f + (float)i * 26.0f) * s), hf, t[i] > 0 ? RAYWHITE : GRAY);
        }
    }
}

static void draw_overlays(App *app, const Game *g, int w, int h, float s) {
    if (g->paused && !g->game_over) {
        DrawRectangle(0, 0, w, h, Fade(BLACK, 0.5f));
        const char *msg = "PAUSED";
        int f = (int)(40.0f * s);
        DrawText(msg, w / 2 - MeasureText(msg, f) / 2, h / 2 - (int)(20.0f * s), f, RAYWHITE);
    }
    if (g->game_over) {
        DrawRectangle(0, 0, w, h, Fade(BLACK, 0.65f));
        const char *msg = "GAME OVER";
        int f = (int)(48.0f * s);
        DrawText(msg, w / 2 - MeasureText(msg, f) / 2, h / 2 - (int)(70.0f * s), f, RED);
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
        int sf = (int)(22.0f * s);
        DrawText(buf, w / 2 - MeasureText(buf, sf) / 2, h / 2 - (int)(10.0f * s), sf, RAYWHITE);
    }
}

// Consume the lock/clear event and drive the presentation effects (shake,
// SFX, particles, flash). Shared by the interactive loop and the scripted
// screenshot mode so both exercise the identical event path.
static void consume_lock_event(App *app, Game *g) {
    if (g->lock_serial != app->seen_serial) {
        app->seen_serial = g->lock_serial;
        char buf[64];
        snprintf(buf, sizeof(buf), "trace: lock serial=%d cleared=%d\n",
                 g->lock_serial, g->last_cleared);
        trace_event(app, buf);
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
// interactive loop and the scripted screenshot mode. All drawing is relative
// to the current view size (roadmap item 13): the scene target follows the
// window framebuffer, and the 2D UI scales by the HiDPI factor.
static void render_composite(App *app, Game *g, float time, bool show_menu,
                             const View *view, Camera3D camera) {
    const int sw = view->scene.texture.width;
    const int sh = view->scene.texture.height;
    // HiDPI: the framebuffer can be larger than the window's logical size
    // (e.g. a 2x Retina/Windows display). Scale the 2D UI by that factor so
    // it keeps its designed logical size; 1.0 on normal displays.
    const float ui = GetScreenWidth() > 0
                   ? (float)GetRenderWidth() / (float)GetScreenWidth() : 1.0f;

    // Pass 1: render the scene (background + 3D playfield + menu) full-res.
    BeginTextureMode(view->scene);
        ClearBackground((Color){ 6, 7, 14, 255 });
        render3d_draw_background(&app->r3d, sw, sh, time);
        BeginMode3D(camera);
            render3d_draw_playfield(&app->r3d, g);
            render3d_draw_particles(&app->r3d);
        EndMode3D();
        if (show_menu) draw_menu(app, time, sw, sh, ui);
    EndTextureMode();

    // Pass 2: downsample + blur the scene into the quarter-res glow target.
    BeginTextureMode(view->glow);
        ClearBackground(BLACK);
        BeginShaderMode(view->glow_shader);
        view_set_glow_size(view);   // blur kernel follows the current scene size
        DrawTexturePro(view->scene.texture,
            (Rectangle){ 0, 0, (float)view->scene.texture.width, (float)view->scene.texture.height },
            (Rectangle){ 0, 0, (float)view->glow.texture.width, (float)view->glow.texture.height },
            (Vector2){ 0, 0 }, 0.0f, WHITE);
        EndShaderMode();
    EndTextureMode();

    // Pass 3: composite — scene upright, then the glow added on top.
    BeginDrawing();
        ClearBackground((Color){ 6, 7, 14, 255 });
        // The scene render texture is y-flipped; a negative source height un-flips it.
        DrawTextureRec(view->scene.texture,
            (Rectangle){ 0, 0, (float)view->scene.texture.width, -(float)view->scene.texture.height },
            (Vector2){ 0, 0 }, WHITE);
        // The glow texture's flip cancels during pass 2, so it composites upright
        // with a positive source; stretch the quarter-res glow to the full screen.
        // Set NOGLOW=1 in the environment to skip the glow (weak GPUs / A-B tests).
        if (!app->glow_off) {
            BeginBlendMode(BLEND_ADDITIVE);
            DrawTexturePro(view->glow.texture,
                (Rectangle){ 0, 0, (float)view->glow.texture.width, (float)view->glow.texture.height },
                (Rectangle){ 0, 0, (float)sw, (float)sh },
                (Vector2){ 0, 0 }, 0.0f, WHITE);
            EndBlendMode();
        }
        if (app->flow_state == FLOW_PLAY) {
            if (app->flash > 0.0f)
                DrawRectangle(0, 0, sw, sh, Fade(WHITE, app->flash * 0.6f));
            draw_hud(g, sw, sh, ui);
            draw_overlays(app, g, sw, sh, ui);
        }
        // Transient toast (F2 screenshot / volume changes, roadmap item 14):
        // solid for 1.5 s, then fades out. Drawn in every state -- the menu
        // and the game-over screen accept these keys too.
        if (app->toast_timer > 0.0f) {
            float a = app->toast_timer > 1.0f ? 1.0f : app->toast_timer;
            int tf = (int)(16.0f * ui);
            const char *m = app->toast_msg;
            DrawText(m, sw / 2 - MeasureText(m, tf) / 2,
                     sh - (int)(56.0f * ui), tf, Fade(RAYWHITE, a));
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

static int run_shot_mode(App *app, Game *g, const char *path, const View *view) {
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
        render_composite(app, g, (float)frame * dt, false, view, camera);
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

// TETRIS_INSPECT=<path>: load a PNG and print "inspect: WxH colors=N piece=P
// bottom=B". colors is a cheap blank-frame detector (~1 for an unrendered
// frame). piece/bottom count pixels carrying a tetromino-color signature --
// colorful (channel spread >= 40, which excludes the achromatic stars/text
// and the dark background gradient) and within 128/255 per channel of one of
// the seven piece colors (covers lit cube faces and brightened edge wires).
// They prove the frame contains real board content: bottom restricts the
// count to the lower half of the frame, where the locked stack sits after a
// hard drop. CPU-only, no window; used by CI to verify the F2 screenshot
// after a live window resize. Returns the exit code.
#define INSPECT_COLOR_TOL   128
#define INSPECT_SPREAD_MIN  40

static int cmp_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return (x > y) - (x < y);
}

static int inspect_is_piece_color(const Color *c) {
    int mx = c->r > c->g ? c->r : c->g;
    if (c->b > mx) mx = c->b;
    int mn = c->r < c->g ? c->r : c->g;
    if (c->b < mn) mn = c->b;
    if (mx - mn < INSPECT_SPREAD_MIN) return 0;   // achromatic: star/text/gray
    for (int t = 0; t < TETROMINO_COUNT; t++) {
        Color p = tetromino_color((TetrominoType)t);
        int dr = abs(c->r - p.r), dg = abs(c->g - p.g), db = abs(c->b - p.b);
        int m = dr > dg ? dr : dg;
        if (db > m) m = db;
        if (m <= INSPECT_COLOR_TOL) return 1;
    }
    return 0;
}

static int run_image_inspect(const char *path) {
    Image img = LoadImage(path);
    if (img.data == NULL) {
        printf("inspect: cannot load %s\n", path);
        return 1;
    }
    int npix = img.width * img.height;
    uint32_t *words = (uint32_t *)malloc((size_t)npix * sizeof(uint32_t));
    if (!words) {
        printf("inspect: out of memory\n");
        UnloadImage(img);
        return 1;
    }
    const Color *px = (const Color *)img.data;
    int piece = 0, bottom = 0;
    for (int i = 0; i < npix; i++) {
        const Color c = px[i];
        words[i] = ((uint32_t)c.r << 24) | ((uint32_t)c.g << 16) |
                   ((uint32_t)c.b << 8) | (uint32_t)c.a;
        if (inspect_is_piece_color(&c)) {
            piece++;
            if (i / img.width >= img.height / 2) bottom++;
        }
    }
    qsort(words, (size_t)npix, sizeof(uint32_t), cmp_u32);
    int colors = npix > 0 ? 1 : 0;
    for (int i = 1; i < npix; i++)
        if (words[i] != words[i - 1]) colors++;
    free(words);
    printf("inspect: %dx%d colors=%d piece=%d bottom=%d\n",
           img.width, img.height, colors, piece, bottom);
    UnloadImage(img);
    return 0;
}

int main(void) {
    // Image comparison mode (screenshot test): CPU-only, no window needed.
    const char *diff_arg = getenv("TETRIS_DIFF");
    if (diff_arg) return run_image_diff(diff_arg);

    // Image inspection mode (F2 verification): CPU-only, no window needed.
    const char *inspect_arg = getenv("TETRIS_INSPECT");
    if (inspect_arg) return run_image_inspect(inspect_arg);

    // The one App instance for the whole run (roadmap item 9): zeroed, then
    // the pieces that need explicit setup (menu state, shift timers).
    App app;
    memset(&app, 0, sizeof(app));
    app.flow_state = FLOW_MENU;
    app.trace = getenv("TETRIS_TRACE") != NULL;   // CI smoke assertions
    flow_shift_init(&app.left_shift);
    flow_shift_init(&app.right_shift);

    // Settings load before the window is created: the saved geometry is an
    // input to the initial window size (roadmap item 14).
    settings_load(&app.settings);

    // Window size: the design resolution by default, then the saved geometry
    // if present, then the TETRIS_WINDOW=WxH test override (highest priority).
    // The window is resizable: the render targets follow the framebuffer size
    // and the 2D HUD scales by the HiDPI factor, so any size renders correctly.
    int win_w = SCREEN_W, win_h = SCREEN_H;
    const char *win_arg = getenv("TETRIS_WINDOW");
    if (win_arg) {
        int w = 0, h = 0;
        if (sscanf(win_arg, "%d x %d", &w, &h) == 2 && w > 0 && h > 0 && w <= 8192 && h <= 8192) {
            win_w = w;
            win_h = h;
        } else {
            printf("TETRIS_WINDOW: bad value \"%s\" -- using %dx%d\n", win_arg, win_w, win_h);
        }
    } else if (app.settings.win_w > 0 && app.settings.win_w <= 8192 &&
               app.settings.win_h > 0 && app.settings.win_h <= 8192) {
        win_w = app.settings.win_w;
        win_h = app.settings.win_h;
    }
    InitWindow(win_w, win_h, "Tetris 3D");
    set_window_icon();
    SetWindowMinSize(640, 360);   // below this the HUD gets cramped
    // Restore the saved window position (roadmap item 14). (0,0) counts as
    // "not saved": the window manager places the window itself then. The
    // saved position must lie on one of the connected monitors, else the
    // window could open off-screen.
    if ((app.settings.win_x != 0 || app.settings.win_y != 0) &&
        position_on_monitors(app.settings.win_x, app.settings.win_y))
        SetWindowPosition(app.settings.win_x, app.settings.win_y);
    SetTargetFPS(60);
    SetExitKey(KEY_ESCAPE);
    // Scripted screenshot mode (roadmap item 8): seed the RNG *before* the
    // background is generated so stars/particles are reproducible across runs.
    const char *shot_path = getenv("TETRIS_SHOT");
    if (shot_path) SetRandomSeed(0x5EEDu);
    render3d_init(&app.r3d);
    // Gradient/starfield: the gradient is a 1-px-wide texture stretched at draw
    // time, so it adapts to any window size; seed it at the current resolution.
    render3d_init_background(&app.r3d, GetRenderWidth(), GetRenderHeight());
    audio_init(&app.audio);
    // Respect the persisted music preference (roadmap item 14): audio_init
    // starts playback, so this pauses it when the saved setting says off
    // (idempotent no-op when it says on).
    audio_music_set(&app.audio, app.settings.music_on);
    // audio_init defaults the master volume to 0.7; apply the saved one.
    SetMasterVolume(app.settings.volume);
    scores_load(&app.scores);
    app.glow_off = (getenv("NOGLOW") != NULL);   // hoisted: was re-read every frame
    // Optional graceful self-exit for smoke tests / coverage runs: close the
    // window after N seconds. A clean exit also flushes gcov coverage data
    // (a killed process would not).
    const char *exit_after = getenv("TETRIS_EXIT_AFTER");
    float exit_at = exit_after ? (float)atof(exit_after) : 0.0f;

    // Post-processing: render the scene full-res, blur a quarter-res copy of it,
    // then composite the scene with the glow additively. The targets follow the
    // window framebuffer size (roadmap item 13).
    View view;
    memset(&view, 0, sizeof(view));
    view_init(&view);

    Camera3D camera = render3d_make_camera();
    Game game;
    game_init(&game, game_seed());
    app.seen_serial = game.lock_serial;

    int shot_rc = 0;
    if (shot_path) {
        shot_rc = run_shot_mode(&app, &game, shot_path, &view);
    } else {
        while (!WindowShouldClose()) {
            float dt = GetFrameTime();
            if (dt > 0.1f) dt = 0.1f;   // clamp after alt-tab / lag spikes
            float time = (float)GetTime();   // explicit: GetTime() returns double (MSVC C4244)
            if (exit_at > 0.0f && time >= exit_at) break;
            // Recreate the render targets if the window (or its HiDPI scale)
            // changed size since the last frame.
            view_update(&view, GetRenderWidth(), GetRenderHeight());
            audio_update(&app.audio);

            handle_input(&app, &game, dt);
            if (app.flow_state == FLOW_PLAY) game_update(&game, dt);

            consume_lock_event(&app, &game);
            if (game.game_over && !app.was_over) {
                audio_music_stop(&app.audio);
                audio_game_over(&app.audio);
                app.placement = scores_record(&app.scores, game.score);
                app.save_ok = scores_last_save_ok(&app.scores);
                char buf[64];
                snprintf(buf, sizeof(buf), "trace: gameover score=%d\n", game.score);
                trace_event(&app, buf);
            }
            app.was_over = game.game_over;
            if (app.flash > 0.0f) {
                app.flash -= dt * 1.6f;
                if (app.flash < 0.0f) app.flash = 0.0f;
            }
            if (app.toast_timer > 0.0f) app.toast_timer -= dt;
            if (!game.paused) render3d_update_particles(&app.r3d, dt);
            camera = render3d_camera(&app.r3d, dt);
            render_composite(&app, &game, time, app.flow_state == FLOW_MENU,
                             &view, camera);
            // Deferred F2 capture: after EndDrawing the frame just drawn is
            // the front buffer, so the screenshot shows exactly this frame.
            if (app.shot_pending) {
                app.shot_pending = false;
                take_screenshot(&app);
            }
        }
    }

    // Persist window geometry on a normal exit (roadmap item 14). Shot mode
    // keeps its fixed test geometry; quitting while fullscreen would save the
    // fullscreen size as the windowed size, so skip the save then (the last
    // windowed geometry stays on disk).
    if (!shot_path && !IsWindowFullscreen()) {
        app.settings.win_w = GetScreenWidth();
        app.settings.win_h = GetScreenHeight();
        Vector2 pos = GetWindowPosition();
        app.settings.win_x = (int)pos.x;
        app.settings.win_y = (int)pos.y;
        settings_save(&app.settings);
    }

    audio_shutdown(&app.audio);
    view_unload(&view);
    render3d_unload_background(&app.r3d);
    CloseWindow();
    return shot_rc;
}
