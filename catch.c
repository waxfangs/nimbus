/* SKIFF - CATCH (see catch.h) */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include "catch.h"
#include "audio.h"
#include "log.h"

#define FADE 240                       /* 5 ms at 48 kHz: playback starts and stops without a click */

static int rate = 48000, max_frames;
static float *raw;                     /* the recording as it comes in: interleaved stereo */
static float *take;                    /* the kept take: one channel */
static volatile int raw_n, take_n;
static volatile int storing;           /* the capture callback keeps what it hears */
static volatile float level;
static float peaks[CATCH_MAX_PEAKS];
static volatile int npeaks;
static float peak_acc;
static int peak_cnt;

static SDL_AudioDeviceID mic;
static int in_ch = 2, in_s16;
static int state = CATCH_READY;
static volatile int is_open;
static int filled_note;
static char err[160], note[64];

/* playback, on the output thread */
static volatile int playing;
static volatile double play_at;        /* frames into the take */
static int fade_left, fading_out;

/* the mic's gain on the sunxi codec (Brick and Brick Pro); -1 if not found */
static int gain = -1, gain_max = 31, gain_before = -1;
#define GAIN_FILE "catch.txt"

/* ---------- the mic's gain (amixer) ---------- */

static int read_gain(void)
{
    FILE *p = popen("amixer sget 'MIC1 gain volume' 2>/dev/null", "r");
    if (!p) return -1;
    char line[200];
    int v = -1;
    while (fgets(line, sizeof(line), p)) {
        int a, b;
        char *q;
        if (sscanf(line, " Limits: %d - %d", &a, &b) == 2 && b > 0) gain_max = b;
        if ((q = strstr(line, "Mono:"))) { int x; if (sscanf(q, "Mono: %d", &x) == 1) v = x; }
    }
    pclose(p);
    return v;
}

static void write_gain(int v)
{
    char cmd[200];
    snprintf(cmd, sizeof(cmd), "amixer -q sset 'MIC1 gain volume' %d 2>/dev/null; amixer -q sset 'MIC2 gain volume' %d 2>/dev/null", v, v);
    if (system(cmd) != 0) nlog("catch: setting mic gain failed");
}

static int saved_gain(void)
{
    FILE *f = fopen(GAIN_FILE, "r");
    int v = -1;
    if (f) { if (fscanf(f, "gain %d", &v) != 1) v = -1; fclose(f); }
    return v;
}

static void save_gain(void)
{
    FILE *f = fopen(GAIN_FILE ".tmp", "w");
    if (!f) return;
    fprintf(f, "gain %d\n", gain);
    if (fclose(f) == 0) rename(GAIN_FILE ".tmp", GAIN_FILE);
}

int catch_gain(int *max) { if (max) *max = gain_max; return gain; }

void catch_gain_step(int dir)
{
    if (gain < 0) return;
    int g = gain + dir;
    if (g < 0) g = 0;
    if (g > gain_max) g = gain_max;
    if (g == gain) return;
    gain = g;
    write_gain(gain);
    save_gain();
}

/* ---------- the mic ---------- */

static void capture_cb(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    int frames = len / (in_ch * (in_s16 ? 2 : 4));
    int n = raw_n, keep = storing ? (frames < max_frames - n ? frames : max_frames - n) : 0;
    float pk = 0;
    for (int i = 0; i < frames; i++) {
        float lr[2];
        for (int c = 0; c < 2; c++) {
            int k = i * in_ch + (in_ch > 1 ? c : 0);
            lr[c] = in_s16 ? ((const Sint16 *)stream)[k] / 32768.f : ((const float *)stream)[k];
        }
        float a = fmaxf(fabsf(lr[0]), fabsf(lr[1]));
        if (a > pk) pk = a;
        if (i < keep) {
            raw[(size_t)(n + i) * 2] = lr[0];
            raw[(size_t)(n + i) * 2 + 1] = lr[1];
            if (a > peak_acc) peak_acc = a;
            if (++peak_cnt >= rate / CATCH_PEAKS_PER_S && npeaks < CATCH_MAX_PEAKS) {
                peaks[npeaks] = peak_acc;
                __atomic_store_n(&npeaks, npeaks + 1, __ATOMIC_RELEASE);
                peak_acc = 0; peak_cnt = 0;
            }
        }
    }
    level = pk;
    if (keep > 0) __atomic_store_n(&raw_n, n + keep, __ATOMIC_RELEASE);
}

static int has_ci(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < n && hay[i] && tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == n) return 1;
    }
    return 0;
}

/* The ways the MIC TEST tries, best first. The one that works is remembered. */
static const struct { const char *dev; int s16, ch, samples; } WAYS[] = {
    { NULL, 0, 2, 512 }, { "default", 1, 2, 1024 }, { "default", 1, 1, 1024 },
    { "plughw:0,0", 1, 2, 1024 }, { "hw:0,0", 1, 2, 1024 }, { "hw:0,0", 1, 1, 1024 },
    { "default", 1, 2, 2048 }, { "hw:0,0", 1, 2, 2048 },
};
#define NWAYS ((int)(sizeof(WAYS) / sizeof(WAYS[0])))
static int good_way = -1;

static int open_mic(void)
{
    const char *builtin = NULL;
    int ni = SDL_GetNumAudioDevices(1);
    for (int i = 0; i < ni && !builtin; i++) {
        const char *d = SDL_GetAudioDeviceName(i, 1);
        if (d && !has_ci(d, "usb")) builtin = d;
    }
    err[0] = 0;
    for (int t = 0; t < NWAYS; t++) {
        int k = good_way >= 0 ? (t == 0 ? good_way : t - (t <= good_way)) : t;   /* the one that worked last, first */
        SDL_AudioSpec want, have;
        SDL_zero(want); SDL_zero(have);
        want.freq = rate;
        want.format = WAYS[k].s16 ? AUDIO_S16SYS : AUDIO_F32SYS;
        want.channels = (Uint8)WAYS[k].ch;
        want.samples = (Uint16)WAYS[k].samples;
        want.callback = capture_cb;
        in_ch = WAYS[k].ch; in_s16 = WAYS[k].s16;
        if (WAYS[k].dev) setenv("AUDIODEV", WAYS[k].dev, 1);
        mic = SDL_OpenAudioDevice(WAYS[k].dev ? NULL : builtin, 1, &want, &have, 0);
        if (WAYS[k].dev) unsetenv("AUDIODEV");
        if (mic) {
            good_way = k;
            nlog("catch: mic open, way %d (%s, %s, %d ch, %d frames)", k + 1, WAYS[k].dev ? WAYS[k].dev : builtin ? builtin : "default",
                 in_s16 ? "16-bit" : "float", in_ch, WAYS[k].samples);
            SDL_PauseAudioDevice(mic, 0);
            return 1;
        }
        if (!err[0]) snprintf(err, sizeof(err), "%s", SDL_GetError());
        nlog("catch: way %d refused: %s", k + 1, SDL_GetError());
    }
    return 0;
}

static void close_mic(void)
{
    if (!mic) return;
    SDL_CloseAudioDevice(mic);
    mic = 0;
}

/* ---------- open / close ---------- */

void catch_open(float r)
{
    if (is_open) return;
    rate = r > 0 ? (int)r : 48000;
    max_frames = CATCH_MAX_S * rate;
    if (!raw) raw = malloc((size_t)max_frames * 2 * sizeof(float));
    if (!take) take = malloc((size_t)max_frames * sizeof(float));
    if (!raw || !take) { state = CATCH_NOMIC; snprintf(err, sizeof(err), "NOT ENOUGH MEMORY"); return; }
    audio_hold_input(1);               /* SKIFF's live input lets go: it may be this same mic */
    storing = 0;
    level = 0;
    if (!open_mic()) { state = CATCH_NOMIC; nlog("catch: no mic: %s", err); }
    else if (state == CATCH_NOMIC) state = take_n > 0 ? CATCH_TAKE : CATCH_READY;
    gain_before = gain = read_gain();
    if (gain >= 0) {
        int s = saved_gain();
        if (s >= 0 && s <= gain_max && s != gain) { gain = s; write_gain(gain); }
        nlog("catch: mic gain %d of %d (was %d)", gain, gain_max, gain_before);
    } else nlog("catch: no mic gain control here");
    is_open = 1;
}

void catch_close(void)
{
    if (!is_open) return;
    if (state == CATCH_REC) catch_stop();
    audio_lock();
    playing = 0;
    is_open = 0;
    audio_unlock();
    close_mic();
    if (gain_before >= 0 && gain != gain_before) write_gain(gain_before);   /* the system's own setting, back */
    audio_hold_input(0);
}

int catch_active(void) { return is_open; }
int catch_state(void) { return state; }
int catch_playing(void) { return playing; }
float catch_level(void) { return level; }
float catch_rec_seconds(void) { return (float)raw_n / (float)rate; }
float catch_take_seconds(void) { return (float)take_n / (float)rate; }
float catch_play_pos(void) { return take_n > 0 ? (float)(play_at / take_n) : 0.f; }
const char *catch_mic_error(void) { return err; }
const char *catch_mic_note(void) { return note; }
const float *catch_peaks(int *n) { *n = __atomic_load_n(&npeaks, __ATOMIC_ACQUIRE); return peaks; }
int catch_just_filled(void) { int f = filled_note; filled_note = 0; return f; }

/* ---------- recording ---------- */

void catch_record(void)
{
    if (!mic || state == CATCH_REC) return;
    audio_lock();
    playing = 0;
    audio_unlock();
    SDL_LockAudioDevice(mic);
    raw_n = 0;
    npeaks = 0;
    peak_acc = 0; peak_cnt = 0;
    storing = 1;
    SDL_UnlockAudioDevice(mic);
    take_n = 0;
    state = CATCH_REC;
}

/* Keep the take: one channel. The Brick Pro's mic is on the left only, so a side
 * that's far quieter than the other is left out; otherwise the two are mixed.
 * The tiny offset some mics have is taken off so the take sits on zero. */
static void keep_take(void)
{
    int n = raw_n;
    double e[2] = { 0, 0 };
    for (int i = 0; i < n; i++) { e[0] += raw[2 * i] * raw[2 * i]; e[1] += raw[2 * i + 1] * raw[2 * i + 1]; }
    double ratio = (e[0] + 1e-12) / (e[1] + 1e-12);
    int side = ratio > 100.0 ? 0 : ratio < 0.01 ? 1 : -1;   /* 20 dB apart: just the loud side */
    double sum = 0;
    for (int i = 0; i < n; i++) {
        float x = side == 0 ? raw[2 * i] : side == 1 ? raw[2 * i + 1] : 0.5f * (raw[2 * i] + raw[2 * i + 1]);
        take[i] = x;
        sum += x;
    }
    float dc = n > 0 ? (float)(sum / n) : 0.f;
    for (int i = 0; i < n; i++) take[i] -= dc;
    snprintf(note, sizeof(note), "%s", side == 0 ? "MIC: LEFT SIDE" : side == 1 ? "MIC: RIGHT SIDE" : "MIC: BOTH SIDES");
    /* the waveform, from the kept take */
    int per = rate / CATCH_PEAKS_PER_S, np = 0;
    for (int s = 0; s < n && np < CATCH_MAX_PEAKS; s += per, np++) {
        float pk = 0;
        for (int i = s; i < s + per && i < n; i++) if (fabsf(take[i]) > pk) pk = fabsf(take[i]);
        peaks[np] = pk;
    }
    npeaks = np;
    take_n = n;
    nlog("catch: take %.1f s, %s", n / (double)rate, note);
}

void catch_stop(void)
{
    if (state != CATCH_REC) return;
    if (mic) SDL_LockAudioDevice(mic);
    storing = 0;
    if (mic) SDL_UnlockAudioDevice(mic);
    if (raw_n < rate / 10) {           /* under a tenth of a second: nothing worth keeping */
        raw_n = 0; npeaks = 0; take_n = 0;
        state = CATCH_READY;
        return;
    }
    keep_take();
    state = CATCH_TAKE;
    catch_play_toggle();               /* hear it straight away */
}

void catch_poll(double now)
{
    (void)now;
    if (state == CATCH_REC && raw_n >= max_frames) { filled_note = 1; catch_stop(); }
}

/* ---------- playback ---------- */

void catch_play_toggle(void)
{
    if (state != CATCH_TAKE || take_n <= 0) return;
    audio_lock();
    if (playing && !fading_out) { fading_out = 1; fade_left = FADE; }
    else { play_at = 0; playing = 1; fading_out = 0; fade_left = FADE; }
    audio_unlock();
}

void catch_fill(float *l, float *r, int n)
{
    int i = 0;
    if (playing) {
        int pos = (int)play_at;
        for (; i < n; i++) {
            if (pos >= take_n) { playing = 0; break; }
            float g = 1.f;
            if (fade_left > 0) {
                g = fading_out ? (float)fade_left / FADE : 1.f - (float)fade_left / FADE;
                if (--fade_left == 0 && fading_out) { playing = 0; fading_out = 0; l[i] = r[i] = 0; i++; break; }
            }
            int tail = take_n - pos;           /* the end of the take fades too */
            if (tail < FADE) g *= (float)tail / FADE;
            l[i] = r[i] = take[pos++] * g;
        }
        play_at = pos;
    }
    for (; i < n; i++) l[i] = r[i] = 0.f;
}
