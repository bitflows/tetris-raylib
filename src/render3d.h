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

#endif // TETRIS_RENDER3D_H