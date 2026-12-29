/* (longshot) The controller speaker on the PS5 (host/pad_speaker.h): the sounds of the routes sent there, through the console's own port for the controller's
   speaker (sceAudioOutOpen type 4), which takes them to the user's controller by cable or Bluetooth. host/nn_audio.c mixes them, mono, 48 kHz; a thread
   here makes them 16 bits and hands them over. chulinx's port (host/audio_source.c says of what).
   (2026-12-28, SPK1) By the menu's Controller speaker and Controller speaker volume rows, live. Off: no thread, no port, no archive read.
   HOS_PAD_SPEAKER=0: off whatever the row says; =1 or 2: the row for a run. HOS_PAD_SPEAKER_SYNC=<ms> (-100 to 0): the TV's copy of a sound held back, for a TV
   ahead of the controller. */
#include "pad_speaker.h"
#include "audio_source.h"
#include "hos.h"
#include "../gpu/vk/vk_api.h"   /* (HOS_OPT_PAD_SPEAKER) */
#include "ps5/platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

int sceAudioOutInit(void);
int sceAudioOutOpen(int32_t user, int32_t type, int32_t index, uint32_t grain, uint32_t rate, uint32_t format);
int sceAudioOutOutput(int32_t port, const void *samples);
int sceAudioOutClose(int32_t port);
int sceAudioOutSetMixLevelPadSpk(int32_t port, uint32_t level);

#define PAD_PORT_TYPE_SPEAKER 4
#define PAD_FORMAT_S16_MONO 0
#define PAD_GRAIN 256
#define RING 16384            /* samples (341 ms) */
#define PRIME 1024            /* samples before the stream starts (21 ms) */

static int16_t ring[RING];
static volatile uint32_t ring_w, ring_r;
static volatile LONG enabled = 1, port_open, thread_started, closing;
static volatile LONG volume = 100, sync_ms = 0;
static int32_t port = -1;
static HANDLE thread;

int rx_option(int id, int otherwise);
int hos_pad_speaker_row(void) {
    static int env = -2;
    if (env == -2) {
        const char *e = getenv("HOS_PAD_SPEAKER");
        env = e && *e ? atoi(e) < 0 ? 0 : atoi(e) > 2 ? 2 : atoi(e) : -1;
    }
    return env >= 0 ? env : rx_option(HOS_OPT_PAD_SPEAKER, 0);
}
static void settings_refresh(void) {
    enabled = hos_pad_speaker_row() != 0;
    const int v = rx_option(HOS_OPT_PAD_SPEAKER_VOLUME, 100);
    volume = v < 0 ? 0 : v > 200 ? 200 : v;
    static int once;
    if (once) return;
    once = 1;
    const char *g = getenv("HOS_PAD_SPEAKER_SYNC");
    const int s = g && *g ? atoi(g) : 0;
    sync_ms = s < -100 ? -100 : s > 0 ? 0 : s;
}

static float speaker_scale(void) {
    const float v = (float)__atomic_load_n(&volume, __ATOMIC_RELAXED) / 100.0f;
    return v <= 1.0f ? v : 1.0f + (v - 1.0f) * 3.0f;
}

/* 250 Hz high pass (the DualSense's small speaker only loses bass) and a look-ahead-free soft limiter, as upstream
   pad_speaker.c's Shape, simpler: a peak over 0.89 turns the gain down and it recovers over ~100 ms */
static struct { float b0, b1, b2, a1, a2, x1, x2, y1, y2, env, gain, rel, att; } dsp;
static int dsp_ok;
static void dsp_init(void) {
    if (dsp_ok) return;
    dsp_ok = 1;
    const double w0 = 2.0 * 3.14159265358979323846 * 250.0 / HOS_PAD_SPEAKER_RATE, c = cos(w0);
    const double alpha = sin(w0) / (2.0 * 0.70710678118654752), a0 = 1.0 + alpha;
    memset(&dsp, 0, sizeof dsp);
    dsp.b0 = (float)((1.0 + c) / 2.0 / a0), dsp.b1 = (float)(-(1.0 + c) / a0), dsp.b2 = dsp.b0;
    dsp.a1 = (float)(-2.0 * c / a0), dsp.a2 = (float)((1.0 - alpha) / a0);
    dsp.gain = 1.0f;
    dsp.rel = (float)exp(-1.0 / (0.100 * HOS_PAD_SPEAKER_RATE));
    dsp.att = (float)(1.0 - exp(-1.0 / (0.0005 * HOS_PAD_SPEAKER_RATE)));
}
static float shape_sample(float x) {
    float y = dsp.b0 * x + dsp.b1 * dsp.x1 + dsp.b2 * dsp.x2 - dsp.a1 * dsp.y1 - dsp.a2 * dsp.y2;
    if (!isfinite(y)) y = 0;
    dsp.x2 = dsp.x1, dsp.x1 = x, dsp.y2 = dsp.y1, dsp.y1 = y;
    const float a = fabsf(y);
    dsp.env = a > dsp.env ? a : dsp.env * dsp.rel;
    const float want = dsp.env > 0.89f ? 0.89f / dsp.env : 1.0f;
    dsp.gain = want < dsp.gain ? want : dsp.gain + (want - dsp.gain) * 0.02f;
    const float out = y * dsp.gain;
    return out > 1.0f ? 1.0f : out < -1.0f ? -1.0f : out;
}

static void ring_clear(void) { __atomic_store_n(&ring_r, 0, __ATOMIC_RELAXED), __atomic_store_n(&ring_w, 0, __ATOMIC_RELAXED); }
static uint32_t ring_fill(void) { return __atomic_load_n(&ring_w, __ATOMIC_ACQUIRE) - __atomic_load_n(&ring_r, __ATOMIC_RELAXED); }

static int pad_open_port(void) {
    int32_t user = -1, handle = -1;
    if (!pad_player_ids(0, &user, &handle) || user < 0) return -1;   /* (no controller yet: asked again) */
    int32_t u = user;
    (void)sceAudioOutInit();
    int32_t p = sceAudioOutOpen(u, PAD_PORT_TYPE_SPEAKER, 0, PAD_GRAIN, HOS_PAD_SPEAKER_RATE, PAD_FORMAT_S16_MONO);
    if (p < 0 && u != 0xff) p = sceAudioOutOpen(0xff, PAD_PORT_TYPE_SPEAKER, 0, PAD_GRAIN, HOS_PAD_SPEAKER_RATE, PAD_FORMAT_S16_MONO);
    if (p < 0) {
        hos_log("pad speaker: sceAudioOutOpen(PADSPK) failed 0x%08x (user %d)", (unsigned)p, (int)u);
        return -1;
    }
    const int ml = sceAudioOutSetMixLevelPadSpk(p, 32768);
    hos_log("pad speaker: the pad speaker port is open (port %d, user %d, 48 kHz mono s16, mix level %d)", (int)p, (int)u, ml);
    return p;
}

static DWORD WINAPI pad_thread(void *unused) {
    (void)unused;
    int16_t grain[PAD_GRAIN];
    int primed = 0;
    int64_t last_refresh = -1000;
    uint64_t next_try = 0;
    dsp_init();
    for (;;) {
        if (closing) break;
        if ((int64_t)(hos_now_ns() / 1000000) - last_refresh >= 200) {
            last_refresh = (int64_t)(hos_now_ns() / 1000000);
            settings_refresh();
        }
        if (!enabled) {
            if (port >= 0) {
                sceAudioOutOutput(port, NULL);
                sceAudioOutClose(port);
                port = -1;
                __atomic_store_n(&port_open, 0, __ATOMIC_RELEASE);
                ring_clear();
                hos_log("pad speaker: off");
            }
            hos_sleep_ns(100000000);
            continue;
        }
        if (port < 0) {
            if (hos_now_ns() < next_try) {
                hos_sleep_ns(50000000);
                continue;
            }
            port = pad_open_port();
            if (port < 0) {
                next_try = hos_now_ns() + 3000000000ull;
                hos_sleep_ns(100000000);
                continue;
            }
            __atomic_store_n(&port_open, 1, __ATOMIC_RELEASE);
            ring_clear();
            primed = 0;
            hos_audio_source_load_async();
        }
        if (!primed) {
            if (ring_fill() < PRIME) {
                hos_sleep_ns(5000000);
                continue;
            }
            primed = 1;
        }
        const uint32_t fill = ring_fill();
        if (fill >= PAD_GRAIN) {
            uint32_t r = __atomic_load_n(&ring_r, __ATOMIC_RELAXED);
            for (int i = 0; i < PAD_GRAIN; i++) grain[i] = ring[(r + (uint32_t)i) & (RING - 1)];
            __atomic_store_n(&ring_r, r + PAD_GRAIN, __ATOMIC_RELEASE);
        } else {
            memset(grain, 0, sizeof grain);   /* under-run: silence, then wait for the target again */
            primed = fill >= PRIME;
        }
        const int rc = sceAudioOutOutput(port, grain);
        if (rc < 0) {
            hos_log("pad speaker: sceAudioOutOutput failed 0x%08x", (unsigned)rc);
            (void)sceAudioOutClose(port);
            port = -1;
            __atomic_store_n(&port_open, 0, __ATOMIC_RELEASE);
            next_try = hos_now_ns() + 1000000000ull;
            hos_sleep_ns(50000000);
        }
    }
    if (port >= 0) sceAudioOutOutput(port, NULL), sceAudioOutClose(port), port = -1;
    __atomic_store_n(&port_open, 0, __ATOMIC_RELEASE);
    return 0;
}

static void start_once(void) {
    if (__atomic_load_n(&thread_started, __ATOMIC_ACQUIRE)) return;
    if (InterlockedCompareExchange(&thread_started, 1, 0)) return;
    thread = CreateThread(NULL, 0, pad_thread, NULL, 0, NULL);
}

int hos_pad_speaker_active(void) {
    if (!__atomic_load_n(&thread_started, __ATOMIC_RELAXED)) {   /* (off since the start: asked now and then, by the mixer at each of its frames) */
        static int ask;
        if (ask++ % 40 || !hos_pad_speaker_row()) return 0;
    }
    start_once();
    return __atomic_load_n(&port_open, __ATOMIC_ACQUIRE) != 0;
}
int hos_pad_speaker_mode(int route) { return hos_ps5_route_mode(route); }
int hos_pad_speaker_route_rumble(int route) { return hos_ps5_route_rumble(route); }
int hos_pad_speaker_headphones_all(void) { return 0; }
void hos_pad_speaker_write_stereo(const int16_t *pcm, int frames, int channels) { (void)pcm, (void)frames, (void)channels; }
void hos_pad_speaker_quiet_seen(int percent) { (void)percent; }
int hos_pad_speaker_rumble_percent(void) { return 100; }
void hos_pad_speaker_shutdown(void) { InterlockedExchange(&closing, 1); }

int hos_pad_speaker_tv_delay(void) {
    const int s = __atomic_load_n(&sync_ms, __ATOMIC_RELAXED);
    return s < 0 ? -s * 48 : 0;   /* (48 samples a millisecond) */
}

void hos_pad_speaker_write(const float *mono, int frames) {
    if (!__atomic_load_n(&port_open, __ATOMIC_ACQUIRE)) return;
    const float scale = speaker_scale();
    uint32_t w = __atomic_load_n(&ring_w, __ATOMIC_RELAXED);
    const uint32_t r = __atomic_load_n(&ring_r, __ATOMIC_ACQUIRE);
    for (int i = 0; i < frames; i++) {
        if (w - r >= RING) break;   /* full: drop (a stall elsewhere) */
        float a = mono[i] * scale;
        if (a != a) a = 0;
        const int v = (int)(shape_sample(a) * 32767.0f);
        ring[w & (RING - 1)] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        w++;
    }
    __atomic_store_n(&ring_w, w, __ATOMIC_RELEASE);
}
