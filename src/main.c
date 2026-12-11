#include "raylib.h"

// Minimal scaffold: opens a window so we can verify the toolchain builds,
// links, and runs on this platform before adding any game logic.
int main(void)
{
    const int screenWidth = 960;
    const int screenHeight = 540;

    InitWindow(screenWidth, screenHeight, "Tetris 3D - scaffold");
    SetTargetFPS(60);

    while (!WindowShouldClose())
    {
        BeginDrawing();
            ClearBackground((Color){ 20, 22, 34, 255 });
            DrawText("Tetris 3D - scaffold OK", 250, 250, 20, RAYWHITE);
            DrawText("Close the window or press ESC to exit", 220, 290, 16, LIGHTGRAY);
        EndDrawing();
    }

    CloseWindow();
    return 0;
}