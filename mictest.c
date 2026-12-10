/* SKIFF - MIC TEST (see mictest.h)
 *
 * The mic is opened exactly the way SKIFF opens its input (48 kHz, float,
 * stereo, through SDL), so the test shows what CATCH will get later. While it
 * records, the kernel's own note of the real hardware format is copied too
 * (/proc/asound/.../hw_params), since SDL may be converting behind the scenes. */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <glob.h>
#include <time.h>
#include "mictest.h"
#include "draw.h"
#include "log.h"

#define RATE      48000
#define BLOCK     512
#define WARM_S    1.0      /* opening the mic: often a thump, not counted */
#define QUIET_S   3.0      /* stay quiet: the background hiss */
#define SOUND_S   8.0      /* make sound: talk, hum, clap */
#define TOTAL_S   (WARM_S + QUIET_S + SOUND_S)
#define MAX_FRAMES ((int)((TOTAL_S + 2.0) * RATE))

static float *rec;                     /* interleaved stereo, as the mic delivered it */
static volatile int rec_n;             /* frames so far */
static volatile int recording;
static volatile float live_peak;       /* for the meter */
static volatile Uint64 cb_first, cb_last, cb_max_gap;
static volatile int cb_count, cb_frames_min = 1 << 30, cb_frames_max;
static int in_ch = 2, in_s16;          /* what the open device delivers: channels, 16-bit or float */

static const Col BG = { 10, 10, 12 }, PANEL = { 30, 31, 35 }, EDGE_C = { 62, 63, 70 }, SILK = { 232, 232, 236 },
                 GREY = { 140, 140, 146 }, ORANGE = { 255, 170, 70 }, GREEN = { 90, 230, 120 }, AMBER = { 255, 190, 60 },
                 RED = { 255, 70, 50 }, TEAL = { 90, 200, 210 };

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

static void capture_cb(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    Uint64 now = SDL_GetPerformanceCounter();
    int frames;
    if (cb_count == 0) cb_first = now;
    else if (now - cb_last > cb_max_gap) cb_max_gap = now - cb_last;
    cb_last = now;
    cb_count++;
    int bytes = in_s16 ? 2 : 4;
    frames = len / (in_ch * bytes);
    float pk = 0;
    int n = rec_n, room = MAX_FRAMES - n, keep = recording ? (frames < room ? frames : room) : 0;
    for (int i = 0; i < frames; i++) {
        float lr[2];
        for (int c = 0; c < 2; c++) {
            int k = i * in_ch + (in_ch > 1 ? c : 0);   /* mono: the same on both sides */
            lr[c] = in_s16 ? ((const Sint16 *)stream)[k] / 32768.f : ((const float *)stream)[k];
            if (fabsf(lr[c]) > pk) pk = fabsf(lr[c]);
        }
        if (i < keep) { rec[(size_t)(n + i) * 2] = lr[0]; rec[(size_t)(n + i) * 2 + 1] = lr[1]; }
    }
    live_peak = pk;
    if (frames < cb_frames_min) cb_frames_min = frames;
    if (frames > cb_frames_max) cb_frames_max = frames;
    if (keep > 0) rec_n = n + keep;
}

/* ---------- measuring ---------- */

typedef struct {
    double rms[2], peak[2], dc[2];
    int clipped;
    double loudest100;       /* the loudest tenth of a second, both sides */
    double low_share, high_share;   /* of the energy: below 200 Hz, above 5 kHz (left side) */
    double side_diff;        /* how different L and R are, relative to L, in dB */
    int frames;
} Region;

static double db(double v) { return v > 1e-10 ? 20.0 * log10(v) : -200.0; }

static void measure(int a, int b, Region *r)
{
    memset(r, 0, sizeof(*r));
    if (a < 0) a = 0;
    if (b > rec_n) b = rec_n;
    if (b <= a) return;
    int n = b - a;
    r->frames = n;
    double sum[2] = { 0, 0 }, sq[2] = { 0, 0 }, dsq = 0;
    for (int i = a; i < b; i++)
        for (int c = 0; c < 2; c++) {
            double x = rec[2 * i + c];
            sum[c] += x; sq[c] += x * x;
            if (fabs(x) > r->peak[c]) r->peak[c] = fabs(x);
            if (fabs(x) >= 0.999) r->clipped++;
        }
    for (int i = a; i < b; i++) { double d = rec[2 * i] - rec[2 * i + 1]; dsq += d * d; }
    for (int c = 0; c < 2; c++) {
        r->dc[c] = sum[c] / n;
        double var = sq[c] / n - r->dc[c] * r->dc[c];   /* the hiss without the offset */
        r->rms[c] = sqrt(var > 0 ? var : 0);
    }
    r->side_diff = db(sqrt(dsq / n)) - db(sqrt(sq[0] / n));
    /* loudest 100 ms */
    int w = RATE / 10;
    for (int s = a; s + w <= b; s += w / 2) {
        double e = 0;
        for (int i = s; i < s + w; i++) e += 0.5 * (rec[2 * i] * rec[2 * i] + rec[2 * i + 1] * rec[2 * i + 1]);
        double v = sqrt(e / w);
        if (v > r->loudest100) r->loudest100 = v;
    }
    /* rough tone: how much is deep, how much is bright */
    double klo = 1.0 - exp(-2.0 * M_PI * 200.0 / RATE), khi = 1.0 - exp(-2.0 * M_PI * 5000.0 / RATE);
    double lo = 0, hi5 = 0, elo = 0, ehi = 0, etot = 0;
    for (int i = a; i < b; i++) {
        double x = rec[2 * i] - r->dc[0];
        lo += klo * (x - lo);
        hi5 += khi * (x - hi5);
        double h = x - hi5;
        elo += lo * lo; ehi += h * h; etot += x * x;
    }
    if (etot > 0) { r->low_share = elo / etot; r->high_share = ehi / etot; }
}

/* ---------- files ---------- */

static void put16(FILE *f, int v) { fputc(v & 255, f); fputc((v >> 8) & 255, f); }
static void put32(FILE *f, unsigned v) { put16(f, (int)(v & 0xffff)); put16(f, (int)(v >> 16)); }

static int write_wav(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    unsigned data = (unsigned)rec_n * 4;
    fwrite("RIFF", 1, 4, f); put32(f, 36 + data); fwrite("WAVE", 1, 4, f);
    fwrite("fmt ", 1, 4, f); put32(f, 16); put16(f, 1); put16(f, 2); put32(f, RATE); put32(f, RATE * 4); put16(f, 4); put16(f, 16);
    fwrite("data", 1, 4, f); put32(f, data);
    for (int i = 0; i < rec_n * 2; i++) {
        float x = rec[i];
        if (x > 1.f) x = 1.f;
        if (x < -1.f) x = -1.f;
        put16(f, (int)lrintf(x * 32767.f));
    }
    return fclose(f) == 0;
}

static void append_file(FILE *out, const char *path, int maxlines)
{
    FILE *f = fopen(path, "r");
    if (!f) { fprintf(out, "  (can't read %s)\n", path); return; }
    char line[256];
    int n = 0;
    while (n < maxlines && fgets(line, sizeof(line), f)) { fprintf(out, "  %s", line); n++; }
    fclose(f);
}

static void append_cmd(FILE *out, const char *cmd, int maxlines)
{
    FILE *p = popen(cmd, "r");
    if (!p) { fprintf(out, "  (couldn't run)\n"); return; }
    char line[256];
    int n = 0;
    while (fgets(line, sizeof(line), p)) if (n++ < maxlines) fprintf(out, "  %s", line);
    if (n > maxlines) fprintf(out, "  ... %d more lines\n", n - maxlines);
    if (n == 0) fprintf(out, "  (nothing, or not on this system)\n");
    pclose(p);
}

/* ---------- screen ---------- */

static void panel(const char *title)
{
    dr_blend(0, 0, SCR_W, SCR_H, BG, 1.f);
    dr_round(36, 36, SCR_W - 72, SCR_H - 72, 10, PANEL, 1.f);
    dr_round_line(36, 36, SCR_W - 72, SCR_H - 72, 10, EDGE_C, 1.f);
    dr_text_c(SCR_W / 2, 58, title, 2, SILK, 1.f);
    dr_hline(60, SCR_W - 60, 84, EDGE_C, 1.f);
}

static void meter(int y, float peak)
{
    int x = 80, w = SCR_W - 160, h = 14;
    dr_round(x, y, w, h, 4, col(16, 16, 19), 1.f);
    double d = db(peak);
    float t = (float)((d + 72.0) / 72.0);
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    Col c = d > -3 ? RED : d > -12 ? AMBER : GREEN;
    if (t > 0.01f) dr_round(x, y, (int)(w * t) < 6 ? 6 : (int)(w * t), h, 4, c, 0.9f);
    dr_text(x, y + h + 6, "-72", 1, GREY, 0.8f);
    dr_text_r(x + w, y + h + 6, "0 DB", 1, GREY, 0.8f);
}

static void draw_recording(double t, float peak, int adapter, int got_any)
{
    panel("MIC TEST");
    const char *big, *small;
    double left;
    Col c;
    if (t < WARM_S) { big = "GETTING READY"; small = "HOLD STILL, NO BUTTONS"; left = WARM_S - t; c = GREY; }
    else if (t < WARM_S + QUIET_S) { big = "STAY QUIET"; small = "LISTENING TO THE ROOM'S BACKGROUND HISS"; left = WARM_S + QUIET_S - t; c = TEAL; }
    else { big = "NOW MAKE SOUND"; small = "TALK, HUM, CLAP, TAP NEAR THE MIC"; left = TOTAL_S - t; c = ORANGE; }
    if (left < 0) left = 0;
    dr_text_c(SCR_W / 2, 122, big, 3, c, 1.f);
    dr_text_c(SCR_W / 2, 160, small, 1, SILK, 0.85f);
    char b[32];
    snprintf(b, sizeof(b), "%d", (int)ceil(left));
    dr_text_c(SCR_W / 2, 186, b, 3, SILK, 1.f);
    meter(236, peak);
    /* progress through the whole test */
    int x = 80, w = SCR_W - 160, y = 286;
    dr_round(x, y, w, 6, 3, col(60, 60, 66), 1.f);
    float p = (float)(t / TOTAL_S);
    if (p > 1) p = 1;
    if (p > 0.01f) dr_round(x, y, (int)(w * p) < 6 ? 6 : (int)(w * p), 6, 3, c, 1.f);
    if (!got_any && t > 0.5) dr_text_c(SCR_W / 2, 306, "NOTHING IS COMING IN FROM THE MIC YET", 1, AMBER, 1.f);
    else if (adapter) dr_text_c(SCR_W / 2, 306, "ADAPTER PLUGGED IN - TESTING THE BRICK'S OWN MIC", 1, GREY, 0.9f);
    else dr_text_c(SCR_W / 2, 306, "NOTHING PLAYS BACK, SO NO FEEDBACK", 1, GREY, 0.8f);
}

typedef struct { char line[6][64]; Col c[6]; int n; int ok; } Summary;

static void draw_done(const Summary *s, double t)
{
    panel(s->ok ? "MIC TEST: DONE" : "MIC TEST: PROBLEM");
    for (int i = 0; i < s->n; i++) dr_text(76, 112 + i * 26, s->line[i], 1, s->c[i], 1.f);
    dr_text_c(SCR_W / 2, 280, s->ok ? "SAVED: MICTEST.WAV + MICTEST-REPORT.TXT" : "SAVED: MICTEST-REPORT.TXT", 1, SILK, 0.9f);
    dr_text_c(SCR_W / 2, 296, "IN THE SKIFF FOLDER - SEND THE REPORT TO CLAUDE", 1, GREY, 0.9f);
    float a = 0.55f + 0.45f * (float)sin(t * 2.5);
    dr_text_c(SCR_W / 2, 322, "PRESS ANY BUTTON TO FINISH", 1, ORANGE, a);
}

/* ---------- the test ---------- */

int mictest_run(uint32_t *fb, void (*present)(void), volatile int *running)
{
    dr_target(fb);
    nlog("MIC TEST");
    rec = malloc((size_t)MAX_FRAMES * 2 * sizeof(float));
    if (!rec) return 1;

    /* pick the Brick's own mic: anything that isn't a USB device, else the default */
    int ni = SDL_GetNumAudioDevices(1), adapter = 0;
    const char *chosen = NULL;
    nlog("SDL inputs (%d):", ni);
    for (int i = 0; i < ni; i++) {
        const char *d = SDL_GetAudioDeviceName(i, 1);
        nlog("  %s", d ? d : "?");
        if (!d) continue;
        if (has_ci(d, "usb")) adapter = 1;
        else if (!chosen) chosen = d;
    }
    char chosen_name[128];
    snprintf(chosen_name, sizeof(chosen_name), "%s", chosen ? chosen : "(system default)");

    /* ways to open it, most like SKIFF first. The first that opens is used.
     * dev: the ALSA device SDL should open (NULL: the one SDL picked by name) */
    static const struct { const char *dev; int s16, ch, samples; } WAYS[] = {
        { NULL, 0, 2, BLOCK },               /* exactly how SKIFF opens it */
        { "default", 1, 2, 1024 }, { "default", 1, 1, 1024 },
        { "plughw:0,0", 0, 2, BLOCK }, { "plughw:0,0", 1, 2, 1024 }, { "plughw:0,0", 1, 1, 1024 },
        { "hw:0,0", 1, 2, 1024 }, { "hw:0,0", 1, 2, 512 }, { "hw:0,0", 1, 1, 1024 },
        { "default", 1, 2, 2048 }, { "plughw:0,0", 1, 2, 2048 }, { "hw:0,0", 1, 2, 2048 },
        { "plughw:0,0", 1, 2, 4096 }, { "hw:0,0", 1, 2, 4096 },
    };
    const int nways = (int)(sizeof(WAYS) / sizeof(WAYS[0]));
    char tried[nways][160];
    int ntried = 0, way = -1;
    SDL_AudioSpec want, have;
    SDL_AudioDeviceID dev = 0;
    char open_err[200] = "";
    for (int k = 0; k < nways && !dev && *running; k++) {
        dr_target(fb);
        panel("MIC TEST");
        dr_text_c(SCR_W / 2, 150, "FINDING A WAY TO OPEN THE MIC", 2, SILK, 1.f);
        char b[32]; snprintf(b, sizeof(b), "TRY %d OF %d", k + 1, nways);
        dr_text_c(SCR_W / 2, 190, b, 1, GREY, 1.f);
        present();
        SDL_zero(want); SDL_zero(have);
        want.freq = RATE; want.format = WAYS[k].s16 ? AUDIO_S16SYS : AUDIO_F32SYS;
        want.channels = (Uint8)WAYS[k].ch; want.samples = (Uint16)WAYS[k].samples;
        want.callback = capture_cb;
        in_ch = WAYS[k].ch; in_s16 = WAYS[k].s16;
        if (WAYS[k].dev) setenv("AUDIODEV", WAYS[k].dev, 1);
        dev = SDL_OpenAudioDevice(WAYS[k].dev ? NULL : chosen, 1, &want, &have, 0);
        if (WAYS[k].dev) unsetenv("AUDIODEV");
        snprintf(tried[ntried++], sizeof(tried[0]), "%-12s %s %dch %4d frames: %s",
                 WAYS[k].dev ? WAYS[k].dev : "(as SKIFF)", WAYS[k].s16 ? "16-bit" : "float ", WAYS[k].ch, WAYS[k].samples,
                 dev ? "OPENED" : SDL_GetError());
        nlog("  %s", tried[ntried - 1]);
        if (dev) way = k;
        else if (k == 0) snprintf(open_err, sizeof(open_err), "%s", SDL_GetError());
    }
    nlog("mic open: %s", dev ? "yes" : "NO");

    char hw[4096] = "";
    int hw_done = 0;
    Uint64 t0 = SDL_GetPerformanceCounter();
    double freq = (double)SDL_GetPerformanceFrequency();
    if (dev) { recording = 1; SDL_PauseAudioDevice(dev, 0); }

    /* record: the countdown runs on the mic's own sample count, so it's exact */
    while (dev && *running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) if (e.type == SDL_QUIT) *running = 0;
        double wall = (double)(SDL_GetPerformanceCounter() - t0) / freq;
        double t = cb_count ? (double)rec_n / RATE : 0;
        if (!hw_done && t > WARM_S + 1.0) {   /* the device is running: note its real format */
            hw_done = 1;
            glob_t g;
            if (glob("/proc/asound/card*/pcm*c/sub*/hw_params", 0, NULL, &g) == 0) {
                for (size_t i = 0; i < g.gl_pathc; i++) {
                    FILE *f = fopen(g.gl_pathv[i], "r");
                    if (!f) continue;
                    char buf[512];
                    size_t k = fread(buf, 1, sizeof(buf) - 1, f);
                    buf[k] = 0;
                    fclose(f);
                    if (!strncmp(buf, "closed", 6)) continue;
                    size_t used = strlen(hw);
                    snprintf(hw + used, sizeof(hw) - used, "  %s:\n%s", g.gl_pathv[i], buf);
                }
                globfree(&g);
            }
        }
        if (t >= TOTAL_S || rec_n >= MAX_FRAMES) break;
        if (wall > TOTAL_S + 8.0) break;                 /* the mic stopped delivering */
        if (cb_count == 0 && wall > 5.0) break;          /* it never started */
        static float shown;
        shown = live_peak > shown ? live_peak : shown * 0.9f;
        draw_recording(cb_count ? t : 0, shown, adapter, cb_count > 0);
        present();
        SDL_Delay(30);
    }
    recording = 0;
    double wall_total = (double)(SDL_GetPerformanceCounter() - t0) / freq;
    if (dev) SDL_CloseAudioDevice(dev);
    if (!*running) { free(rec); return 1; }

    /* ---------- measure ---------- */
    int w0 = (int)(WARM_S * RATE), q0 = w0 + RATE / 4, q1 = (int)((WARM_S + QUIET_S) * RATE), s1 = (int)(TOTAL_S * RATE);
    Region warm, quiet, sound;
    measure(0, w0, &warm);
    measure(q0, q1, &quiet);
    measure(q1, s1, &sound);
    double span = cb_count > 1 ? (double)(cb_last - cb_first) / freq : 0;
    double eff_rate = span > 0 ? (double)(rec_n - cb_frames_max) / span : 0;   /* the last block's frames came after the clock stopped */
    double gap_ms = (double)cb_max_gap / freq * 1000.0;
    int complete = rec_n >= s1;
    double hiss = db((quiet.rms[0] + quiet.rms[1]) / 2);
    double loud = db(sound.loudest100);
    double pk = db(sound.peak[0] > sound.peak[1] ? sound.peak[0] : sound.peak[1]);
    int heard = complete && loud > hiss + 12.0;
    const char *chan;
    if (!complete) chan = "?";
    else if (way >= 0 && WAYS[way].ch == 1) chan = "MONO (OPENED AS ONE CHANNEL)";
    else if (db(sound.rms[1]) < -100 && db(sound.rms[0]) > -100) chan = "LEFT ONLY (RIGHT SILENT)";
    else if (db(sound.rms[0]) < -100 && db(sound.rms[1]) > -100) chan = "RIGHT ONLY (LEFT SILENT)";
    else if (sound.side_diff < -60) chan = "MONO (BOTH SIDES THE SAME)";
    else chan = "STEREO (SIDES DIFFER)";

    /* ---------- files ---------- */
    int wav_ok = rec_n > 0 && write_wav("mictest.wav");
    FILE *f = fopen("mictest-report.txt", "w");
    if (f) {
        time_t now = time(NULL);
        fprintf(f, "SKIFF MIC TEST - %s", ctime(&now));
        fprintf(f, "platform: %s\n\n", getenv("SKIFF_PLATFORM") ? getenv("SKIFF_PLATFORM") : "(knulli / not set)");
        fprintf(f, "IN SHORT\n");
        fprintf(f, "  mic opened:        %s\n", dev ? "yes" : "NO");
        if (!dev) fprintf(f, "  why not:           %s\n", open_err);
        fprintf(f, "  recording:         %s (%.2f s of %.1f)\n", complete ? "complete" : "INCOMPLETE", rec_n / (double)RATE, TOTAL_S);
        fprintf(f, "  heard you:         %s\n", heard ? "yes" : "no / very quiet");
        fprintf(f, "  channels:          %s\n", chan);
        fprintf(f, "  background hiss:   %.1f dBFS\n", hiss);
        fprintf(f, "  loudest moment:    %.1f dBFS (peak %.1f)\n", loud, pk);
        fprintf(f, "  clipped samples:   %d\n", sound.clipped);
        fprintf(f, "  wav written:       %s\n\n", wav_ok ? "mictest.wav" : "no");

        fprintf(f, "DEVICE\n");
        fprintf(f, "  driver: %s\n", SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?");
        fprintf(f, "  inputs SDL lists (%d):\n", ni);
        for (int i = 0; i < ni; i++) fprintf(f, "    %s\n", SDL_GetAudioDeviceName(i, 1) ? SDL_GetAudioDeviceName(i, 1) : "?");
        fprintf(f, "  used: %s%s\n", chosen_name, adapter ? "  (a USB adapter was plugged in too)" : "");
        fprintf(f, "  ways tried:\n");
        for (int k = 0; k < ntried; k++) fprintf(f, "    %s\n", tried[k]);
        if (way >= 0) fprintf(f, "  recorded with: way %d\n", way + 1);
        if (dev) fprintf(f, "  SDL gave:  %d Hz, format 0x%x, %d ch, %d frames\n", have.freq, have.format, have.channels, have.samples);
        fprintf(f, "  hardware format while recording (kernel):\n%s\n", hw[0] ? hw : "  (none found)\n");

        fprintf(f, "TIMING\n");
        fprintf(f, "  blocks: %d, %d..%d frames each\n", cb_count, cb_frames_min == (1 << 30) ? 0 : cb_frames_min, cb_frames_max);
        fprintf(f, "  longest wait between blocks: %.1f ms\n", gap_ms);
        fprintf(f, "  measured speed: %.0f Hz (%+.0f ppm vs %d)\n", eff_rate, eff_rate > 0 ? (eff_rate / RATE - 1) * 1e6 : 0, RATE);
        fprintf(f, "  wall time: %.2f s\n\n", wall_total);

        const char *names[3] = { "OPENING (0-1 s)", "QUIET (1.25-4 s)", "SOUND (4-12 s)" };
        Region *rg[3] = { &warm, &quiet, &sound };
        for (int k = 0; k < 3; k++) {
            Region *r = rg[k];
            fprintf(f, "%s\n", names[k]);
            if (!r->frames) { fprintf(f, "  (no audio)\n\n"); continue; }
            fprintf(f, "  rms   L %.1f  R %.1f dBFS\n", db(r->rms[0]), db(r->rms[1]));
            fprintf(f, "  peak  L %.1f  R %.1f dBFS\n", db(r->peak[0]), db(r->peak[1]));
            fprintf(f, "  dc    L %+.5f  R %+.5f\n", r->dc[0], r->dc[1]);
            fprintf(f, "  L-R difference: %.1f dB below L\n", -r->side_diff);
            fprintf(f, "  loudest 100 ms: %.1f dBFS\n", db(r->loudest100));
            fprintf(f, "  energy below 200 Hz: %.1f%%, above 5 kHz: %.1f%% (rough)\n", r->low_share * 100, r->high_share * 100);
            fprintf(f, "  clipped: %d\n\n", r->clipped);
        }

        fprintf(f, "WHO HAS THE SOUND CARD OPEN (after the test)\n");
        append_cmd(f, "for p in /proc/[0-9]*; do for d in $p/fd/*; do l=$(readlink $d 2>/dev/null); case \"$l\" in /dev/snd/*) echo \"${p#/proc/} $(tr '\\0' ' ' < $p/cmdline 2>/dev/null) -> $l\";; esac; done; done 2>/dev/null", 40);
        fprintf(f, "\nCAPTURE STATUS\n");
        append_cmd(f, "for s in /proc/asound/card*/pcm*c/sub*/status; do echo \"$s: $(tr '\\n' ' ' < $s)\"; done 2>&1", 20);
        fprintf(f, "\nARECORD (the system's own recorder, 1 second each)\n");
        append_cmd(f, "command -v arecord || echo 'no arecord here'", 2);
        append_cmd(f, "arecord -l 2>&1", 12);
        append_cmd(f, "for d in default plughw:0,0 hw:0,0; do for c in 2 1; do printf '%s %sch: ' $d $c; arecord -D $d -f S16_LE -r 48000 -c $c -d 1 /tmp/skiff-arec.wav >/tmp/skiff-arec.txt 2>&1 && echo OK || tr '\\n' ' ' < /tmp/skiff-arec.txt; echo; done; done; rm -f /tmp/skiff-arec.wav /tmp/skiff-arec.txt", 20);
        fprintf(f, "\nALSA SETTINGS FILES\n");
        append_cmd(f, "ls -l /etc/asound.conf /usr/share/alsa/alsa.conf /etc/alsa 2>&1; cat /etc/asound.conf 2>/dev/null", 60);
        fprintf(f, "\nSOUND CARDS\n");
        append_file(f, "/proc/asound/cards", 20);
        fprintf(f, "\nPCM DEVICES\n");
        append_file(f, "/proc/asound/pcm", 20);
        fprintf(f, "\nMIXER (mic gain lives here, if anywhere)\n");
        append_cmd(f, "amixer scontents 2>&1", 160);
        fclose(f);
    }
    nlog("mic test: %s, heard %d, hiss %.1f, loud %.1f, %s", complete ? "complete" : "incomplete", heard, hiss, loud, chan);

    /* ---------- the result ---------- */
    Summary s;
    memset(&s, 0, sizeof(s));
    s.ok = dev && complete;
#define ADD(c_, ...) do { snprintf(s.line[s.n], sizeof(s.line[0]), __VA_ARGS__); s.c[s.n] = (c_); s.n++; } while (0)
    if (!dev) {
        ADD(RED, "THE MIC WOULDN'T OPEN, %d WAYS TRIED", ntried);
        ADD(GREY, "%.60s", open_err);
        ADD(SILK, "THE REPORT NOTES WHY - SEND IT TO CLAUDE");
    } else if (!complete) {
        ADD(RED, "THE MIC STOPPED SENDING SOUND");
        ADD(GREY, "GOT %.1f OF %.0f SECONDS", rec_n / (double)RATE, TOTAL_S);
    } else {
        ADD(heard ? GREEN : AMBER, heard ? "HEARD YOU: YES" : "HEARD YOU: BARELY - MIC MAY BE MUTED OR LOW");
        ADD(SILK, "LOUDEST MOMENT:  %.0f DB", loud);
        ADD(SILK, "BACKGROUND HISS: %.0f DB", hiss);
        ADD(SILK, "CHANNELS: %s", chan);
        ADD(fabs(eff_rate - RATE) < RATE * 0.002 ? SILK : AMBER, "SPEED: %.0f HZ", eff_rate);
        if (sound.clipped) ADD(AMBER, "TOO LOUD IN PLACES (%d CLIPPED SAMPLES)", sound.clipped);
    }
#undef ADD
    /* any button finishes; presses during the test don't count */
    { SDL_Event e; while (SDL_PollEvent(&e)) if (e.type == SDL_QUIT) *running = 0; }
    double d0 = (double)SDL_GetPerformanceCounter() / freq;
    while (*running) {
        SDL_Event e;
        int go = 0;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) *running = 0;
            if (e.type == SDL_KEYDOWN || e.type == SDL_JOYBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONDOWN) go = 1;
        }
        double t = (double)SDL_GetPerformanceCounter() / freq - d0;
        if (go || t > 120.0) break;
        draw_done(&s, t);
        present();
        SDL_Delay(33);
    }
    free(rec);
    return s.ok ? 0 : 1;
}
