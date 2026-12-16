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

InputMapped input_map(const InputRaw *k) {
    InputMapped m = { false };
    m.fullscreen = k->f11 || (k->enter && k->alt);
    // Enter counts as start only without Alt: Alt+Enter is the fullscreen
    // combo, and it used to start the game from the menu in the same frame.
    m.start = (k->enter && !k->alt) || k->space || k->pad_start;
    // Gamepad Start also feeds the restart slot: flow.c accepts only restart
    // in the game-over state, so without this a controller could never
    // restart after game over.
    m.restart = k->r_key || k->pad_start;
    m.pause = k->p_key || k->pad_start;
    m.music = k->m_key;
    m.vol_up = k->vol_up;
    m.vol_down = k->vol_down;
    return m;
}