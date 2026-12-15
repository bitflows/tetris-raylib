#include "flow.h"

void flow_shift_init(FlowShift *s) {
    s->held = false;
    s->timer = 0.0f;
    s->next = FLOW_DAS;
}

bool flow_shift_step(FlowShift *s, bool down, float dt) {
    if (!down) {
        s->held = false;
        s->timer = 0.0f;
        s->next = FLOW_DAS;
        return false;
    }
    if (!s->held) {
        // Fresh press: move immediately, arm the DAS delay.
        s->held = true;
        s->timer = 0.0f;
        s->next = FLOW_DAS;
        return true;
    }
    s->timer += dt;
    if (s->timer >= s->next) {
        s->next = FLOW_ARR;   // subsequent repeats use the faster ARR rate
        s->timer = 0.0f;
        return true;
    }
    return false;
}

FlowActions flow_actions(FlowState state, bool game_over, bool paused,
                         bool enter_or_space, bool r_key,
                         bool pause_key, bool music_key) {
    FlowActions a = { false, false, false, false, false };
    if (state == FLOW_MENU) {
        a.start_game = enter_or_space;
        a.music_toggle = music_key;
        return a;
    }
    if (game_over) {
        a.start_game = r_key;
        return a;
    }
    // Playing, not game over: pause handling first ...
    if (pause_key) {
        a.toggled_pause = true;
        if (paused) a.music_resume = true;   // unpausing resumes music
        else        a.music_stop = true;     // pausing stops music
    }
    // ... then the music toggle, allowed only when the game is not paused
    // after this frame's pause handling (mirrors the old early-return order).
    bool paused_after = paused ^ pause_key;
    if (music_key && !paused_after) a.music_toggle = true;
    return a;
}