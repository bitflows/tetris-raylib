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

// Roadmap item 6: exercise the synthesis code directly, with no audio device.
// audio_song_stats() runs the exact synth_song() path audio_init(&audio) uses and
// reports the song's properties, so song length, the soft-clip ceiling and the
// loop fade are all verified headlessly (this is the coverage the lifecycle
// smoke alone could not give).
static void test_song_synthesis(void) {
    int frames = 0;
    float peak = 0.0f, tail = 0.0f, last = 0.0f;
    CHECK(audio_song_stats(&frames, &peak, &tail, &last) == true);

    // Song length: derived from the melody data (~20.5 s at 22050 Hz). Range
    // rather than an exact constant -- the length is a float product and the
    // last ulp can differ across compilers; the exact value is pinned by the
    // device-present consistency check below (stream frames == synth frames).
    CHECK(frames >= 19 * 22050 && frames <= 22 * 22050);

    // Determinism: synthesizing twice yields the same length (drum noise
    // varies with rand(), the arrangement structure must not).
    int frames2 = 0;
    CHECK(audio_song_stats(&frames2, NULL, NULL, NULL) == true);
    CHECK(frames2 == frames);

    // No clipping: the soft clip holds every sample within [-1, 1], and the
    // mix is loud enough to be audible (peak well above silence).
    CHECK(peak <= 1.0f);
    CHECK(peak > 0.5f);

    // Loop fade: the final fade-out window is much quieter than the song's
    // peak, and the very last sample has faded to (near) silence so the loop
    // seam never clicks.
    CHECK(tail < peak * 0.5f);
    CHECK(last < 0.02f);
}

int main(void) {
    printf("Running audio tests...\n");
    test_song_synthesis();

    // The audio state lives in a context (roadmap item 9): the test owns it.
    Audio audio = { 0 };
    audio_init(&audio);

    // Device present -> the loaded stream must carry exactly the synthesized
    // song; no device -> the degraded path must load nothing. Accepting any
    // positive count would let a truncated stream pass (review #4 note).
    bool ready = audio_device_ready(&audio);
    int frames = audio_music_frames(&audio);
    if (ready) {
        int synth = 0;
        CHECK(audio_song_stats(&synth, NULL, NULL, NULL) == true);
        CHECK(frames == synth);
    } else {
        CHECK(frames == 0);
    }

    // Every entry point must be safe in both states (no NULL derefs).
    audio_move(&audio);
    audio_rotate(&audio);
    audio_lock(&audio);
    audio_drop(&audio);
    audio_clear(&audio, 0);       // clamped up to 1
    audio_clear(&audio, 4);
    audio_clear(&audio, 9);       // clamped down to 4
    audio_game_over(&audio);
    audio_toggle_music(&audio);
    audio_toggle_music(&audio);
    audio_music_stop(&audio);
    audio_music_resume(&audio);
    audio_music_resume(&audio); // already playing -> no-op
    audio_update(&audio);
    audio_update(&audio);
    audio_shutdown(&audio);
    audio_shutdown(&audio);     // idempotent

    printf("audio tests run: %d, failed: %d\n", g_run, g_failed);
    return g_failed ? 1 : 0;
}
