#include "audio.h"
#include "raylib.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SR 22050   // synthesis sample rate (Hz), mono, 16-bit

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
// Full "Korobeiniki" arrangement (public-domain folk tune), ~20 s, streamed
// on loop: four 4-bar sections in E minor.
//   A  : the iconic Tetris "Type A" phrase (bars 1-4)
//   A' : phrase 1 of the folk tune with its characteristic raised seventh,
//        G# (bars 5-8):  E G# B G# E | A C E D C | B C D E | C A A
//   B  : phrase 2 of the folk tune (bars 9-12):
//        F G A G F | E F E D C | B C D E | C A A
//   A  : reprise of the opening phrase (bars 13-16); the WAV loops with the
//        seam masked by the tail fade (bass phase is not aligned at the seam).
// Arrangement: square lead + root/fifth eighth-note bass + chiptune drums.

// Melody: MIDI note (0 = rest) and length in beats, 4/4 time.
static const struct MelodyNote { int midi; float beats; } SONG[] = {
    // -- A: Type A phrase (bars 1-4) --
    { 76, 1 }, { 71, 0.5f }, { 72, 0.5f }, { 74, 1 }, { 72, 0.5f }, { 71, 0.5f },
    { 69, 1 }, { 69, 0.5f }, { 72, 0.5f }, { 76, 1 }, { 74, 0.5f }, { 72, 0.5f },
    { 71, 1 }, { 71, 0.5f }, { 72, 0.5f }, { 74, 1 }, { 76, 1 },
    { 72, 1 }, { 69, 1 }, { 69, 1 }, { 0, 1 },
    // -- A': folk-tune phrase 1 (bars 5-8) --
    { 64, 1.5f }, { 68, 0.5f }, { 71, 1 }, { 68, 0.5f }, { 64, 0.5f },
    { 69, 1.5f }, { 72, 0.5f }, { 76, 1 }, { 74, 0.5f }, { 72, 0.5f },
    { 71, 1.5f }, { 72, 0.5f }, { 74, 1 }, { 76, 1 },
    { 72, 1 }, { 69, 1 }, { 69, 1 }, { 0, 1 },
    // -- B: folk-tune phrase 2 (bars 9-12) --
    { 77, 1.5f }, { 79, 0.5f }, { 81, 1 }, { 79, 0.5f }, { 77, 0.5f },
    { 76, 1.5f }, { 77, 0.5f }, { 76, 1 }, { 74, 0.5f }, { 72, 0.5f },
    { 71, 1.5f }, { 72, 0.5f }, { 74, 1 }, { 76, 1 },
    { 72, 1 }, { 69, 1 }, { 69, 1 }, { 0, 1 },
    // -- A: reprise (bars 13-16) --
    { 76, 1 }, { 71, 0.5f }, { 72, 0.5f }, { 74, 1 }, { 72, 0.5f }, { 71, 0.5f },
    { 69, 1 }, { 69, 0.5f }, { 72, 0.5f }, { 76, 1 }, { 74, 0.5f }, { 72, 0.5f },
    { 71, 1 }, { 71, 0.5f }, { 72, 0.5f }, { 74, 1 }, { 76, 1 },
    { 72, 1 }, { 69, 1 }, { 69, 1 }, { 0, 1 },
};
#define SONG_NOTES ((int)(sizeof(SONG) / sizeof(SONG[0])))

// One chord per bar (16 bars): bass root and fifth (MIDI), played as
// alternating eighth notes. Em Am Em Em | E Am Em Em | F C Em Em | Em Am Em Em.
static const struct BassChord { int root; int fifth; } BASS_CHORDS[16] = {
    { 52, 47 }, { 57, 52 }, { 52, 47 }, { 52, 47 },
    { 52, 47 }, { 57, 52 }, { 52, 47 }, { 52, 47 },
    { 53, 48 }, { 48, 43 }, { 52, 47 }, { 52, 47 },
    { 52, 47 }, { 57, 52 }, { 52, 47 }, { 52, 47 },
};
#define BARS ((int)(sizeof(BASS_CHORDS) / sizeof(BASS_CHORDS[0])))
#define BEAT_SEC 0.32f

// Gentle soft clip above |0.9| so stacked lead+bass+drums never hard-clip.
static float soft_clip(float v) {
    float a = fabsf(v);
    if (a <= 0.9f) return v;
    float s = 0.9f + 0.1f * tanhf((a - 0.9f) / 0.1f);
    return v < 0.0f ? -s : s;
}

// Drum hits mixed into the float buffer: kick = pitched sine drop, snare and
// hats = shaped noise bursts. rand() is unseeded (stable across runs on
// glibc; other libc's may differ -- noise texture only).
static void mix_kick(float *buf, int n, int start) {
    int len = (int)(0.10f * SR);
    float phase = 0.0f;
    for (int j = 0; j < len && start + j < n; j++) {
        float k = (float)j / (float)len;
        float f = 150.0f - 100.0f * k;               // 150 -> 50 Hz sweep
        phase += 2.0f * PI * f / SR;
        float env = (1.0f - k) * (1.0f - k);
        // Noise click at the attack keeps the kick audible on small speakers
        // that roll off the low fundamental (same trick as the lock SFX).
        float noise = ((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f;
        float click = (k < 0.08f) ? noise * 0.5f : 0.0f;
        buf[start + j] += sinf(phase) * env * 0.42f + click * env * 0.10f;
    }
}

static void mix_snare(float *buf, int n, int start) {
    int len = (int)(0.09f * SR);
    for (int j = 0; j < len && start + j < n; j++) {
        float k = (float)j / (float)len;
        float noise = ((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f;
        buf[start + j] += noise * (1.0f - k) * (1.0f - k) * 0.20f;
    }
}

static void mix_hat(float *buf, int n, int start) {
    int len = (int)(0.03f * SR);
    for (int j = 0; j < len && start + j < n; j++) {
        float k = (float)j / (float)len;
        float noise = ((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f;
        buf[start + j] += noise * (1.0f - k) * 0.09f;
    }
}

// Song length in samples, derived from the melody data -- no magic constant
// to desync. Exposed through audio_song_stats() for the tests.
static int song_length(void) {
    float total_beats = 0.0f;
    for (int i = 0; i < SONG_NOTES; i++) total_beats += SONG[i].beats;
    return (int)(total_beats * BEAT_SEC * SR);
}

// Pure synthesis: fills buf (n = song_length() samples) with the full
// arrangement -- lead + bass + drums -- including the loop fade-in/out and
// the soft clip, so every value is within [-1, 1]. Device-free: the tests
// exercise this exact code path without an audio device. Returns n, or 0 if
// the malloc inside failed.
static int synth_song(float *buf, int n) {
    memset(buf, 0, (size_t)n * sizeof(float));
    // Lead: square wave with continuous phase, per-note attack/release.
    float beat = 0.0f;
    float phase = 0.0f;
    for (int i = 0; i < SONG_NOTES; i++) {
        int midi = SONG[i].midi;
        float len = SONG[i].beats * BEAT_SEC;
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
        beat += SONG[i].beats;
    }

    // Bass: alternating root/fifth sine eighths per bar chord.
    float bphase = 0.0f;
    float total_beats = 0.0f;
    for (int i = 0; i < SONG_NOTES; i++) total_beats += SONG[i].beats;
    int eighths = (int)(total_beats * 2.0f);
    for (int e = 0; e < eighths; e++) {
        int bar = (e / 8) % BARS;
        int midi = (e & 1) ? BASS_CHORDS[bar].fifth : BASS_CHORDS[bar].root;
        float len = 0.5f * BEAT_SEC;
        int start = (int)(e * len * SR);
        int count = (int)(len * SR);
        float freq = note_hz(midi);
        for (int j = 0; j < count && start + j < n; j++) {
            float k = (float)j / (float)count;
            buf[start + j] += sinf(bphase) * 0.26f * (1.0f - 0.5f * k);
            bphase += 2.0f * PI * freq / SR;
        }
    }

    // Drums: kick on beats 1+3, snare on 2+4, hats on every eighth.
    int bars = (int)(total_beats / 4.0f);
    for (int b = 0; b < bars; b++) {
        int bar_start = (int)(b * 4.0f * BEAT_SEC * SR);
        for (int bt = 0; bt < 4; bt++) {
            int t = bar_start + (int)(bt * BEAT_SEC * SR);
            if (bt == 0 || bt == 2) mix_kick(buf, n, t);
            else                    mix_snare(buf, n, t);
            mix_hat(buf, n, t);
            mix_hat(buf, n, t + (int)(0.5f * BEAT_SEC * SR));
        }
    }

    // Fade the tail out over ~30 ms so the loop seam never clicks (the mix
    // ends mid-bass-note); a tiny fade-in guards the noise-driven hat onset.
    // Then soft-clip into [-1, 1] so the int16 conversion never wraps.
    int fade_out = (int)(0.03f * SR);
    int fade_in = SR / 3000;   // ~0.3 ms
    for (int i = 0; i < n; i++) {
        float v = buf[i];
        if (i < fade_in) v *= (float)i / (float)fade_in;
        if (i >= n - fade_out) v *= (float)(n - i) / (float)fade_out;
        buf[i] = soft_clip(v);
    }
    return n;
}

static Music synth_music(Audio *a) {
    int n = song_length();
    float *buf = (float *)malloc((size_t)n * sizeof(float));
    if (!buf) return (Music){ 0 };
    if (synth_song(buf, n) == 0) { free(buf); return (Music){ 0 }; }

    short *pcm = pcm_alloc(n);
    if (!pcm) { free(buf); return (Music){ 0 }; }
    for (int i = 0; i < n; i++)
        pcm[i] = (short)(buf[i] * 32767.0f);
    free(buf);

    free(a->music_wav);
    a->music_wav = wav_encode(pcm, n, &a->music_wav_size);
    free(pcm);
    if (!a->music_wav) return (Music){ 0 };
    Music m = LoadMusicStreamFromMemory(".wav", a->music_wav, a->music_wav_size);
    return m;
}

// ------------------------------------------------------------- public API --
void audio_init(Audio *a) {
    InitAudioDevice();
    a->ready = IsAudioDeviceReady();
    if (!a->ready) return;

    SetMasterVolume(0.7f);
    a->snd_move = make_blip(0.055f, 340.0f, 0.40f);
    a->snd_rotate = make_blip(0.070f, 520.0f, 0.40f);
    a->snd_lock = make_lock();
    a->snd_drop = make_drop();
    a->snd_clear = make_clear();
    a->snd_over = make_game_over();

    a->music = synth_music(a);
    a->music_on = true;
    a->music_playing = false;
    // Gate every music-stream call on a successfully loaded stream: raylib's
    // music functions take stream.buffer, and while 5.5 and 6.2 both NULL-check
    // internally, keeping an explicit flag makes the degraded path cheap and
    // version-proof without relying on that internal detail.
    a->music_ok = (a->music.frameCount > 0);
    if (a->music_ok) {
        SetMusicVolume(a->music, 0.55f);
        PlayMusicStream(a->music);
        a->music_playing = true;
    }
}

void audio_update(Audio *a) {
    if (a->ready && a->music_playing) UpdateMusicStream(a->music);
}

// Test seam: the synthesized song length, or 0 when no audio device was
// available / the stream failed to load. Lets the audio suite verify real
// content headlessly without exposing the raylib Music struct.
int audio_music_frames(const Audio *a) {
    return (int)a->music.frameCount;
}

// Test seam: whether the audio device initialized. The audio suite uses it
// to demand real synthesis when a device exists (0 frames with a device
// would mean synthesis silently failed).
bool audio_device_ready(const Audio *a) {
    return a->ready;
}

// Test seam (roadmap item 6): synthesize the song directly -- no audio device
// needed, same code path audio_init() uses -- and report its properties:
//   frames      sample count (derived from the melody data)
//   peak        max |sample| over the whole song (soft clip keeps it <= 1)
//   tail_peak   max |sample| over the final fade-out window (~30 ms): the
//               loop-seam fade must bring it well below the song's peak
//   last_sample |final sample|: the fade must complete to (near) silence
// Returns false only if the synthesis malloc failed.
bool audio_song_stats(int *frames, float *peak, float *tail_peak, float *last_sample) {
    int n = song_length();
    float *buf = (float *)malloc((size_t)n * sizeof(float));
    if (!buf) return false;
    if (synth_song(buf, n) == 0) { free(buf); return false; }
    int fade_out = (int)(0.03f * SR);
    float pk = 0.0f, tail = 0.0f, lastv = 0.0f;
    for (int i = 0; i < n; i++) {
        float a = fabsf(buf[i]);
        if (a > pk) pk = a;
        if (i >= n - fade_out && a > tail) tail = a;
    }
    lastv = fabsf(buf[n - 1]);
    free(buf);
    if (frames) *frames = n;
    if (peak) *peak = pk;
    if (tail_peak) *tail_peak = tail;
    if (last_sample) *last_sample = lastv;
    return true;
}

void audio_shutdown(Audio *a) {
    if (!a->ready) return;
    UnloadSound(a->snd_move);
    UnloadSound(a->snd_rotate);
    UnloadSound(a->snd_lock);
    UnloadSound(a->snd_drop);
    UnloadSound(a->snd_clear);
    UnloadSound(a->snd_over);
    if (a->music_ok) UnloadMusicStream(a->music);
    free(a->music_wav);
    a->music_wav = NULL;
    a->music_wav_size = 0;
    CloseAudioDevice();
    a->ready = false;
    a->music_playing = false;
}

void audio_move(Audio *a)   { if (a->ready) PlaySound(a->snd_move); }
void audio_rotate(Audio *a) { if (a->ready) PlaySound(a->snd_rotate); }
void audio_lock(Audio *a)   { if (a->ready) PlaySound(a->snd_lock); }
void audio_drop(Audio *a)   { if (a->ready) PlaySound(a->snd_drop); }

void audio_clear(Audio *a, int lines) {
    if (!a->ready) return;
    if (lines < 1) lines = 1;
    if (lines > 4) lines = 4;
    SetSoundPitch(a->snd_clear, 0.85f + 0.10f * (float)lines);
    PlaySound(a->snd_clear);
}

void audio_game_over(Audio *a) { if (a->ready) PlaySound(a->snd_over); }

void audio_music_set(Audio *a, bool on) {
    a->music_on = on;
    if (!a->ready || !a->music_ok) return;   // no device/stream: just remember the preference
    // Idempotent: only act on an actual state change, so callers can apply
    // the preference unconditionally (e.g. at startup, right after playback
    // may already have begun).
    if (on) {
        if (!a->music_playing) {
            ResumeMusicStream(a->music);
            a->music_playing = true;
        }
    } else if (a->music_playing) {
        PauseMusicStream(a->music);
        a->music_playing = false;
    }
}

void audio_toggle_music(Audio *a) {
    audio_music_set(a, !a->music_on);
}

void audio_music_stop(Audio *a) {
    if (!a->ready || !a->music_playing) return;
    PauseMusicStream(a->music);
    a->music_playing = false;
}

void audio_music_resume(Audio *a) {
    if (!a->ready || !a->music_on || a->music_playing || !a->music_ok) return;
    ResumeMusicStream(a->music);
    a->music_playing = true;
}
