/* Nimbus - sound in and out */
#include <SDL.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "audio.h"
#include "engine.h"

#define RING_FRAMES 16384            /* power of two */
#define MAX_FRAMES 4096

static AudioConfig cfg;
static SDL_AudioDeviceID in_dev, out_dev;
static char in_name[64], out_name[64];
static int in_frames, out_frames, rate;
static double next_try;

/* single-producer single-consumer ring of interleaved stereo frames */
static float ring[RING_FRAMES * 2];
static volatile unsigned ring_w, ring_r;
static int priming = 1;
static volatile unsigned dropouts;
static volatile float load;

static float buf_l[MAX_FRAMES], buf_r[MAX_FRAMES];

static int contains_ci(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < n && hay[i] && tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == n) return 1;
    }
    return 0;
}

/* ---------- callbacks (audio threads) ---------- */

static void capture_cb(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    const float *in = (const float *)stream;
    int frames = len / (int)(2 * sizeof(float));
    unsigned w = __atomic_load_n(&ring_w, __ATOMIC_RELAXED);
    unsigned r = __atomic_load_n(&ring_r, __ATOMIC_ACQUIRE);
    int space = RING_FRAMES - (int)(w - r);
    if (frames > space) frames = space;   /* playback has stalled: drop the newest */
    for (int i = 0; i < frames; i++) {
        unsigned k = ((w + (unsigned)i) & (RING_FRAMES - 1)) * 2;
        ring[k] = in[2 * i];
        ring[k + 1] = in[2 * i + 1];
    }
    __atomic_store_n(&ring_w, w + (unsigned)frames, __ATOMIC_RELEASE);
}

static void playback_cb(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    Uint64 t0 = SDL_GetPerformanceCounter();
    float *out = (float *)stream;
    int frames = len / (int)(2 * sizeof(float));
    if (frames > MAX_FRAMES) frames = MAX_FRAMES;

    int got = 0;
    if (in_dev) {
        unsigned r = __atomic_load_n(&ring_r, __ATOMIC_RELAXED);
        unsigned w = __atomic_load_n(&ring_w, __ATOMIC_ACQUIRE);
        int avail = (int)(w - r);
        int chunk = in_frames > frames ? in_frames : frames;
        int target = chunk + 32;
        if (avail > target + 2 * chunk) {   /* the input clock runs fast: catch up */
            r += (unsigned)(avail - target);
            avail = target;
        }
        if (priming && avail >= target) priming = 0;
        if (!priming) {
            got = avail < frames ? avail : frames;
            for (int i = 0; i < got; i++) {
                unsigned k = ((r + (unsigned)i) & (RING_FRAMES - 1)) * 2;
                buf_l[i] = ring[k];
                buf_r[i] = ring[k + 1];
            }
            if (got < frames) { priming = 1; dropouts++; }
        }
        __atomic_store_n(&ring_r, r + (unsigned)got, __ATOMIC_RELEASE);
    }
    for (int i = got; i < frames; i++) buf_l[i] = buf_r[i] = 0.f;

    engine_process(buf_l, buf_r, frames);

    for (int i = 0; i < frames; i++) { out[2 * i] = buf_l[i]; out[2 * i + 1] = buf_r[i]; }
    for (int i = frames * 2; i < len / (int)sizeof(float); i++) out[i] = 0.f;

    double spent = (double)(SDL_GetPerformanceCounter() - t0) / (double)SDL_GetPerformanceFrequency();
    float l = (float)(spent * rate / (frames > 0 ? frames : 1));
    load = load * 0.9f + l * 0.1f;
}

/* ---------- devices ---------- */

static const char *pick(int capture, const char *want)
{
    int n = SDL_GetNumAudioDevices(capture);
    if (!strcmp(want, "auto")) {
        for (int i = 0; i < n; i++) {
            const char *nm = SDL_GetAudioDeviceName(i, capture);
            if (nm && contains_ci(nm, "usb")) return nm;
        }
        if (capture) {   /* skip pulse "Monitor of ..." loopbacks */
            for (int i = 0; i < n; i++) {
                const char *nm = SDL_GetAudioDeviceName(i, capture);
                if (nm && !contains_ci(nm, "monitor")) return nm;
            }
        }
        return NULL;   /* system default */
    }
    if (!strcmp(want, "default")) return NULL;
    for (int i = 0; i < n; i++) {
        const char *nm = SDL_GetAudioDeviceName(i, capture);
        if (nm && contains_ci(nm, want)) return nm;
    }
    return NULL;
}

static void list_devices(void)
{
    static int last_in = -1, last_out = -1;
    int ni = SDL_GetNumAudioDevices(1), no = SDL_GetNumAudioDevices(0);
    if (ni == last_in && no == last_out) return;
    last_in = ni; last_out = no;
    printf("audio driver: %s\n", SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?");
    printf("inputs (%d):\n", ni);
    for (int i = 0; i < ni; i++) printf("  %s\n", SDL_GetAudioDeviceName(i, 1));
    printf("outputs (%d):\n", no);
    for (int i = 0; i < no; i++) printf("  %s\n", SDL_GetAudioDeviceName(i, 0));
}

static SDL_AudioDeviceID open_dev(int capture, const char *name, int *frames_out)
{
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = rate;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = (Uint16)cfg.frames;
    want.callback = capture ? capture_cb : playback_cb;
    SDL_AudioDeviceID id = SDL_OpenAudioDevice(name, capture, &want, &have, 0);
    if (!id) {
        static char last[2][160];   /* log each failure once, not every retry */
        char msg[160];
        snprintf(msg, sizeof(msg), "'%s': %s", name ? name : "(default)", SDL_GetError());
        if (strcmp(msg, last[capture])) { printf("%s %s\n", capture ? "input" : "output", msg); snprintf(last[capture], sizeof(last[capture]), "%s", msg); }
        return 0;
    }
    *frames_out = have.samples;
    printf("%s open: '%s' %d Hz, %d frames\n", capture ? "input" : "output", name ? name : "(default)", have.freq, have.samples);
    return id;
}

static void try_open(void)
{
    list_devices();
    if (!out_dev) {
        const char *nm = pick(0, cfg.out_dev);
        snprintf(out_name, sizeof(out_name), "%s", nm ? nm : "default");
        out_dev = open_dev(0, nm, &out_frames);
        if (out_dev) SDL_PauseAudioDevice(out_dev, 0);
    }
    if (!in_dev && strcmp(cfg.in_dev, "none") != 0) {
        const char *nm = pick(1, cfg.in_dev);
        {
            snprintf(in_name, sizeof(in_name), "%s", nm ? nm : "default");
            int f = 0;
            SDL_AudioDeviceID id = open_dev(1, nm, &f);
            if (id) {
                if (out_dev) SDL_LockAudioDevice(out_dev);
                __atomic_store_n(&ring_r, __atomic_load_n(&ring_w, __ATOMIC_ACQUIRE), __ATOMIC_RELEASE);
                priming = 1;
                in_frames = f;
                in_dev = id;
                if (out_dev) SDL_UnlockAudioDevice(out_dev);
                SDL_PauseAudioDevice(in_dev, 0);
            }
        }
    }
}

void audio_start(const AudioConfig *c)
{
    cfg = *c;
    if (cfg.frames < 64) cfg.frames = 64;
    if (cfg.frames > 2048) cfg.frames = 2048;
    rate = cfg.rate > 0 ? cfg.rate : 48000;
    try_open();
}

void audio_poll(double now)
{
    if (in_dev && out_dev) return;
    if (now < next_try) return;
    next_try = now + 3.0;
    try_open();
}

void audio_device_event(int added, int iscapture, unsigned id)
{
    if (added) { next_try = 0; return; }
    if (iscapture && id == in_dev) {
        if (out_dev) SDL_LockAudioDevice(out_dev);
        SDL_AudioDeviceID d = in_dev;
        in_dev = 0;
        if (out_dev) SDL_UnlockAudioDevice(out_dev);
        SDL_CloseAudioDevice(d);
        printf("input unplugged\n");
    } else if (!iscapture && id == out_dev) {
        SDL_CloseAudioDevice(out_dev);
        out_dev = 0;
        printf("output unplugged\n");
    }
    next_try = 0;
}

void audio_stop(void)
{
    if (in_dev) { SDL_CloseAudioDevice(in_dev); in_dev = 0; }
    if (out_dev) { SDL_CloseAudioDevice(out_dev); out_dev = 0; }
}

void audio_status(AudioStatus *s)
{
    s->in_ok = in_dev != 0;
    s->out_ok = out_dev != 0;
    snprintf(s->in_name, sizeof(s->in_name), "%s", in_dev ? in_name : "-");
    snprintf(s->out_name, sizeof(s->out_name), "%s", out_dev ? out_name : "-");
    s->rate = rate;
    s->frames = out_frames;
    s->load = load;
    s->dropouts = dropouts;
    int chunk = in_frames > out_frames ? in_frames : out_frames;
    s->latency_ms = (float)(in_frames + out_frames + chunk + 32) * 1000.f / (float)rate;
}

void audio_lock(void) { if (out_dev) SDL_LockAudioDevice(out_dev); }
void audio_unlock(void) { if (out_dev) SDL_UnlockAudioDevice(out_dev); }
