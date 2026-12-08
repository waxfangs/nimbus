/* Nimbus - filters: DRIFT (a resonant filter whose cutoff wanders on its own) */
#include <stdlib.h>
#include "fx.h"
#include "dsp.h"

static const char *const DRIFT_TYPES[] = { "LOW PASS", "BAND PASS", "HIGH PASS" };

typedef struct {
    float sr;
    Svf fl, fr;
    float ph;
    Wander wn;
    float wn_s;
    int count;
} Drift;

static void *drift_create(float sr)
{
    Drift *d = calloc(1, sizeof(Drift));
    if (!d) return NULL;
    d->sr = sr;
    wander_init(&d->wn, 0xD21F7);
    svf_set(&d->fl, 1000.f, 0.f, sr);
    svf_set(&d->fr, 1000.f, 0.f, sr);
    return d;
}
static void drift_destroy(void *st) { free(st); }
static void drift_reset(void *st)
{
    Drift *d = st;
    d->fl.ic1 = d->fl.ic2 = d->fr.ic1 = d->fr.ic2 = 0;
}

static void drift_process(void *st, float *l, float *r, int n, const float *v)
{
    Drift *d = st;
    /* v: type, cutoff, resonance, drift, speed */
    int type = (int)v[0];
    float cutoff = v[1], res = v[2], amount = v[3] * 2.5f, inc = v[4] / d->sr;
    for (int i = 0; i < n; i++) {
        d->ph += inc;
        if (d->ph >= 1.f) d->ph -= 1.f;
        if ((d->count++ & 7) == 0) {   /* move the filter every 8 samples */
            float wn = wander_step(&d->wn, inc * 8.f * 1.7f);
            float wl = 0.6f * sinf(TAU * d->ph) + 0.4f * wn;
            float wr = 0.6f * sinf(TAU * (d->ph + 0.08f)) + 0.4f * wn;
            svf_set(&d->fl, cutoff * exp2f(amount * wl), res, d->sr);
            svf_set(&d->fr, cutoff * exp2f(amount * wr), res, d->sr);
        }
        float bl, hl, br, hr;
        float ll = svf_tick(&d->fl, l[i], &bl, &hl);
        float lr = svf_tick(&d->fr, r[i], &br, &hr);
        float ol, orr;
        if (type == 0)      { ol = ll; orr = lr; }
        else if (type == 1) { ol = bl * d->fl.k; orr = br * d->fr.k; }
        else                { ol = hl; orr = hr; }
        /* resonance can get loud: tame it gently */
        l[i] = soft_clip(ol * 0.8f) * 1.25f;
        r[i] = soft_clip(orr * 0.8f) * 1.25f;
    }
}

const FxDef FX_DRIFT = {
    .key = "drift", .name = "DRIFT", .about = "Resonant filter that wanders by itself",
    .category = CAT_FILTER, .nparams = 5,
    .p = {
        { "TYPE",   0.f, 2.f, 0.f, CURVE_LIN, UNIT_LABEL, DRIFT_TYPES, 3 },
        { "CUTOFF", 40.f, 16000.f, 1200.f, CURVE_EXP, UNIT_HZ },
        { "RESO",   0.f, 1.f, 0.35f, CURVE_LIN, UNIT_PCT },
        { "DRIFT",  0.f, 1.f, 0.4f, CURVE_LIN, UNIT_PCT },
        { "SPEED",  0.01f, 2.f, 0.08f, CURVE_EXP, UNIT_HZ },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.15f,
    .create = drift_create, .destroy = drift_destroy, .process = drift_process, .reset = drift_reset,
};

/* ======================= VOWEL ======================= */
/* Three formant filters, like a throat: the synth sings A, E, I, O, U,
 * and can drift slowly between them. */

static const char *const VOWELS[] = { "A", "E", "I", "O", "U" };
static const float FORMANTS[5][3] = {
    { 800.f, 1150.f, 2900.f },
    { 400.f, 1700.f, 2600.f },
    { 280.f, 2200.f, 2950.f },
    { 450.f, 800.f, 2830.f },
    { 325.f, 700.f, 2530.f },
};
static const float FORMANT_GAIN[3] = { 1.f, 0.6f, 0.32f };

typedef struct {
    float sr;
    Svf f[2][3];
    Wander wn;
    float pos_s;
    int count;
} Vowel;

static void *vowel_create(float sr)
{
    Vowel *v = calloc(1, sizeof(Vowel));
    if (!v) return NULL;
    v->sr = sr;
    v->pos_s = -1;
    wander_init(&v->wn, 0xA0E1);
    for (int c = 0; c < 2; c++) for (int k = 0; k < 3; k++) svf_set(&v->f[c][k], FORMANTS[0][k], 0.8f, sr);
    return v;
}
static void vowel_destroy(void *st) { free(st); }
static void vowel_reset(void *st)
{
    Vowel *v = st;
    for (int c = 0; c < 2; c++) for (int k = 0; k < 3; k++) v->f[c][k].ic1 = v->f[c][k].ic2 = 0;
}

static void vowel_process(void *st, float *l, float *r, int n, const float *p)
{
    Vowel *v = st;
    /* p: vowel, drift, speed, reso, mix */
    float base = p[0], drift = p[1] * 2.f, inc = p[2] / v->sr, res = 0.55f + 0.42f * p[3];
    if (v->pos_s < 0) v->pos_s = base;
    float glide = onepole_coef(6.f, v->sr) * 16.f;
    float makeup = 1.6f + 2.4f * p[3];   /* narrower formants pass less: make it up */
    float dry, wet;
    mix_gains(p[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        if ((v->count++ & 15) == 0) {
            float target = clampf(base + drift * wander_step(&v->wn, inc * 16.f), 0.f, 4.f);
            v->pos_s += (target - v->pos_s) * clampf(glide, 0.f, 1.f);
            int a = (int)v->pos_s;
            if (a > 3) a = 3;
            float t = v->pos_s - (float)a;
            for (int k = 0; k < 3; k++) {
                float hz = FORMANTS[a][k] + (FORMANTS[a + 1][k] - FORMANTS[a][k]) * t;
                svf_set(&v->f[0][k], hz, res, v->sr);
                svf_set(&v->f[1][k], hz * 1.015f, res, v->sr);   /* a hair apart for width */
            }
        }
        float *io[2] = { &l[i], &r[i] };
        for (int c = 0; c < 2; c++) {
            float x = *io[c], y = 0;
            for (int k = 0; k < 3; k++) {
                float bp;
                svf_tick(&v->f[c][k], x, &bp, NULL);
                y += bp * v->f[c][k].k * FORMANT_GAIN[k];
            }
            *io[c] = x * dry + soft_clip(y * makeup) * wet;
        }
    }
}

const FxDef FX_VOWEL = {
    .key = "vowel", .name = "VOWEL", .about = "Makes the synth sing: A, E, I, O, U",
    .category = CAT_FILTER, .nparams = 5,
    .p = {
        { "VOWEL", 0.f, 4.f, 0.f, CURVE_LIN, UNIT_LABEL, VOWELS, 5 },
        { "DRIFT", 0.f, 1.f, 0.4f, CURVE_LIN, UNIT_PCT },
        { "SPEED", 0.02f, 2.f, 0.1f, CURVE_EXP, UNIT_HZ },
        { "RESO",  0.f, 1.f, 0.6f, CURVE_LIN, UNIT_PCT },
        { "MIX",   0.f, 1.f, 0.7f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.15f,
    .create = vowel_create, .destroy = vowel_destroy, .process = vowel_process, .reset = vowel_reset,
};

/* ======================= ENVELOPE ======================= */
/* A filter that opens with how loud you play: an auto-wah, or a slow bloom of
 * brightness on each swell. */

static const char *const ENV_TYPES[] = { "LOW PASS", "BAND PASS" };

typedef struct {
    float sr;
    Svf fl, fr;
    float env;
    int count;
} EnvFilter;

static void *envf_create(float sr)
{
    EnvFilter *e = calloc(1, sizeof(EnvFilter));
    if (!e) return NULL;
    e->sr = sr;
    svf_set(&e->fl, 300.f, 0.4f, sr);
    svf_set(&e->fr, 300.f, 0.4f, sr);
    return e;
}
static void envf_destroy(void *st) { free(st); }
static void envf_reset(void *st) { EnvFilter *e = st; e->fl.ic1 = e->fl.ic2 = e->fr.ic1 = e->fr.ic2 = 0; e->env = 0; }

static void envf_process(void *st, float *l, float *r, int n, const float *v)
{
    EnvFilter *e = st;
    /* v: type, sense, range, response s, reso */
    int bp = (int)v[0] == 1;
    float sense = 2.f + v[1] * 30.f, octaves = 1.f + v[2] * 6.f;
    float att = onepole_coef(60.f, e->sr), rel = 1.f - expf(-1.f / (v[3] * e->sr));
    for (int i = 0; i < n; i++) {
        float x = fmaxf(fabsf(l[i]), fabsf(r[i]));
        e->env += (x - e->env) * (x > e->env ? att : rel);
        if ((e->count++ & 7) == 0) {
            float o = clampf(e->env * sense, 0.f, 1.f);
            float fc = 120.f * exp2f(octaves * o);
            svf_set(&e->fl, fc, v[4], e->sr);
            svf_set(&e->fr, fc * 1.01f, v[4], e->sr);
        }
        float bl, br;
        float ll = svf_tick(&e->fl, l[i], &bl, NULL);
        float lr = svf_tick(&e->fr, r[i], &br, NULL);
        l[i] = soft_clip((bp ? bl * e->fl.k * 1.5f : ll) * 0.8f) * 1.25f;
        r[i] = soft_clip((bp ? br * e->fr.k * 1.5f : lr) * 0.8f) * 1.25f;
    }
}

const FxDef FX_ENVELOPE = {
    .key = "envelope", .name = "ENVELOPE", .about = "A filter that opens the harder you play",
    .category = CAT_FILTER, .nparams = 5,
    .p = {
        { "TYPE",     0.f, 1.f, 0.f, CURVE_LIN, UNIT_LABEL, ENV_TYPES, 2 },
        { "SENSE",    0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
        { "RANGE",    0.f, 1.f, 0.6f, CURVE_LIN, UNIT_PCT },
        { "RESPONSE", 0.02f, 2.f, 0.25f, CURVE_EXP, UNIT_SEC },
        { "RESO",     0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.12f,
    .create = envf_create, .destroy = envf_destroy, .process = envf_process, .reset = envf_reset,
};
