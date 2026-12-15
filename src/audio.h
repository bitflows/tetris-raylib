#ifndef TETRIS_AUDIO_H
#define TETRIS_AUDIO_H

#include <stdbool.h>

// Procedural audio: every sound effect and the music are synthesized at
// startup, so the game ships without any audio asset files (self-contained
// cross-platform build). The music is a full ~20 s arrangement of the
// Korobeiniki tune (lead + bass + drums). All functions are safe no-ops
// when no audio device is available (e.g. headless / CI).

void audio_init(void);       // init device, synthesize SFX + music, start playback
void audio_shutdown(void);
void audio_update(void);     // pump the music stream (call once per frame)
int audio_music_frames(void); // synthesized music length in frames (0 = none; test seam)
bool audio_device_ready(void); // whether the audio device initialized (test seam)
// Synthesize the song directly (device-free) and report sample count, peak
// amplitude, loop-fade tail amplitude and final sample; false only on malloc
// failure.
bool audio_song_stats(int *frames, float *peak, float *tail_peak, float *last_sample);

// One-shot sound effects.
void audio_move(void);
void audio_rotate(void);
void audio_lock(void);
void audio_drop(void);
void audio_clear(int lines); // rising chime, pitched by the number of lines
void audio_game_over(void);

// Music control (M key / pause / game-over transitions).
void audio_toggle_music(void);
void audio_music_stop(void);
void audio_music_resume(void);

#endif // TETRIS_AUDIO_H
