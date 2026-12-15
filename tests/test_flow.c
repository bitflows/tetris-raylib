// Unit tests for the app-flow module (roadmap item 5): the pure logic
// extracted from main.c -- DAS/ARR auto-shift timing, the menu -> play ->
// game-over flow, and the pause/music rules. No raylib, no window.
#include <stdio.h>
#include "flow.h"

static int g_run = 0;
static int g_failed = 0;

#define CHECK(cond) \
    do { \
        g_run++; \
        if (!(cond)) { \
            g_failed++; \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

// DAS/ARR timing: press fires immediately, the first repeat waits for DAS,
// later repeats run at the faster ARR rate, and release resets everything.
// dt values keep every comparison unambiguous (margins >> float error).
static void test_shift_timing(void) {
    FlowShift s;
    flow_shift_init(&s);
    CHECK(s.held == false);
    CHECK(s.next == FLOW_DAS);

    // Fresh press fires immediately ...
    CHECK(flow_shift_step(&s, true, 0.05f) == true);
    CHECK(s.held == true);
    // ... then nothing until DAS (0.16 s) has elapsed: 0.05/0.10/0.15 < DAS.
    CHECK(flow_shift_step(&s, true, 0.05f) == false);
    CHECK(flow_shift_step(&s, true, 0.05f) == false);
    CHECK(flow_shift_step(&s, true, 0.05f) == false);
    // 0.20 >= DAS: first repeat fires and switches the rate to ARR.
    CHECK(flow_shift_step(&s, true, 0.05f) == true);
    // ARR (0.045 s) repeats: 0.02/0.04 < ARR, then 0.06 >= ARR fires.
    CHECK(flow_shift_step(&s, true, 0.02f) == false);
    CHECK(flow_shift_step(&s, true, 0.02f) == false);
    CHECK(flow_shift_step(&s, true, 0.02f) == true);
    // Holding keeps repeating at ARR ...
    CHECK(flow_shift_step(&s, true, 0.02f) == false);
    CHECK(flow_shift_step(&s, true, 0.02f) == false);
    CHECK(flow_shift_step(&s, true, 0.02f) == true);

    // ... and releasing resets the state for the next press.
    CHECK(flow_shift_step(&s, false, 0.05f) == false);
    CHECK(s.held == false);
    CHECK(s.timer == 0.0f);
    CHECK(s.next == FLOW_DAS);
    CHECK(flow_shift_step(&s, true, 0.05f) == true);   // fires immediately again
}

// The menu -> play -> game-over flow plus the pause/music rules.
static void test_flow_actions(void) {
    FlowActions a;

    // Menu: Enter/Space starts the game; M toggles music; nothing else.
    a = flow_actions(FLOW_MENU, false, false, true, false, false, false);
    CHECK(a.start_game == true);
    CHECK(a.toggled_pause == false);
    CHECK(a.music_stop == false && a.music_resume == false && a.music_toggle == false);
    a = flow_actions(FLOW_MENU, false, false, false, true, true, true);
    CHECK(a.start_game == false);          // R and P do nothing in the menu
    CHECK(a.toggled_pause == false);
    CHECK(a.music_toggle == true);         // M toggles music in the menu

    // Game over: only R restarts; everything else is ignored.
    a = flow_actions(FLOW_PLAY, true, false, true, true, true, true);
    CHECK(a.start_game == true);           // R restarts ...
    CHECK(a.toggled_pause == false);       // ... Enter/Space/P/M do nothing
    CHECK(a.music_stop == false && a.music_resume == false && a.music_toggle == false);
    a = flow_actions(FLOW_PLAY, true, false, true, false, false, false);
    CHECK(a.start_game == false);          // Enter/Space ignored when game over

    // Playing: P toggles pause and drives the music with it.
    a = flow_actions(FLOW_PLAY, false, false, false, false, true, false);
    CHECK(a.toggled_pause == true);
    CHECK(a.music_stop == true);           // pausing stops the music
    CHECK(a.music_resume == false);
    a = flow_actions(FLOW_PLAY, false, true, false, false, true, false);
    CHECK(a.toggled_pause == true);
    CHECK(a.music_resume == true);         // unpausing resumes the music
    CHECK(a.music_stop == false);

    // M toggles music while playing unpaused ...
    a = flow_actions(FLOW_PLAY, false, false, false, false, false, true);
    CHECK(a.toggled_pause == false);
    CHECK(a.music_toggle == true);
    // ... but is swallowed while paused ...
    a = flow_actions(FLOW_PLAY, false, true, false, false, false, true);
    CHECK(a.music_toggle == false);
    // ... is allowed in the same frame that unpauses (P then M), ...
    a = flow_actions(FLOW_PLAY, false, true, false, false, true, true);
    CHECK(a.toggled_pause == true);
    CHECK(a.music_resume == true);
    CHECK(a.music_toggle == true);
    // ... and is swallowed in the same frame that pauses.
    a = flow_actions(FLOW_PLAY, false, false, false, false, true, true);
    CHECK(a.toggled_pause == true);
    CHECK(a.music_stop == true);
    CHECK(a.music_toggle == false);
}

int main(void) {
    printf("Running flow tests...\n");
    test_shift_timing();
    test_flow_actions();
    printf("flow tests run: %d, failed: %d\n", g_run, g_failed);
    return g_failed ? 1 : 0;
}