#ifndef TETRIS_FLOW_H
#define TETRIS_FLOW_H

#include <stdbool.h>

// App-flow logic extracted from main.c so it is unit-testable without a
// window (roadmap item 5): the menu -> play -> game-over state flow, the
// pause rules, the music rules, and DAS/ARR auto-shift timing. Pure C: no
// raylib, no side effects -- main.c applies the returned decisions.

typedef enum { FLOW_MENU, FLOW_PLAY } FlowState;

// ----- DAS/ARR auto-shift (held-key horizontal repeat) -----
// Pure timing state for one direction. The caller applies the move (and its
// sound) when flow_shift_step() returns true.
typedef struct { bool held; float timer; float next; } FlowShift;

#define FLOW_DAS 0.16f    // delay before auto-repeat starts (seconds)
#define FLOW_ARR 0.045f   // auto-repeat interval once started (seconds)

void flow_shift_init(FlowShift *s);
// Update one frame of auto-shift timing. Returns true when a move step should
// fire: the first frame the key is held fires immediately, then repeats once
// after FLOW_DAS, then every FLOW_ARR. Releasing resets the state.
bool flow_shift_step(FlowShift *s, bool down, float dt);

// ----- menu / play / game-over flow, pause and music rules -----
typedef struct {
    bool start_game;     // (re)start: menu Enter/Space, or R when game over
    bool toggled_pause;  // P pressed while playing (not game over)
    bool music_stop;     // pausing stops the music
    bool music_resume;   // unpausing resumes the music
    bool music_toggle;   // M pressed where the music rules allow it
} FlowActions;

// Pure decision function: current status + which keys were pressed this frame
// -> the actions to apply. Rules (identical to the old inline main.c logic):
// - menu: Enter/Space starts the game; M toggles music.
// - game over: only R restarts (music already stopped on death).
// - playing: P toggles pause, stopping/resuming music accordingly; M toggles
//   music only when the game is not paused after this frame's pause handling
//   (pausing swallows M, unpausing lets it through).
FlowActions flow_actions(FlowState state, bool game_over, bool paused,
                         bool enter_or_space, bool r_key,
                         bool pause_key, bool music_key);

// ----- input mapping: raw input states -> actions -----
// The mapping layer between raw keyboard/gamepad polling and the flow rules,
// extracted so the mappings that once broke are unit-testable without a
// window or a controller (CI has no gamepad): gamepad Start not restarting
// after game over, and Alt+Enter also starting the game from the menu.
typedef struct {
    bool enter, space, r_key, p_key, m_key;   // keyboard actions
    bool f11, alt;                            // fullscreen combo members
    bool vol_up, vol_down;                    // volume keys
    bool pad_start;                           // gamepad Start button
} InputRaw;

typedef struct {
    bool fullscreen;                          // F11 or Alt+Enter
    bool start, restart, pause, music;        // flow intents (flow.c picks
                                              // the right one per state)
    bool vol_up, vol_down;                    // volume intents
} InputMapped;

// Pure mapping; see the unit tests in test_flow.c for the asserted rules.
InputMapped input_map(const InputRaw *k);

#endif // TETRIS_FLOW_H