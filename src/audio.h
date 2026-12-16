#ifndef TETRIS_AUDIO_H
#define TETRIS_AUDIO_H

#include <stdbool.h>
#include "raylib.h"

// Procedural audio: every sound effect and the music are synthesized at
// startup, so the game ships without any audio asset files (self-contained
// cross-platform build). The music is a full ~20 s arrangement of the
// Korobeiniki tune (lead + bass + drums). All functions are safe no-ops
// when no audio device is available (e.g. headless / CI).
//
// State lives in an Audio context passed into every function (roadmap item
// 9) instead of file-level globals: callers own the device/sound/stream
// state and tests can run independent instances.

typedef struct {
    bool ready;           // audio device initialized
    bool music_on;        // music preference (M key)
    bool music_playing;   // music stream currently playing
    bool music_ok;        // a valid music stream was loaded
    Sound snd_move, snd_rotate, snd_lock, snd_drop, snd_clear, snd_over;
    Music music;
    // WAV buffer backing the music stream. LoadMusicStreamFromMemory reads
    // it lazily while streaming, so it must stay alive until unload.
    unsigned char *music_wav;
    int music_wav_size;
} Audio;

void audio_init(Audio *a);        // init device, synthesize SFX + music, start playback
void audio_shutdown(Audio *a);
void audio_update(Audio *a);      // pump the music stream (call once per frame)
int audio_music_frames(const Audio *a); // synthesized music length in frames (0 = none; test seam)
bool audio_device_ready(const Audio *a); // whether the audio device initialized (test seam)
// Synthesize the song directly (device-free) and report sample count, peak
// amplitude, loop-fade tail amplitude and final sample; false only on malloc
// failure.
bool audio_song_stats(int *frames, float *peak, float *tail_peak, float *last_sample);

// One-shot sound effects.
void audio_move(Audio *a);
void audio_rotate(Audio *a);
void audio_lock(Audio *a);
void audio_drop(Audio *a);
void audio_clear(Audio *a, int lines); // rising chime, pitched by the number of lines
void audio_game_over(Audio *a);

// Music control (M key / pause / game-over transitions).
// Set the music preference explicitly (callers persist it across sessions):
// pauses or resumes the stream accordingly. With no device/stream available
// the preference is still recorded, so it survives to the next run.
void audio_music_set(Audio *a, bool on);
void audio_toggle_music(Audio *a);   // flip the preference
void audio_music_stop(Audio *a);
void audio_music_resume(Audio *a);

#endif // TETRIS_AUDIO_H