#include "audio.h"
#include "raylib.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SR 22050   // synthesis sample rate (Hz), mono, 16-bit

static bool ready = false;
static bool music_on = true;
static bool music_playing = false;
static bool music_ok = false;   // whether a valid music stream was loaded

static Sound snd_move, snd_rotate, snd_lock, snd_drop, snd_clear, snd_over;
static Music music = { 0 };
// WAV buffer backing the music stream. LoadMusicStreamFromMemory reads it
// lazily while streaming, so it must stay alive until the music is unloaded.
static unsigned char *music_wav = NULL;
static int music_wav_size = 0;

// ---------------------------------------------------------------- helpers --
static float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static float note_hz(int midi) {
    return 440.0f * powf(2.0f, (midi - 69) / 12.0f);
}

static short *pcm_alloc(int n) {
    return (short *)malloc((size_t)n * sizeof(short));
}

// Convert mono 16-bit PCM into a raylib Sound. LoadSoundFromWave copies the
// data, so the wave buffer is freed right after loading.
static Sound pcm_to_sound(short *pcm, int n) {
    if (!pcm) return (Sound){ 0 };
    Wave w = { 0 };
    w.frameCount = (unsigned int)n;
    w.sampleRate = SR;
    w.sampleSize = 16;
    w.channels = 1;
    w.data = pcm;
    Sound s = LoadSoundFromWave(w);
    free(pcm);
    return s;
}

static void put16(unsigned char *p, int v) {
    p[0] = (unsigned char)(v & 0xFF);
    p[1] = (unsigned char)((v >> 8) & 0xFF);
}

static void put32(unsigned char *p, int v) {
    p[0] = (unsigned char)(v & 0xFF);
    p[1] = (unsigned char)((v >> 8) & 0xFF);
    p[2] = (unsigned char)((v >> 16) & 0xFF);
    p[3] = (unsigned char)((v >> 24) & 0xFF);
}

// Encode mono 16-bit PCM as an in-memory RIFF/WAVE file.
static unsigned char *wav_encode(const short *pcm, int n, int *out_size) {
    int data = n * 2;
    unsigned char *w = (unsigned char *)malloc(44 + (size_t)data);
    if (!w) return NULL;
    memcpy(w, "RIFF", 4);
    put32(w + 4, 36 + data);
    memcpy(w + 8, "WAVE", 4);
    memcpy(w + 12, "fmt ", 4);
    put32(w + 16, 16);
    put16(w + 20, 1);               // PCM
    put16(w + 22, 1);               // mono
    put32(w + 24, SR);
    put32(w + 28, SR * 2);          // byte rate
    put16(w + 32, 2);               // block align
    put16(w + 34, 16);              // bits per sample
    memcpy(w + 36, "data", 4);
    put32(w + 40, data);
    memcpy(w + 44, pcm, (size_t)data);
    *out_size = 44 + data;
    return w;
}

// ----------------------------------------------------------- sound effects --
// Square-wave blip with a quadratic decay (movement / rotation).
static Sound make_blip(float dur, float freq, float vol) {
    int n = (int)(dur * SR);
    short *pcm = pcm_alloc(n);
    if (!pcm) return (Sound){ 0 };
    for (int i = 0; i < n; i++) {
        float k = (float)i / (float)n;
        float t = (float)i / SR;
        float env = (1.0f - k) * (1.0f - k);
        float attack = (k < 0.04f) ? (k / 0.04f) : 1.0f;
        float s = (sinf(2.0f * PI * freq * t) >= 0.0f) ? 1.0f : -1.0f;
        pcm[i] = (short)(clampf(s * env * attack * vol, -1.0f, 1.0f) * 32767.0f);
    }
    return pcm_to_sound(pcm, n);
}

// Low thump with a noise click (piece lock).
static Sound make_lock(void) {
    float dur = 0.10f;
    int n = (int)(dur * SR);
    short *pcm = pcm_alloc(n);
    if (!pcm) return (Sound){ 0 };
    float phase = 0.0f;
    for (int i = 0; i < n; i++) {
        float k = (float)i / (float)n;
        float f = 150.0f - 80.0f * k;
        phase += 2.0f * PI * f / SR;
        float env = (1.0f - k) * (1.0f - k);
        float noise = ((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f;
        float click = (k < 0.10f) ? noise * 0.6f : 0.0f;
        float s = sinf(phase) * env * 0.85f + click * env;
        pcm[i] = (short)(clampf(s, -1.0f, 1.0f) * 32767.0f);
    }
    return pcm_to_sound(pcm, n);
}

// Descending noise whoosh (hard drop).
static Sound make_drop(void) {
    float dur = 0.12f;
    int n = (int)(dur * SR);
    short *pcm = pcm_alloc(n);
    if (!pcm) return (Sound){ 0 };
    float phase = 0.0f;
    for (int i = 0; i < n; i++) {
        float k = (float)i / (float)n;
        float f = 240.0f - 180.0f * k;
        phase += 2.0f * PI * f / SR;
        float env = (1.0f - k) * (1.0f - k);
        float noise = ((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f;
        float s = noise * env * 0.30f + sinf(phase) * env * 0.35f;
        pcm[i] = (short)(clampf(s, -1.0f, 1.0f) * 32767.0f);
    }
    return pcm_to_sound(pcm, n);
}

// Rising arpeggio chime: C5-E5-G5-C6, mixed into a float buffer so overlapping
// notes stay clean. Pitched at runtime by the number of cleared lines.
static Sound make_clear(void) {
    static const int notes[4] = { 72, 76, 79, 84 };   // C5 E5 G5 C6
    float note_dur = 0.075f;
    int n = (int)((note_dur * 4 + 0.15f) * SR);
    float *buf = (float *)malloc((size_t)n * sizeof(float));
    if (!buf) return (Sound){ 0 };
    memset(buf, 0, (size_t)n * sizeof(float));
    for (int j = 0; j < 4; j++) {
        int start = (int)(j * note_dur * SR);
        int len = (int)(note_dur * 1.35f * SR);       // slight overlap -> legato
        if (start + len > n) len = n - start;
        float freq = note_hz(notes[j]);
        float phase = 0.0f;
        for (int i = 0; i < len; i++) {
            float k = (float)i / (float)len;
            float attack = (k < 0.08f) ? (k / 0.08f) : 1.0f;
            float env = 1.0f - k;
            float sq = (sinf(phase) >= 0.0f) ? 0.3f : -0.3f;
            buf[start + i] += (sinf(phase) * 0.7f + sq) * env * attack * 0.5f;
            phase += 2.0f * PI * freq / SR;
        }
    }
    short *pcm = pcm_alloc(n);
    if (!pcm) { free(buf); return (Sound){ 0 }; }
    for (int i = 0; i < n; i++)
        pcm[i] = (short)(clampf(buf[i], -1.0f, 1.0f) * 32767.0f);
    free(buf);
    return pcm_to_sound(pcm, n);
}

// Descending square sweep (game over).
static Sound make_game_over(void) {
    float dur = 0.60f;
    int n = (int)(dur * SR);
    short *pcm = pcm_alloc(n);
    if (!pcm) return (Sound){ 0 };
    float phase = 0.0f;
    for (int i = 0; i < n; i++) {
        float k = (float)i / (float)n;
        float f = 330.0f - 260.0f * k;
        phase += 2.0f * PI * f / SR;
        float env = 1.0f - k;
        float sq = (sinf(phase) >= 0.0f) ? 0.4f : -0.4f;
        float s = sq * env + sinf(phase * 0.5f) * env * 0.25f;
        pcm[i] = (short)(clampf(s, -1.0f, 1.0f) * 32767.0f);
    }
    return pcm_to_sound(pcm, n);
}

// ------------------------------------------------------------------ music --
// Korobeiniki-style melody (public-domain folk tune) in E minor: square lead
// + sine bass eighths, encoded to WAV in memory and streamed on loop.
static const struct MelodyNote { int midi; float beats; } MELODY[] = {
    { 76, 1 }, { 71, 0.5f }, { 72, 0.5f }, { 74, 1 }, { 72, 0.5f }, { 71, 0.5f },
    { 69, 1 }, { 69, 0.5f }, { 72, 0.5f }, { 76, 1 }, { 74, 0.5f }, { 72, 0.5f },
    { 71, 1 }, { 71, 0.5f }, { 72, 0.5f }, { 74, 1 }, { 76, 1 },
    { 72, 1 }, { 69, 1 }, { 69, 1 }, { 0, 1 },   // 0 = rest
};
#define MELODY_NOTES ((int)(sizeof(MELODY) / sizeof(MELODY[0])))
static const int BASS_ROOTS[4] = { 52, 57, 52, 57 };  // E3 A3 E3 A3 (one per bar)
#define TOTAL_BEATS 16
#define BEAT_SEC 0.32f

static Music synth_music(void) {
    int n = (int)(TOTAL_BEATS * BEAT_SEC * SR);
    float *buf = (float *)malloc((size_t)n * sizeof(float));
    if (!buf) return (Music){ 0 };
    memset(buf, 0, (size_t)n * sizeof(float));

    // Lead: square wave with continuous phase, per-note attack/release.
    float beat = 0.0f;
    float phase = 0.0f;
    for (int i = 0; i < MELODY_NOTES; i++) {
        int midi = MELODY[i].midi;
        float len = MELODY[i].beats * BEAT_SEC;
        int start = (int)(beat * BEAT_SEC * SR);
        int count = (int)(len * SR);
        if (midi > 0) {
            float freq = note_hz(midi);
            for (int j = 0; j < count && start + j < n; j++) {
                float k = (float)j / (float)count;
                float attack = (k < 0.06f) ? (k / 0.06f) : 1.0f;
                float release = (k > 0.85f) ? (1.0f - k) / 0.15f : 1.0f;
                float s = ((sinf(phase) >= 0.0f) ? 0.42f : -0.42f) * attack * release;
                buf[start + j] += s;
                phase += 2.0f * PI * freq / SR;
            }
        }
        beat += MELODY[i].beats;
    }

    // Bass: sine eighths on the bar root.
    float bphase = 0.0f;
    int eighths = TOTAL_BEATS * 2;
    for (int e = 0; e < eighths; e++) {
        float len = 0.5f * BEAT_SEC;
        int start = (int)(e * len * SR);
        int count = (int)(len * SR);
        int bar = (e / 8) % 4;
        float freq = note_hz(BASS_ROOTS[bar]);
        for (int j = 0; j < count && start + j < n; j++) {
            float k = (float)j / (float)count;
            buf[start + j] += sinf(bphase) * 0.30f * (1.0f - 0.5f * k);
            bphase += 2.0f * PI * freq / SR;
        }
    }

    short *pcm = pcm_alloc(n);
    if (!pcm) { free(buf); return (Music){ 0 }; }
    for (int i = 0; i < n; i++)
        pcm[i] = (short)(clampf(buf[i], -1.0f, 1.0f) * 32767.0f);
    free(buf);

    free(music_wav);
    music_wav = wav_encode(pcm, n, &music_wav_size);
    free(pcm);
    if (!music_wav) return (Music){ 0 };
    Music m = LoadMusicStreamFromMemory(".wav", music_wav, music_wav_size);
    return m;
}

// ------------------------------------------------------------- public API --
void audio_init(void) {
    InitAudioDevice();
    ready = IsAudioDeviceReady();
    if (!ready) return;

    SetMasterVolume(0.7f);
    snd_move = make_blip(0.055f, 340.0f, 0.40f);
    snd_rotate = make_blip(0.070f, 520.0f, 0.40f);
    snd_lock = make_lock();
    snd_drop = make_drop();
    snd_clear = make_clear();
    snd_over = make_game_over();

    music = synth_music();
    music_on = true;
    music_playing = false;
    // Gate every music-stream call on a successfully loaded stream: raylib's
    // music functions take stream.buffer, and while 5.5 NULL-checks it internally,
    // keeping an explicit flag makes the degraded path cheap and version-proof.
    music_ok = (music.frameCount > 0);
    if (music_ok) {
        SetMusicVolume(music, 0.55f);
        PlayMusicStream(music);
        music_playing = true;
    }
}

void audio_update(void) {
    if (ready && music_playing) UpdateMusicStream(music);
}

void audio_shutdown(void) {
    if (!ready) return;
    UnloadSound(snd_move);
    UnloadSound(snd_rotate);
    UnloadSound(snd_lock);
    UnloadSound(snd_drop);
    UnloadSound(snd_clear);
    UnloadSound(snd_over);
    if (music_ok) UnloadMusicStream(music);
    free(music_wav);
    music_wav = NULL;
    music_wav_size = 0;
    CloseAudioDevice();
    ready = false;
    music_playing = false;
}

void audio_move(void)   { if (ready) PlaySound(snd_move); }
void audio_rotate(void) { if (ready) PlaySound(snd_rotate); }
void audio_lock(void)   { if (ready) PlaySound(snd_lock); }
void audio_drop(void)   { if (ready) PlaySound(snd_drop); }

void audio_clear(int lines) {
    if (!ready) return;
    if (lines < 1) lines = 1;
    if (lines > 4) lines = 4;
    SetSoundPitch(snd_clear, 0.85f + 0.10f * (float)lines);
    PlaySound(snd_clear);
}

void audio_game_over(void) { if (ready) PlaySound(snd_over); }

void audio_toggle_music(void) {
    if (!ready) return;
    music_on = !music_on;
    if (!music_ok) return;        // no valid stream: just remember the preference
    if (music_on) {
        ResumeMusicStream(music);
        music_playing = true;
    } else {
        PauseMusicStream(music);
        music_playing = false;
    }
}

void audio_music_stop(void) {
    if (!ready || !music_playing) return;
    PauseMusicStream(music);
    music_playing = false;
}

void audio_music_resume(void) {
    if (!ready || !music_on || music_playing || !music_ok) return;
    ResumeMusicStream(music);
    music_playing = true;
}