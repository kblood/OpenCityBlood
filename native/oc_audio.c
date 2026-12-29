// A small software mixer on WinMM waveOut. Sounds are WAV (PCM 16) or Ogg Vorbis files.
// Nothing is opened until oc_audio_open, so tests that never call it are silent.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define STB_VORBIS_NO_PUSHDATA_API
#include "third_party/stb_vorbis.c"

#define RATE 44100
#define BLOCK 1024
#define BLOCKS 4
#define VOICES 48
#define SOUNDS 512

typedef struct { int16_t *pcm; int frames, channels, rate; } Sound;
typedef struct { int sound, loop, active; double at; float vol, pan, pitch; uint32_t serial; } Voice;

static Sound g_sound[SOUNDS];
static int g_nsound;
static Voice g_voice[VOICES];
static HWAVEOUT g_out;
static HANDLE g_thread, g_event;
static CRITICAL_SECTION g_lock;
static volatile int g_run;
static int16_t g_buf[BLOCKS][BLOCK * 2];
static WAVEHDR g_hdr[BLOCKS];
static float g_master = 1.0f;
static uint32_t g_serial;
static int g_lock_ready;

static void mix(int16_t *out) {
    float acc[BLOCK * 2];
    memset(acc, 0, sizeof acc);
    EnterCriticalSection(&g_lock);
    for (int i = 0; i < VOICES; i++) {
        Voice *v = &g_voice[i];
        if (!v->active) continue;
        Sound *s = &g_sound[v->sound];
        double step = (double)s->rate / RATE * v->pitch;
        float l = v->vol * g_master * (v->pan > 0 ? 1 - v->pan : 1), r = v->vol * g_master * (v->pan < 0 ? 1 + v->pan : 1);
        for (int f = 0; f < BLOCK; f++) {
            if (v->at >= s->frames) {
                if (!v->loop) { v->active = 0; break; }
                v->at -= s->frames;
                if (v->at >= s->frames) v->at = 0;
            }
            int k = (int)v->at;
            const int16_t *p = s->pcm + (size_t)k * s->channels;
            acc[f * 2] += p[0] * l;
            acc[f * 2 + 1] += p[s->channels > 1 ? 1 : 0] * r;
            v->at += step;
        }
    }
    LeaveCriticalSection(&g_lock);
    for (int i = 0; i < BLOCK * 2; i++) out[i] = (int16_t)(acc[i] > 32767 ? 32767 : acc[i] < -32768 ? -32768 : acc[i]);
}

static DWORD WINAPI feed(LPVOID arg) {
    (void)arg;
    while (g_run) {
        for (int i = 0; i < BLOCKS; i++) {
            if (g_hdr[i].dwFlags & WHDR_INQUEUE) continue;
            mix(g_buf[i]);
            waveOutWrite(g_out, &g_hdr[i], sizeof(WAVEHDR));
        }
        WaitForSingleObject(g_event, 20);
    }
    return 0;
}

int32_t oc_audio_open(void) {
    if (g_out) return 1;
    if (!g_lock_ready) { InitializeCriticalSection(&g_lock); g_lock_ready = 1; }
    WAVEFORMATEX f = { WAVE_FORMAT_PCM, 2, RATE, RATE * 4, 4, 16, 0 };
    g_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (waveOutOpen(&g_out, WAVE_MAPPER, &f, (DWORD_PTR)g_event, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) { g_out = NULL; return 0; }
    for (int i = 0; i < BLOCKS; i++) {
        memset(&g_hdr[i], 0, sizeof(WAVEHDR));
        g_hdr[i].lpData = (LPSTR)g_buf[i];
        g_hdr[i].dwBufferLength = BLOCK * 4;
        waveOutPrepareHeader(g_out, &g_hdr[i], sizeof(WAVEHDR));
    }
    g_run = 1;
    g_thread = CreateThread(NULL, 0, feed, NULL, 0, NULL);
    return 1;
}

void oc_audio_close(void) {
    if (!g_out) return;
    g_run = 0;
    SetEvent(g_event);
    WaitForSingleObject(g_thread, 1000);
    waveOutReset(g_out);
    for (int i = 0; i < BLOCKS; i++) waveOutUnprepareHeader(g_out, &g_hdr[i], sizeof(WAVEHDR));
    waveOutClose(g_out);
    CloseHandle(g_thread); CloseHandle(g_event);
    g_out = NULL;
}

static int load_wav(FILE *f, Sound *s) {
    uint8_t head[12], ch[8];
    if (fread(head, 1, 12, f) != 12 || memcmp(head, "RIFF", 4) || memcmp(head + 8, "WAVE", 4)) return 0;
    int channels = 0, rate = 0, bits = 0;
    while (fread(ch, 1, 8, f) == 8) {
        uint32_t n; memcpy(&n, ch + 4, 4);
        if (n > (64u << 20)) return 0;
        if (!memcmp(ch, "fmt ", 4)) {
            uint8_t fmt[40] = { 0 };
            uint32_t take = n < 40 ? n : 40;
            if (fread(fmt, 1, take, f) != take) return 0;
            fseek(f, (long)(n - take + (n & 1)), SEEK_CUR);
            channels = fmt[2]; rate = fmt[4] | (fmt[5] << 8) | (fmt[6] << 16); bits = fmt[14];
        } else if (!memcmp(ch, "data", 4)) {
            if (bits != 16 || channels < 1) return 0;
            s->pcm = malloc(n);
            if (!s->pcm || fread(s->pcm, 1, n, f) != n) return 0;
            s->frames = (int)(n / (2 * channels)); s->channels = channels; s->rate = rate;
            return s->frames > 0;
        } else fseek(f, (long)(n + (n & 1)), SEEK_CUR);
    }
    return 0;
}

// Returns a handle above 0, or 0 when the file cannot be read.
uint32_t oc_sound_load(const uint8_t *path, size_t n) {
    char p[1024];
    if (n >= sizeof p || g_nsound >= SOUNDS) return 0;
    memcpy(p, path, n); p[n] = 0;
    Sound s = { 0 };
    if (n > 4 && !_stricmp(p + n - 4, ".ogg")) {
        short *out = NULL;
        int frames = stb_vorbis_decode_filename(p, &s.channels, &s.rate, &out);
        if (frames <= 0) return 0;
        s.pcm = out; s.frames = frames;
    } else {
        FILE *f = NULL;
        if (fopen_s(&f, p, "rb") || !f) return 0;
        int ok = load_wav(f, &s);
        fclose(f);
        if (!ok) { free(s.pcm); return 0; }
    }
    g_sound[g_nsound] = s;
    return (uint32_t)++g_nsound;
}

// pan is -1 (left) to 1 (right). Returns a voice handle above 0, or 0 when nothing can be played.
uint32_t oc_sound_play(uint32_t sound, float vol, float pan, float pitch, int32_t loop) {
    if (!g_out || sound == 0 || sound > (uint32_t)g_nsound) return 0;
    uint32_t handle = 0;
    EnterCriticalSection(&g_lock);
    for (int i = 0; i < VOICES; i++) {
        if (g_voice[i].active) continue;
        Voice *v = &g_voice[i];
        v->sound = (int)sound - 1; v->loop = loop; v->at = 0; v->vol = vol; v->pan = pan;
        v->pitch = pitch > 0.05f ? pitch : 0.05f; v->active = 1; v->serial = ++g_serial;
        handle = (v->serial << 8) | (uint32_t)(i + 1);
        break;
    }
    LeaveCriticalSection(&g_lock);
    return handle;
}

static Voice *find(uint32_t h) {
    uint32_t i = (h & 255);
    if (!g_out || i == 0 || i > VOICES) return NULL;
    Voice *v = &g_voice[i - 1];
    return v->active && ((v->serial << 8) | i) == h ? v : NULL;
}

void oc_voice_set(uint32_t h, float vol, float pan, float pitch) {
    if (!g_out) return;
    EnterCriticalSection(&g_lock);
    Voice *v = find(h);
    if (v) { v->vol = vol; v->pan = pan; v->pitch = pitch > 0.05f ? pitch : 0.05f; }
    LeaveCriticalSection(&g_lock);
}

void oc_voice_stop(uint32_t h) {
    if (!g_out) return;
    EnterCriticalSection(&g_lock);
    Voice *v = find(h);
    if (v) v->active = 0;
    LeaveCriticalSection(&g_lock);
}

int32_t oc_voice_playing(uint32_t h) {
    if (!g_out) return 0;
    EnterCriticalSection(&g_lock);
    int r = find(h) != NULL;
    LeaveCriticalSection(&g_lock);
    return r;
}

void oc_audio_volume(float v) { g_master = v < 0 ? 0 : v > 1 ? 1 : v; }
