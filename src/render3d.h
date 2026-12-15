#ifndef TETRIS_RENDER3D_H
#define TETRIS_RENDER3D_H

#include "raylib.h"
#include "game.h"
#include "tetromino.h"

// Classic tetromino color for a piece type (shared by 3D scene and 2D HUD).
Color tetromino_color(TetrominoType type);

// A perspective camera that frames the whole board. Pure: no state.
Camera3D render3d_make_camera(void);

// ----- renderer state context (roadmap item 9) ------------------------------
// The locked-cell mesh cache, the background starfield/gradient, the particle
// system and the camera-shake energy live in a Render3D context passed into
// every function instead of file-level globals: callers own the state and
// tests can hold independent instances. Zero-init ({ 0 }) is not quite enough
// -- locked_serial must start at -1 to force the first mesh build -- so call
// render3d_init() once on a fresh context.
#define RENDER3D_STAR_COUNT    140
#define RENDER3D_MAX_PARTICLES 320

typedef struct {
    float x, y;      // position as a screen fraction (0..1)
    float size;      // pixel size
    float phase;     // twinkle phase offset
    float speed;     // twinkle speed
    float alpha;     // base brightness
} Render3DStar;

typedef struct {
    Vector3 pos;
    Vector3 vel;
    Color color;
    float size;
    float life;
    float max_life;
    bool active;
} Render3DParticle;

typedef struct {
    // Locked-board mesh cache (rebuilt when lock_serial changes).
    Mesh locked_mesh;
    Material locked_material;
    int locked_serial;              // -1 = rebuild needed
    bool locked_mesh_loaded;
    bool locked_material_loaded;
    // Background: gradient texture + starfield.
    Render3DStar stars[RENDER3D_STAR_COUNT];
    Texture2D bg_gradient;
    // Effects: particle bursts + camera shake.
    Render3DParticle particles[RENDER3D_MAX_PARTICLES];
    int particle_cursor;
    float shake_energy;
} Render3D;

void render3d_init(Render3D *r);    // fresh context: zeroed, mesh rebuild forced

// Draws the tray, locked cells, ghost piece, and the current piece.
// Call between BeginMode3D(camera) and EndMode3D().
void render3d_draw_playfield(Render3D *r, const Game *g);

// Background: a vertical gradient plus an animated, twinkling starfield.
// Initialize once after the window exists, draw each frame, unload on exit.
void render3d_init_background(Render3D *r, int screenW, int screenH);
void render3d_draw_background(Render3D *r, int screenW, int screenH, float time);
void render3d_unload_background(Render3D *r);

// Effects: particle bursts and camera shake (presentation only).
void render3d_shake(Render3D *r, float amount);                   // add shake energy (decays over time)
Camera3D render3d_camera(Render3D *r, float dt);                  // camera with the current shake offset
void render3d_emit_line_burst(Render3D *r, int row, Color color); // particles across a cleared row
void render3d_update_particles(Render3D *r, float dt);
void render3d_draw_particles(Render3D *r);                        // call inside BeginMode3D/EndMode3D
void render3d_reset_fx(Render3D *r);

#endif // TETRIS_RENDER3D_H