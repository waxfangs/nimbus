/* Tacklebox - filters: DRIFT, VOWEL, ENVELOPE, TILT EQ, CUT, CHOIR, VACTROL, COMB, S&H FILTER */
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

/* ======================= TILT EQ ======================= */
/* One control from darker to brighter: lows go up as highs go down. */

typedef struct { float sr, lp_l, lp_r; } Tilt;

static void *tilt_create(float sr) { Tilt *t = calloc(1, sizeof(Tilt)); if (t) t->sr = sr; return t; }
static void tilt_destroy(void *st) { free(st); }
static void tilt_reset(void *st) { Tilt *t = st; t->lp_l = t->lp_r = 0; }

static void tilt_process(void *st, float *l, float *r, int n, const float *v)
{
    Tilt *t = st;
    /* v: tilt db (+ = brighter), pivot hz, level db */
    float a = onepole_coef(v[1], t->sr);
    float lvl = db_to_gain(v[2]);
    float gl = db_to_gain(-v[0] * 0.5f) * lvl, gh = db_to_gain(v[0] * 0.5f) * lvl;
    for (int i = 0; i < n; i++) {
        t->lp_l += a * (l[i] - t->lp_l);
        t->lp_r += a * (r[i] - t->lp_r);
        l[i] = t->lp_l * gl + (l[i] - t->lp_l) * gh;
        r[i] = t->lp_r * gl + (r[i] - t->lp_r) * gh;
    }
}

const FxDef FX_TILT = {
    .key = "tilt", .name = "TILT EQ", .about = "One control from darker to brighter",
    .category = CAT_FILTER, .nparams = 3,
    .p = {
        { "TILT",  -12.f, 12.f, 0.f, CURVE_LIN, UNIT_DB },
        { "PIVOT", 200.f, 3000.f, 800.f, CURVE_EXP, UNIT_HZ },
        { "LEVEL", -12.f, 6.f, 0.f, CURVE_LIN, UNIT_DB },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.02f,
    .create = tilt_create, .destroy = tilt_destroy, .process = tilt_process, .reset = tilt_reset,
};

/* ======================= CUT ======================= */
/* Low cut and high cut, to clear out mud or tame fizz. */

static const char *const CUT_SLOPES[] = { "GENTLE", "STEEP" };

typedef struct { float sr; Svf hp[2][2], lp[2][2]; float last_lo, last_hi; } Cut;

static void *cut_create(float sr)
{
    Cut *c = calloc(1, sizeof(Cut));
    if (!c) return NULL;
    c->sr = sr;
    c->last_lo = c->last_hi = -1;
    return c;
}
static void cut_destroy(void *st) { free(st); }
static void cut_reset(void *st)
{
    Cut *c = st;
    for (int a = 0; a < 2; a++) for (int b = 0; b < 2; b++) { c->hp[a][b].ic1 = c->hp[a][b].ic2 = c->lp[a][b].ic1 = c->lp[a][b].ic2 = 0; }
}

static void cut_process(void *st, float *l, float *r, int n, const float *v)
{
    Cut *c = st;
    /* v: low cut hz, high cut hz, slope */
    if (v[0] != c->last_lo || v[1] != c->last_hi) {
        for (int a = 0; a < 2; a++) for (int b = 0; b < 2; b++) {
            svf_set(&c->hp[a][b], v[0], 0.3f, c->sr);
            svf_set(&c->lp[a][b], v[1], 0.3f, c->sr);
        }
        c->last_lo = v[0]; c->last_hi = v[1];
    }
    int stages = (int)v[2] == 1 ? 2 : 1;
    int do_lo = v[0] > 21.f, do_hi = v[1] < 19900.f;
    for (int i = 0; i < n; i++) {
        float *io[2] = { &l[i], &r[i] };
        for (int ch = 0; ch < 2; ch++) {
            float x = *io[ch];
            for (int s = 0; s < stages; s++) {
                float hp;
                if (do_lo) { svf_tick(&c->hp[ch][s], x, NULL, &hp); x = hp; }
                if (do_hi) x = svf_tick(&c->lp[ch][s], x, NULL, NULL);
            }
            *io[ch] = x;
        }
    }
}

const FxDef FX_CUT = {
    .key = "cut", .name = "CUT", .about = "Low and high cut: clear mud, tame fizz",
    .category = CAT_FILTER, .nparams = 3,
    .p = {
        { "LOW CUT",  20.f, 1000.f, 20.f, CURVE_EXP, UNIT_HZ },
        { "HIGH CUT", 1000.f, 20000.f, 20000.f, CURVE_EXP, UNIT_HZ },
        { "SLOPE",    0.f, 1.f, 0.f, CURVE_LIN, UNIT_LABEL, CUT_SLOPES, 2 },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.05f,
    .create = cut_create, .destroy = cut_destroy, .process = cut_process, .reset = cut_reset,
};

/* ======================= CHOIR ======================= */
/* Four slightly detuned, wavering voices sung through a throat of formants,
 * with breath that follows how loud you play: ghostly voices. */

static const char *const CHOIR_VOWELS[] = { "AH", "OH", "OO", "EE" };
static const int CHOIR_FORMANT[] = { 0, 3, 4, 1 };   /* rows of FORMANTS */

typedef struct {
    float sr;
    Delay d;
    Wander drift[4];
    float vph[4];
    Svf f[2][4];
    Wander move;
    Rng rng;
    float env, pos_s;
    int count;
} Choir;

static void *choir_create(float sr)
{
    Choir *c = calloc(1, sizeof(Choir));
    if (!c) return NULL;
    if (!delay_init(&c->d, (int)(0.05f * sr))) { free(c); return NULL; }
    c->sr = sr;
    for (int i = 0; i < 4; i++) { wander_init(&c->drift[i], 0xC40 + i); c->vph[i] = 0.25f * i; }
    wander_init(&c->move, 0xC4F);
    rng_seed(&c->rng, 0xB4EA7);
    c->pos_s = -1;
    return c;
}
static void choir_destroy(void *st) { Choir *c = st; delay_free(&c->d); free(c); }
static void choir_reset(void *st)
{
    Choir *c = st;
    delay_clear(&c->d);
    for (int a = 0; a < 2; a++) for (int k = 0; k < 4; k++) c->f[a][k].ic1 = c->f[a][k].ic2 = 0;
    c->env = 0;
}

static void choir_process(void *st, float *l, float *r, int n, const float *v)
{
    Choir *c = st;
    /* v: vowel, voices, breath, move, mix */
    float sr = c->sr;
    float spread = v[1] * 0.004f * sr, vib = 0.00025f * sr, breath = v[2] * 0.6f;
    float base = (float)(int)v[0];
    float env_a = onepole_coef(20.f, sr);
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    if (c->pos_s < 0) c->pos_s = base;
    for (int i = 0; i < n; i++) {
        float x = (l[i] + r[i]) * 0.5f;
        delay_write(&c->d, x);
        c->env += (fabsf(x) - c->env) * env_a;
        if ((c->count++ & 15) == 0) {   /* the vowel drifts a little, like breathing singers */
            float target = clampf(base + v[3] * 1.2f * wander_step(&c->move, 16.f * 0.07f / sr), 0.f, 3.f);
            c->pos_s += (target - c->pos_s) * 0.02f;
            int a = (int)c->pos_s;
            if (a > 2) a = 2;
            float t = c->pos_s - (float)a;
            for (int k = 0; k < 3; k++) {
                float hz = FORMANTS[CHOIR_FORMANT[a]][k] + (FORMANTS[CHOIR_FORMANT[a + 1]][k] - FORMANTS[CHOIR_FORMANT[a]][k]) * t;
                svf_set(&c->f[0][k], hz, 0.82f, sr);
                svf_set(&c->f[1][k], hz * 1.02f, 0.82f, sr);
            }
            svf_set(&c->f[0][3], 2800.f, 0.7f, sr);   /* the "singer's formant" */
            svf_set(&c->f[1][3], 2850.f, 0.7f, sr);
        }
        float vl = 0, vr = 0;
        for (int k = 0; k < 4; k++) {
            c->vph[k] += (4.6f + 0.35f * k) / sr;
            if (c->vph[k] >= 1.f) c->vph[k] -= 1.f;
            float d = 0.012f * sr + spread * (0.5f + 0.5f * wander_step(&c->drift[k], 0.15f / sr))
                    + sinf(TAU * c->vph[k]) * vib;
            float y = delay_read(&c->d, d);
            if (k & 1) vr += y; else vl += y;
        }
        float br = rng_bi(&c->rng) * c->env * breath * 4.f;
        float src[2] = { vl * 0.5f + br, vr * 0.5f + br };
        float out[2];
        for (int ch = 0; ch < 2; ch++) {
            float y = 0, bp;
            for (int k = 0; k < 4; k++) {
                svf_tick(&c->f[ch][k], src[ch], &bp, NULL);
                y += bp * c->f[ch][k].k * (k == 0 ? 1.f : k == 1 ? 0.7f : k == 2 ? 0.35f : 0.3f);
            }
            out[ch] = soft_clip(y * 2.2f);
        }
        l[i] = l[i] * dry + out[0] * wet;
        r[i] = r[i] * dry + out[1] * wet;
    }
}

const FxDef FX_CHOIR = {
    .key = "choir", .name = "CHOIR", .about = "Turns the synth into ghostly voices",
    .category = CAT_STRANGE, .nparams = 5,
    .p = {
        { "VOWEL",  0.f, 3.f, 0.f, CURVE_LIN, UNIT_LABEL, CHOIR_VOWELS, 4 },
        { "VOICES", 0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
        { "BREATH", 0.f, 1.f, 0.3f, CURVE_LIN, UNIT_PCT },
        { "MOVE",   0.f, 1.f, 0.3f, CURVE_LIN, UNIT_PCT },
        { "MIX",    0.f, 1.f, 0.6f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.25f,
    .create = choir_create, .destroy = choir_destroy, .process = choir_process, .reset = choir_reset,
};

/* ======================= VACTROL ======================= */
/* A low-pass gate, the west-coast way: each note opens a filter and a volume
 * together, and both close slowly like a glowing lamp fading, so every note
 * blooms bright then mellows into a soft pluck. */

typedef struct { float sr, env, vg; Svf fl, fr; int cnt; } Vactrol;

static void *vac_create(float sr)
{
    Vactrol *s = calloc(1, sizeof(Vactrol));
    if (!s) return NULL;
    s->sr = sr;
    return s;
}
static void vac_destroy(void *st) { free(st); }
static void vac_reset(void *st) { Vactrol *s = st; float sr = s->sr; memset(s, 0, sizeof(*s)); s->sr = sr; }

static void vac_process(void *st, float *l, float *r, int n, const float *v)
{
    Vactrol *s = st;
    /* v: sense, decay s, floor hz, res, vca */
    float ea = onepole_coef(300.f, s->sr), er = onepole_coef(25.f, s->sr);
    float up = onepole_coef(60.f, s->sr), down = 1.f - expf(-3.f / (v[1] * s->sr));
    float gain = 3.f + 40.f * v[0] * v[0], fl = v[2], span = 16000.f / v[2];
    float res = v[3] * 0.8f, vca = v[4];
    for (int i = 0; i < n; i++) {
        float x = fmaxf(fabsf(l[i]), fabsf(r[i]));
        s->env += (x - s->env) * (x > s->env ? ea : er);
        float want = clampf(s->env * gain, 0.f, 1.f);
        s->vg += (want - s->vg) * (want > s->vg ? up : down);
        if ((s->cnt++ & 15) == 0) {
            float fc = fl * powf(span, s->vg);
            svf_set(&s->fl, fc, res, s->sr);
            svf_set(&s->fr, fc, res, s->sr);
        }
        float g = 1.f - vca * (1.f - sqrtf(s->vg));
        l[i] = svf_tick(&s->fl, l[i], NULL, NULL) * g;
        r[i] = svf_tick(&s->fr, r[i], NULL, NULL) * g;
    }
}

const FxDef FX_VACTROL = {
    .key = "vactrol", .name = "VACTROL", .about = "A low-pass gate: notes bloom, then mellow",
    .category = CAT_FILTER, .nparams = 5,
    .p = {
        { "SENSE", 0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
        { "DECAY", 0.05f, 4.f, 0.8f, CURVE_EXP, UNIT_SEC },
        { "FLOOR", 60.f, 2000.f, 250.f, CURVE_EXP, UNIT_HZ },
        { "RES",   0.f, 1.f, 0.25f, CURVE_LIN, UNIT_PCT },
        { "VCA",   0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.05f,
    .create = vac_create, .destroy = vac_destroy, .process = vac_process, .reset = vac_reset,
};

/* ======================= COMB ======================= */
/* A tuned comb filter: the sound rings at a pitch you choose, like playing
 * through a guitar string or a metal tube. */

typedef struct { float sr; Delay dl, dr; float lpl, lpr, f_s; } Comb;

static void *comb_create(float sr)
{
    Comb *c = calloc(1, sizeof(Comb));
    if (!c) return NULL;
    if (!delay_init(&c->dl, (int)(sr / 30.f)) || !delay_init(&c->dr, (int)(sr / 30.f))) {
        delay_free(&c->dl); delay_free(&c->dr); free(c); return NULL;
    }
    c->sr = sr;
    return c;
}
static void comb_destroy(void *st) { Comb *c = st; delay_free(&c->dl); delay_free(&c->dr); free(c); }
static void comb_reset(void *st) { Comb *c = st; delay_clear(&c->dl); delay_clear(&c->dr); c->lpl = c->lpr = 0; }

static void comb_process(void *st, float *l, float *r, int n, const float *v)
{
    Comb *c = st;
    /* v: note hz, feedback, damp hz, spread, mix */
    if (c->f_s <= 0) c->f_s = v[0];
    float fb = v[1], a = onepole_coef(v[2], c->sr);
    float det = powf(2.f, v[3] * 0.5f / 12.f);   /* right side up to half a semitone */
    float norm = sqrtf(1.f - fb * fb) * 0.45f + 0.03f;
    float maxd = (float)delay_size(&c->dl) - 4.f;
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        c->f_s += (v[0] - c->f_s) * 0.002f;
        float dl = clampf(c->sr / c->f_s, 2.f, maxd), dr = clampf(c->sr / (c->f_s * det), 2.f, maxd);
        float yl = delay_read(&c->dl, dl), yr = delay_read(&c->dr, dr);
        c->lpl += a * (yl - c->lpl);
        c->lpr += a * (yr - c->lpr);
        float wl = l[i] + fb * c->lpl, wr = r[i] + fb * c->lpr;
        delay_write(&c->dl, soft_clip(wl * 0.5f) * 2.f);
        delay_write(&c->dr, soft_clip(wr * 0.5f) * 2.f);
        l[i] = l[i] * dry + wl * norm * wet;
        r[i] = r[i] * dry + wr * norm * wet;
    }
}

const FxDef FX_COMB = {
    .key = "comb", .name = "COMB", .about = "Rings at a pitch, like a string or metal tube",
    .category = CAT_FILTER, .nparams = 5,
    .p = {
        { "NOTE",     40.f, 1200.f, 110.f, CURVE_EXP, UNIT_HZ },
        { "FEEDBACK", 0.f, 0.97f, 0.8f, CURVE_LIN, UNIT_PCT },
        { "DAMP",     800.f, 12000.f, 5000.f, CURVE_EXP, UNIT_HZ },
        { "SPREAD",   0.f, 1.f, 0.3f, CURVE_LIN, UNIT_PCT },
        { "MIX",      0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 0.05f,
    .create = comb_create, .destroy = comb_destroy, .process = comb_process, .reset = comb_reset,
};

/* ======================= S&H FILTER ======================= */
/* Sample and hold: every step the filter jumps (or glides) to a new random
 * spot, a stepping, chattering, very 70s-synth movement. */

typedef struct { float sr, ph, cur, target; Svf fl, fr; Rng rng; int cnt; } SnH;

static void *snh_create(float sr)
{
    SnH *s = calloc(1, sizeof(SnH));
    if (!s) return NULL;
    s->sr = sr;
    rng_seed(&s->rng, 0x5A4);
    return s;
}
static void snh_destroy(void *st) { free(st); }
static void snh_reset(void *st) { SnH *s = st; memset(&s->fl, 0, sizeof(Svf)); memset(&s->fr, 0, sizeof(Svf)); }

static void snh_process(void *st, float *l, float *r, int n, const float *v)
{
    SnH *s = st;
    /* v: step ms, center hz, range, res, glide, mix */
    float inc = 1000.f / (v[0] * s->sr);
    float oct = v[2] * 3.f, res = v[3] * 0.85f;
    float g = 1.f - expf(-1.f / (fmaxf(0.0005f, v[4] * v[0] * 0.001f * 0.5f) * s->sr));
    float comp = 1.f - 0.4f * res;
    float dry, wet;
    mix_gains(v[5], &dry, &wet);
    for (int i = 0; i < n; i++) {
        s->ph += inc;
        if (s->ph >= 1.f) { s->ph -= 1.f; s->target = rng_bi(&s->rng) * oct; }
        s->cur += (s->target - s->cur) * g;
        if ((s->cnt++ & 15) == 0) {
            float fc = v[1] * exp2f(s->cur);
            svf_set(&s->fl, fc, res, s->sr);
            svf_set(&s->fr, fc, res, s->sr);
        }
        float yl = svf_tick(&s->fl, l[i], NULL, NULL) * comp, yr = svf_tick(&s->fr, r[i], NULL, NULL) * comp;
        l[i] = l[i] * dry + yl * wet;
        r[i] = r[i] * dry + yr * wet;
    }
}

const FxDef FX_SNH = {
    .key = "sample_hold", .name = "S&H FILTER", .about = "Filter jumps to a random spot every step",
    .category = CAT_FILTER, .nparams = 6,
    .p = {
        { "STEP",   60.f, 4000.f, 500.f, CURVE_EXP, UNIT_MS },
        { "CENTER", 200.f, 5000.f, 1000.f, CURVE_EXP, UNIT_HZ },
        { "RANGE",  0.f, 1.f, 0.6f, CURVE_LIN, UNIT_PCT },
        { "RES",    0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
        { "GLIDE",  0.f, 1.f, 0.3f, CURVE_LIN, UNIT_PCT },
        { "MIX",    0.f, 1.f, 1.f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = 0, .load = 0.05f,
    .create = snh_create, .destroy = snh_destroy, .process = snh_process, .reset = snh_reset,
};
