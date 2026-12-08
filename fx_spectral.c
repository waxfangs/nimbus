/* Tacklebox - spectral: SMEAR (spectral blur)
 * The sound is split into 512 frequency bands many times a second; each band's
 * loudness is smoothed over time (and across neighbouring bands), so notes
 * smear and bleed into one another like wet paint. */
#include <stdlib.h>
#include "fx.h"
#include "dsp.h"

#define SB_N 1024
#define SB_HOP 256
#define SB_BINS (SB_N / 2 + 1)

/* ---------- a small radix-2 FFT (in place, complex) ---------- */

static float tw_re[SB_N / 2], tw_im[SB_N / 2];
static int bitrev[SB_N];
static int fft_ready;

static void fft_init(void)
{
    if (fft_ready) return;
    for (int i = 0; i < SB_N / 2; i++) { tw_re[i] = cosf(TAU * i / SB_N); tw_im[i] = -sinf(TAU * i / SB_N); }
    int bits = 0;
    while ((1 << bits) < SB_N) bits++;
    for (int i = 0; i < SB_N; i++) {
        int r = 0;
        for (int b = 0; b < bits; b++) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
        bitrev[i] = r;
    }
    fft_ready = 1;
}

static void fft(float *re, float *im)
{
    for (int i = 0; i < SB_N; i++) {
        int j = bitrev[i];
        if (j > i) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= SB_N; len <<= 1) {
        int half = len >> 1, step = SB_N / len;
        for (int i = 0; i < SB_N; i += len)
            for (int k = 0; k < half; k++) {
                float wr = tw_re[k * step], wi = tw_im[k * step];
                int a = i + k, b = a + half;
                float xr = re[b] * wr - im[b] * wi, xi = re[b] * wi + im[b] * wr;
                re[b] = re[a] - xr; im[b] = im[a] - xi;
                re[a] += xr; im[a] += xi;
            }
    }
}

/* ---------- the effect ---------- */

typedef struct {
    float sr;
    float in[2][SB_N];
    float ola[2][SB_N];
    float ready[2][SB_HOP];
    int cnt;
    float win[SB_N];
    float re[SB_N], im[SB_N];
    float mag[2][SB_BINS], ph[2][SB_BINS], tmp[SB_BINS];
    Rng rng;
} SpecBlur;

static void *sb_create(float sr)
{
    fft_init();
    SpecBlur *s = calloc(1, sizeof(SpecBlur));
    if (!s) return NULL;
    s->sr = sr;
    for (int i = 0; i < SB_N; i++) s->win[i] = sqrtf(0.5f - 0.5f * cosf(TAU * i / SB_N));
    rng_seed(&s->rng, 0x5BEC);
    for (int c = 0; c < 2; c++) for (int k = 0; k < SB_BINS; k++) s->ph[c][k] = TAU * rng_f(&s->rng);
    return s;
}
static void sb_destroy(void *st) { free(st); }
static void sb_reset(void *st)
{
    SpecBlur *s = st;
    memset(s->in, 0, sizeof(s->in)); memset(s->ola, 0, sizeof(s->ola));
    memset(s->ready, 0, sizeof(s->ready)); memset(s->mag, 0, sizeof(s->mag));
    s->cnt = 0;
}

static void sb_frame(SpecBlur *s, float keep, float smear, float tone_hz)
{
    for (int i = 0; i < SB_N; i++) { s->re[i] = s->in[0][i] * s->win[i]; s->im[i] = s->in[1][i] * s->win[i]; }
    fft(s->re, s->im);   /* left and right ride together in one complex FFT */
    for (int k = 0; k < SB_BINS; k++) {
        int m = (SB_N - k) & (SB_N - 1);
        float lr = 0.5f * (s->re[k] + s->re[m]), li = 0.5f * (s->im[k] - s->im[m]);
        float rr = 0.5f * (s->im[k] + s->im[m]), ri = -0.5f * (s->re[k] - s->re[m]);
        float ml = sqrtf(lr * lr + li * li), mr = sqrtf(rr * rr + ri * ri);
        s->mag[0][k] += (ml - s->mag[0][k]) * (1.f - keep);
        s->mag[1][k] += (mr - s->mag[1][k]) * (1.f - keep);
    }
    /* smear across neighbouring bands */
    if (smear > 0.001f)
        for (int c = 0; c < 2; c++)
            for (int pass = 0; pass < 2; pass++) {
                for (int k = 0; k < SB_BINS; k++) {
                    float a = s->mag[c][k > 0 ? k - 1 : k], b = s->mag[c][k < SB_BINS - 1 ? k + 1 : k];
                    s->tmp[k] = s->mag[c][k] * (1.f - smear) + 0.5f * smear * (a + b);
                }
                memcpy(s->mag[c], s->tmp, sizeof(s->tmp));
            }
    /* rebuild with phases that simply keep turning: the sound sustains smoothly */
    float adv = TAU * SB_HOP / SB_N, binhz = s->sr / SB_N;
    for (int k = 0; k < SB_BINS; k++) {
        float f = k * binhz / tone_hz, tilt = 1.f / sqrtf(1.f + f * f * f * f);
        float y[2][2];
        for (int c = 0; c < 2; c++) {
            s->ph[c][k] += adv * k + 0.25f * rng_bi(&s->rng);
            if (s->ph[c][k] > 1000.f) s->ph[c][k] = fmodf(s->ph[c][k], TAU);
            float m = s->mag[c][k] * tilt;
            if (k == 0 || k == SB_BINS - 1) { y[c][0] = m; y[c][1] = 0; }
            else { y[c][0] = m * cosf(s->ph[c][k]); y[c][1] = m * sinf(s->ph[c][k]); }
        }
        /* Z = L + iR, and its mirror, so the inverse gives L and R back */
        s->re[k] = y[0][0] - y[1][1];
        s->im[k] = y[0][1] + y[1][0];
        if (k > 0 && k < SB_N / 2) {
            s->re[SB_N - k] = y[0][0] + y[1][1];
            s->im[SB_N - k] = -y[0][1] + y[1][0];
        }
    }
    /* inverse FFT via conjugates */
    for (int i = 0; i < SB_N; i++) s->im[i] = -s->im[i];
    fft(s->re, s->im);
    float scale = 0.5f / SB_N;   /* 1/N, and sqrt-Hann twice at 4x overlap sums to 2 */
    for (int i = 0; i < SB_N; i++) {
        s->ola[0][i] += s->re[i] * s->win[i] * scale;
        s->ola[1][i] += -s->im[i] * s->win[i] * scale;
    }
    for (int c = 0; c < 2; c++) {
        memcpy(s->ready[c], s->ola[c], sizeof(float) * SB_HOP);
        memmove(s->ola[c], s->ola[c] + SB_HOP, sizeof(float) * (SB_N - SB_HOP));
        memset(s->ola[c] + SB_N - SB_HOP, 0, sizeof(float) * SB_HOP);
        memmove(s->in[c], s->in[c] + SB_HOP, sizeof(float) * (SB_N - SB_HOP));
    }
}

static void sb_process(void *st, float *l, float *r, int n, const float *v)
{
    SpecBlur *s = st;
    /* v: blur s, smear, tone, mix */
    float keep = expf(-(float)SB_HOP / (v[0] * s->sr));
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    for (int i = 0; i < n; i++) {
        s->in[0][SB_N - SB_HOP + s->cnt] = l[i];
        s->in[1][SB_N - SB_HOP + s->cnt] = r[i];
        float ol = s->ready[0][s->cnt], orr = s->ready[1][s->cnt];
        if (++s->cnt == SB_HOP) { s->cnt = 0; sb_frame(s, keep, v[1] * 0.9f, v[2]); }
        l[i] = l[i] * dry + ol * wet;
        r[i] = r[i] * dry + orr * wet;
    }
}

const FxDef FX_SPECTRAL_BLUR = {
    .key = "spectral_blur", .name = "SMEAR", .about = "Smears notes into each other like wet paint",
    .category = CAT_STRANGE, .nparams = 4,
    .p = {
        { "BLUR",  0.05f, 12.f, 2.5f, CURVE_EXP, UNIT_SEC },
        { "SPREAD", 0.f, 1.f, 0.3f, CURVE_LIN, UNIT_PCT },
        { "TONE",  1000.f, 16000.f, 6000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",   0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 0.6f,
    .create = sb_create, .destroy = sb_destroy, .process = sb_process, .reset = sb_reset,
};
