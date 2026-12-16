// Unit tests for the app-flow module (roadmap item 5): the pure logic
// extracted from main.c -- DAS/ARR auto-shift timing, the menu -> play ->
// game-over flow, the pause/music rules, and the raw-input mapping (incl.
// gamepad Start and Alt+Enter). No raylib, no window.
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

// Input mapping (review round 3): the raw -> action rules that once broke,
// asserted without a window or a controller. Gamepad Start and Alt+Enter are
// the two regressions this pins down.
static void test_input_mapping(void) {
    InputRaw k = { 0 };
    InputMapped m;
    FlowActions a;

    // Plain Enter / Space start the game; neither is fullscreen.
    k.enter = true;
    m = input_map(&k);
    CHECK(m.start == true && m.fullscreen == false);
    k = (InputRaw){ 0 }; k.space = true;
    m = input_map(&k);
    CHECK(m.start == true);

    // Alt+Enter: fullscreen only -- it must NOT start the game (the menu
    // regression: one press used to both toggle fullscreen and start).
    k = (InputRaw){ 0 }; k.enter = true; k.alt = true;
    m = input_map(&k);
    CHECK(m.fullscreen == true);
    CHECK(m.start == false);
    // F11: fullscreen without starting.
    k = (InputRaw){ 0 }; k.f11 = true;
    m = input_map(&k);
    CHECK(m.fullscreen == true && m.start == false);

    // Gamepad Start alone fills the start, pause AND restart slots; flow.c
    // picks the right one per state. The restart slot is the regression:
    // without it a controller could never restart after game over.
    k = (InputRaw){ 0 }; k.pad_start = true;
    m = input_map(&k);
    CHECK(m.start == true && m.pause == true && m.restart == true);
    a = flow_actions(FLOW_PLAY, true, false, m.start, m.restart, m.pause, m.music);
    CHECK(a.start_game == true);           // Start restarts after game over
    a = flow_actions(FLOW_PLAY, false, false, m.start, m.restart, m.pause, m.music);
    CHECK(a.toggled_pause == true);        // Start pauses while playing
    a = flow_actions(FLOW_MENU, false, false, m.start, m.restart, m.pause, m.music);
    CHECK(a.start_game == true);           // Start begins the game from the menu

    // Volume keys pass through as intents.
    k = (InputRaw){ 0 }; k.vol_up = true;
    m = input_map(&k);
    CHECK(m.vol_up == true && m.vol_down == false);
    k = (InputRaw){ 0 }; k.vol_down = true;
    m = input_map(&k);
    CHECK(m.vol_down == true && m.vol_up == false);

    // No input: nothing fires at all.
    k = (InputRaw){ 0 };
    m = input_map(&k);
    CHECK(m.fullscreen == false && m.start == false && m.restart == false);
    CHECK(m.pause == false && m.music == false);
    CHECK(m.vol_up == false && m.vol_down == false);
}

int main(void) {
    printf("Running flow tests...\n");
    test_shift_timing();
    test_flow_actions();
    test_input_mapping();
    printf("flow tests run: %d, failed: %d\n", g_run, g_failed);
    return g_failed ? 1 : 0;
}