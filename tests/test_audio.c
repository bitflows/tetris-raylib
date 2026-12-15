// Unit tests for the audio module. Headless-safe by design: CI runners
// usually have no audio device, which exercises the degraded path (every
// entry point a safe no-op -- regression cover for the NULL-stream crashes
// found in review). On a machine with audio, the synthesized song must have
// real content. Either way the whole lifecycle must not crash.
#include "audio.h"
#include <stdio.h>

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

int main(void) {
    printf("Running audio tests...\n");
    audio_init();

    // Device present -> the song must really synthesize; no device -> the
    // degraded path must load nothing. Accepting 0 frames unconditionally
    // would let a silent synthesis failure pass (review #4 coverage note).
    bool ready = audio_device_ready();
    int frames = audio_music_frames();
    if (ready) CHECK(frames > 10000);
    else       CHECK(frames == 0);

    // Every entry point must be safe in both states (no NULL derefs).
    audio_move();
    audio_rotate();
    audio_lock();
    audio_drop();
    audio_clear(0);       // clamped up to 1
    audio_clear(4);
    audio_clear(9);       // clamped down to 4
    audio_game_over();
    audio_toggle_music();
    audio_toggle_music();
    audio_music_stop();
    audio_music_resume();
    audio_music_resume(); // already playing -> no-op
    audio_update();
    audio_update();
    audio_shutdown();
    audio_shutdown();     // idempotent

    printf("audio tests run: %d, failed: %d\n", g_run, g_failed);
    return g_failed ? 1 : 0;
}
