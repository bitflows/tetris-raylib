#ifndef TETRIS_RENDER3D_H
#define TETRIS_RENDER3D_H

#include "raylib.h"
#include "game.h"
#include "tetromino.h"

// Classic tetromino color for a piece type (shared by 3D scene and 2D HUD).
Color tetromino_color(TetrominoType type);

// A perspective camera that frames the whole board.
Camera3D render3d_make_camera(void);

// Draws the tray, locked cells, ghost piece, and the current piece.
// Call between BeginMode3D(camera) and EndMode3D().
void render3d_draw_playfield(const Game *g);

// Background: a vertical gradient plus an animated, twinkling starfield.
// Initialize once after the window exists, draw each frame, unload on exit.
void render3d_init_background(int screenW, int screenH);
void render3d_draw_background(int screenW, int screenH, float time);
void render3d_unload_background(void);

// Effects: particle bursts and camera shake (presentation only).
void render3d_shake(float amount);                   // add shake energy (decays over time)
Camera3D render3d_camera(float dt);                  // camera with the current shake offset
void render3d_emit_line_burst(int row, Color color); // particles across a cleared row
void render3d_update_particles(float dt);
void render3d_draw_particles(void);                  // call inside BeginMode3D/EndMode3D
void render3d_reset_fx(void);

#endif // TETRIS_RENDER3D_H
