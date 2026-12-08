/* Tacklebox - spectral: SMEAR (spectral blur), STRETCH and PRISM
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

/* ======================= a bigger FFT for STRETCH and PRISM ======================= */

#define SP_N 2048
#define SP_HOP 512
#define SP_BINS (SP_N / 2 + 1)

static float tw2_re[SP_N / 2], tw2_im[SP_N / 2], hann2[SP_N];
static int bitrev2[SP_N];
static int fft2_ready;

static void fft2_init(void)
{
    if (fft2_ready) return;
    for (int i = 0; i < SP_N / 2; i++) { tw2_re[i] = cosf(TAU * i / SP_N); tw2_im[i] = -sinf(TAU * i / SP_N); }
    for (int i = 0; i < SP_N; i++) hann2[i] = 0.5f - 0.5f * cosf(TAU * i / SP_N);
    int bits = 0;
    while ((1 << bits) < SP_N) bits++;
    for (int i = 0; i < SP_N; i++) {
        int r = 0;
        for (int b = 0; b < bits; b++) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
        bitrev2[i] = r;
    }
    fft2_ready = 1;
}

static void fft2(float *re, float *im)
{
    for (int i = 0; i < SP_N; i++) {
        int j = bitrev2[i];
        if (j > i) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= SP_N; len <<= 1) {
        int half = len >> 1, step = SP_N / len;
        for (int i = 0; i < SP_N; i += len)
            for (int k = 0; k < half; k++) {
                float wr = tw2_re[k * step], wi = tw2_im[k * step];
                int a = i + k, b = a + half;
                float xr = re[b] * wr - im[b] * wi, xi = re[b] * wi + im[b] * wr;
                re[b] = re[a] - xr; im[b] = im[a] - xi;
                re[a] += xr; im[a] += xi;
            }
    }
}

/* Left and right ride together in one complex FFT (L real, R imaginary). */
static inline void sp_split(const float *re, const float *im, int k, float *lr, float *li, float *rr, float *ri)
{
    int m = (SP_N - k) & (SP_N - 1);
    *lr = 0.5f * (re[k] + re[m]); *li = 0.5f * (im[k] - im[m]);
    *rr = 0.5f * (im[k] + im[m]); *ri = -0.5f * (re[k] - re[m]);
}
static inline void sp_join(float *re, float *im, int k, float lr, float li, float rr, float ri)
{
    if (k == 0 || k == SP_N / 2) { li = 0; ri = 0; }
    re[k] = lr - ri;
    im[k] = li + rr;
    if (k > 0 && k < SP_N / 2) { re[SP_N - k] = lr + ri; im[SP_N - k] = -li + rr; }
}
/* inverse FFT and overlap-add into ola[2][SP_N] with the synthesis window */
static void sp_inverse_add(float *re, float *im, float ola[2][SP_N], float scale)
{
    for (int i = 0; i < SP_N; i++) im[i] = -im[i];
    fft2(re, im);
    for (int i = 0; i < SP_N; i++) {
        ola[0][i] += re[i] * hann2[i] * scale;
        ola[1][i] += -im[i] * hann2[i] * scale;
    }
}
static void sp_shift_out(float ola[2][SP_N], float ready[2][SP_HOP])
{
    for (int c = 0; c < 2; c++) {
        memcpy(ready[c], ola[c], sizeof(float) * SP_HOP);
        memmove(ola[c], ola[c] + SP_HOP, sizeof(float) * (SP_N - SP_HOP));
        memset(ola[c] + SP_N - SP_HOP, 0, sizeof(float) * SP_HOP);
    }
}
static inline float sp_tilt(int k, float sr, float tone_hz)
{
    float f = (float)k * sr / SP_N / tone_hz;
    return 1.f / sqrtf(1.f + f * f * f * f);
}

/* ======================= STRETCH ======================= */
/* Plays what you've been playing back many times slower without changing its
 * pitch, smoothed into a vast, slowly turning smear (the paulstretch way:
 * each slice keeps its tones but gets fresh random phases). */

#define ST_SIZE (1 << 20)   /* about 22 seconds remembered */

typedef struct {
    float sr;
    float *bl, *br;
    long long written, valid_from;   /* samples before valid_from read as silence */
    double rp;                 /* read position, in samples written */
    float fade;
    int fading, hold;
    float ola[2][SP_N], ready[2][SP_HOP];
    float re[SP_N], im[SP_N];
    float lr[SP_BINS], rr[SP_BINS];
    int cnt;
    Rng rng;
} Stretch;

static void *st_create(float sr)
{
    fft2_init();
    Stretch *s = calloc(1, sizeof(Stretch));
    if (!s) return NULL;
    s->bl = calloc(ST_SIZE, sizeof(float));
    s->br = calloc(ST_SIZE, sizeof(float));
    if (!s->bl || !s->br) { free(s->bl); free(s->br); free(s); return NULL; }
    s->sr = sr;
    rng_seed(&s->rng, 0x57E7);
    s->fade = 1.f;
    return s;
}
static void st_bypass(void *st) { Stretch *s = st; s->fading = 1; s->hold = (int)(0.1f * s->sr); }   /* drift away over a few seconds */
static void st_destroy(void *st) { Stretch *s = st; free(s->bl); free(s->br); free(s); }
static void st_reset(void *st)
{
    Stretch *s = st;
    memset(s->ola, 0, sizeof(s->ola)); memset(s->ready, 0, sizeof(s->ready));
    s->valid_from = s->written;   /* forget the old sound without wiping 8 MB on the audio thread */
    s->rp = (double)s->written;
    s->cnt = 0;
    s->fade = 1.f; s->fading = 0;
}

static void st_frame(Stretch *s, float stretch, float tone)
{
    long long lag = s->written - (long long)s->rp;
    if (lag < SP_N) s->rp = (double)(s->written - SP_N);
    if (lag > ST_SIZE - SP_N - 2 * SP_HOP) s->rp = (double)(s->written - SP_N);   /* ran out of memory: catch up */
    long long start = (long long)s->rp;
    for (int i = 0; i < SP_N; i++) {
        int j = (int)((start + i) & (ST_SIZE - 1));
        int ok = start + i >= s->valid_from;
        s->re[i] = ok ? s->bl[j] * hann2[i] : 0.f;
        s->im[i] = ok ? s->br[j] * hann2[i] : 0.f;
    }
    fft2(s->re, s->im);
    float *lr = s->lr, *rr = s->rr;
    for (int k = 0; k < SP_BINS; k++) {
        float a, b, c, d;
        sp_split(s->re, s->im, k, &a, &b, &c, &d);
        lr[k] = sqrtf(a * a + b * b);
        rr[k] = sqrtf(c * c + d * d);
    }
    for (int k = 0; k < SP_BINS; k++) {
        float t = sp_tilt(k, s->sr, tone), pl = TAU * rng_f(&s->rng), pr = TAU * rng_f(&s->rng);
        sp_join(s->re, s->im, k, lr[k] * t * cosf(pl), lr[k] * t * sinf(pl), rr[k] * t * cosf(pr), rr[k] * t * sinf(pr));
    }
    sp_inverse_add(s->re, s->im, s->ola, 0.65f / SP_N);
    sp_shift_out(s->ola, s->ready);
    s->rp += SP_HOP / stretch;
}

static void st_process(void *st, float *l, float *r, int n, const float *v)
{
    Stretch *s = st;
    /* v: stretch, tone hz, mix */
    float dry, wet, fstep = 1.f / (4.f * s->sr);
    mix_gains(v[2], &dry, &wet);
    for (int i = 0; i < n; i++) {
        if (s->hold > 0) s->hold--;
        else if (fabsf(l[i]) > 1e-4f || fabsf(r[i]) > 1e-4f) s->fading = 0;   /* switched back on */
        s->fade = clampf(s->fade + (s->fading ? -fstep : fstep), 0.f, 1.f);
        int j = (int)(s->written & (ST_SIZE - 1));
        s->bl[j] = l[i];
        s->br[j] = r[i];
        s->written++;
        float ol = s->ready[0][s->cnt], orr = s->ready[1][s->cnt];
        if (++s->cnt == SP_HOP) { s->cnt = 0; st_frame(s, v[0], v[1]); }
        l[i] = l[i] * dry + ol * wet * s->fade;
        r[i] = r[i] * dry + orr * wet * s->fade;
    }
}

const FxDef FX_STRETCH = {
    .key = "stretch", .name = "STRETCH", .about = "Slows your playing into a vast smear",
    .category = CAT_STRANGE, .nparams = 3,
    .p = {
        { "STRETCH", 2.f, 50.f, 8.f, CURVE_EXP, UNIT_TIMES },
        { "TONE",    1000.f, 16000.f, 7000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",     0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 0.6f,
    .create = st_create, .destroy = st_destroy, .process = st_process, .reset = st_reset, .bypass = st_bypass,
};

/* ======================= PRISM ======================= */
/* Takes the sound apart into its frequencies and moves them: SHIFT moves them
 * all up or down, WARP spreads them apart so harmonies turn into bells. */

typedef struct {
    float sr;
    float in[2][SP_N];
    float ola[2][SP_N], ready[2][SP_HOP];
    float re[SP_N], im[SP_N];
    float prev[2][SP_BINS], sph[2][SP_BINS], smag[2][SP_BINS];
    float omag[SP_BINS], ofreq[SP_BINS];
    float y[2][SP_BINS][2], bin[2][SP_BINS][2];
    int cnt;
} Prism;

static void *pr_create(float sr)
{
    fft2_init();
    Prism *p = calloc(1, sizeof(Prism));
    if (!p) return NULL;
    p->sr = sr;
    return p;
}
static void pr_destroy(void *st) { free(st); }
static void pr_reset(void *st)
{
    Prism *p = st;
    memset(p->in, 0, sizeof(p->in)); memset(p->ola, 0, sizeof(p->ola)); memset(p->ready, 0, sizeof(p->ready));
    memset(p->prev, 0, sizeof(p->prev)); memset(p->smag, 0, sizeof(p->smag));
    p->cnt = 0;
}

static void pr_frame(Prism *p, float semis, float warp, float keep, float tone)
{
    for (int i = 0; i < SP_N; i++) { p->re[i] = p->in[0][i] * hann2[i]; p->im[i] = p->in[1][i] * hann2[i]; }
    fft2(p->re, p->im);
    float ratio = exp2f(semis / 12.f), adv = TAU * SP_HOP / SP_N;
    float ref = 1000.f * SP_N / p->sr;   /* WARP pivots around 1 kHz */
    float (*y)[SP_BINS][2] = p->y;
    float (*bin)[SP_BINS][2] = p->bin;
    for (int k = 1; k < SP_BINS - 1; k++) sp_split(p->re, p->im, k, &bin[0][k][0], &bin[0][k][1], &bin[1][k][0], &bin[1][k][1]);
    for (int c = 0; c < 2; c++) {
        memset(p->omag, 0, sizeof(p->omag));
        memset(p->ofreq, 0, sizeof(p->ofreq));
        for (int k = 1; k < SP_BINS - 1; k++) {
            float re = bin[c][k][0], im = bin[c][k][1];
            float mag = sqrtf(re * re + im * im), ph = atan2f(im, re);
            float dp = ph - p->prev[c][k] - adv * (float)k;
            p->prev[c][k] = ph;
            dp -= TAU * floorf(dp / TAU + 0.5f);
            float tf = (float)k + dp / adv;                         /* the bin's true frequency */
            float nf = tf * ratio * (warp != 0.f ? powf(fmaxf(tf, 0.5f) / ref, warp) : 1.f);
            int t = (int)(nf + 0.5f);
            if (t < 1 || t >= SP_BINS - 1) continue;
            if (mag > p->omag[t]) p->ofreq[t] = nf;
            p->omag[t] += mag;
        }
        for (int k = 0; k < SP_BINS; k++) {
            p->smag[c][k] += (p->omag[k] - p->smag[c][k]) * (1.f - keep);
            float f = p->ofreq[k] > 0 ? p->ofreq[k] : (float)k;
            p->sph[c][k] += adv * f;
            if (p->sph[c][k] > 1000.f) p->sph[c][k] = fmodf(p->sph[c][k], TAU);
            float m = p->smag[c][k] * sp_tilt(k, p->sr, tone);
            y[c][k][0] = m * cosf(p->sph[c][k]);
            y[c][k][1] = m * sinf(p->sph[c][k]);
        }
    }
    for (int k = 0; k < SP_BINS; k++) sp_join(p->re, p->im, k, y[0][k][0], y[0][k][1], y[1][k][0], y[1][k][1]);
    sp_inverse_add(p->re, p->im, p->ola, 0.85f / (SP_N * 1.5f));
    sp_shift_out(p->ola, p->ready);
    for (int c = 0; c < 2; c++) memmove(p->in[c], p->in[c] + SP_HOP, sizeof(float) * (SP_N - SP_HOP));
}

static void pr_process(void *st, float *l, float *r, int n, const float *v)
{
    Prism *p = st;
    /* v: shift semitones, warp, blur s, tone hz, mix */
    float keep = expf(-(float)SP_HOP / (v[2] * p->sr));
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        p->in[0][SP_N - SP_HOP + p->cnt] = l[i];
        p->in[1][SP_N - SP_HOP + p->cnt] = r[i];
        float ol = p->ready[0][p->cnt], orr = p->ready[1][p->cnt];
        if (++p->cnt == SP_HOP) { p->cnt = 0; pr_frame(p, roundf(v[0]), v[1] * 0.5f, keep, v[3]);   /* whole semitones */ }
        l[i] = l[i] * dry + ol * wet;
        r[i] = r[i] * dry + orr * wet;
    }
}

const FxDef FX_PRISM = {
    .key = "prism", .name = "PRISM", .about = "Moves and spreads the sound's frequencies",
    .category = CAT_STRANGE, .nparams = 5,
    .p = {
        { "SHIFT", -24.f, 24.f, 7.f, CURVE_LIN, UNIT_SEMI },
        { "WARP",  -1.f, 1.f, 0.3f, CURVE_LIN, UNIT_PCT },
        { "BLUR",  0.02f, 8.f, 0.15f, CURVE_EXP, UNIT_SEC },
        { "TONE",  1000.f, 16000.f, 8000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",   0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 1.2f,
    .create = pr_create, .destroy = pr_destroy, .process = pr_process, .reset = pr_reset,
};
