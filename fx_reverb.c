/* Nimbus - reverbs: HALL and SHIMMER.
 * Both share one 8-line feedback delay network with input diffusion,
 * slowly modulated lines (so long tails never ring metallic) and damping. */
#include <stdlib.h>
#include "fx.h"
#include "dsp.h"

#define RV_N 8
#define RV_MAX_SCALE 1.6f
static const float RV_MS[RV_N] = { 50.3f, 56.9f, 63.7f, 70.1f, 77.3f, 84.7f, 91.1f, 98.9f };
static const float AP_MS[4]    = { 4.77f, 3.59f, 12.73f, 9.31f };
static const float MOD_HZ[RV_N] = { 0.11f, 0.17f, 0.23f, 0.31f, 0.13f, 0.19f, 0.29f, 0.37f };

typedef struct {
    float sr;
    Delay line[RV_N];
    float len[RV_N], len_s[RV_N];   /* target and smoothed lengths (samples) */
    float g[RV_N];                  /* per-pass gain for the decay time */
    float lp[RV_N];
    float mc[RV_N], ms[RV_N];       /* modulation phasors */
    float rc[RV_N], rs[RV_N];
    float mod_depth;
    float damp;
    float in_gain;
    Delay pre_l, pre_r;
    float pre;
    Allpass ap_l[4], ap_r[4];
} RvCore;

static int rv_init(RvCore *c, float sr)
{
    memset(c, 0, sizeof(*c));
    c->sr = sr;
    int ok = 1;
    for (int i = 0; i < RV_N; i++) {
        ok &= delay_init(&c->line[i], (int)(RV_MS[i] * RV_MAX_SCALE * sr / 1000.f) + 64);
        c->len[i] = c->len_s[i] = RV_MS[i] * 0.6f * sr / 1000.f;
        c->mc[i] = 1.f; c->ms[i] = 0.f;
        float w = TAU * MOD_HZ[i] / sr;
        c->rc[i] = cosf(w); c->rs[i] = sinf(w);
        /* start the phasors spread out */
        float ph = TAU * (float)i / RV_N;
        c->mc[i] = cosf(ph); c->ms[i] = sinf(ph);
    }
    for (int i = 0; i < 4; i++) {
        int n = (int)(AP_MS[i] * sr / 1000.f);
        ok &= delay_init(&c->ap_l[i].d, n + 4);
        ok &= delay_init(&c->ap_r[i].d, (int)(n * 1.07f) + 4);
        c->ap_l[i].len = n;
        c->ap_r[i].len = (int)(n * 1.07f);
    }
    ok &= delay_init(&c->pre_l, (int)(0.3f * sr));
    ok &= delay_init(&c->pre_r, (int)(0.3f * sr));
    return ok;
}

static void rv_free(RvCore *c)
{
    for (int i = 0; i < RV_N; i++) delay_free(&c->line[i]);
    for (int i = 0; i < 4; i++) { delay_free(&c->ap_l[i].d); delay_free(&c->ap_r[i].d); }
    delay_free(&c->pre_l);
    delay_free(&c->pre_r);
}

static void rv_clear(RvCore *c)
{
    for (int i = 0; i < RV_N; i++) { delay_clear(&c->line[i]); c->lp[i] = 0; }
    for (int i = 0; i < 4; i++) { delay_clear(&c->ap_l[i].d); delay_clear(&c->ap_r[i].d); }
    delay_clear(&c->pre_l);
    delay_clear(&c->pre_r);
}

/* Once per block: decay (s), size (0..1), tone (damping Hz), mod (0..1), predelay (ms). */
static void rv_setup(RvCore *c, float decay, float size, float tone_hz, float mod, float pre_ms)
{
    float scale = 0.3f + (RV_MAX_SCALE - 0.3f) * size * size;
    float gsum = 0;
    for (int i = 0; i < RV_N; i++) {
        c->len[i] = RV_MS[i] * scale * c->sr / 1000.f;
        c->g[i] = t60_gain(c->len[i], decay, c->sr);
        gsum += c->g[i];
        /* keep the phasors on the unit circle */
        float m = 1.f / sqrtf(c->mc[i] * c->mc[i] + c->ms[i] * c->ms[i]);
        c->mc[i] *= m; c->ms[i] *= m;
    }
    float gm = gsum / RV_N;
    /* long decays store far more energy: lower the input so the tail stays a similar loudness */
    c->in_gain = 0.9f * powf(1.f - gm * gm, 0.3f) + 0.05f;
    c->damp = onepole_coef(tone_hz, c->sr);
    c->mod_depth = mod * 0.0004f * c->sr;   /* up to ~20 samples at 48k */
    c->pre = clampf(pre_ms * c->sr / 1000.f, 1.f, (float)delay_size(&c->pre_l) - 4.f);
}

/* One sample. inject is added inside the loop (used by shimmer). */
static inline void rv_tick(RvCore *c, float in_l, float in_r, float inject, float *out_l, float *out_r)
{
    delay_write(&c->pre_l, in_l);
    delay_write(&c->pre_r, in_r);
    float a = delay_read(&c->pre_l, c->pre) * c->in_gain;
    float b = delay_read(&c->pre_r, c->pre) * c->in_gain;
    for (int i = 0; i < 4; i++) { a = allpass_tick(&c->ap_l[i], a, 0.62f); b = allpass_tick(&c->ap_r[i], b, 0.62f); }
    a += inject; b += inject;

    float y[RV_N];
    for (int i = 0; i < RV_N; i++) {
        c->len_s[i] += (c->len[i] - c->len_s[i]) * 0.0005f;
        float nc = c->mc[i] * c->rc[i] - c->ms[i] * c->rs[i];
        c->ms[i] = c->mc[i] * c->rs[i] + c->ms[i] * c->rc[i];
        c->mc[i] = nc;
        float v = delay_read(&c->line[i], c->len_s[i] + c->mod_depth * (1.f + c->ms[i]) + 2.f);
        c->lp[i] += c->damp * (v - c->lp[i]);
        y[i] = c->lp[i];
    }
    *out_l = (y[0] - y[2] + y[4] - y[6]) * 0.5f;
    *out_r = (y[1] - y[3] + y[5] - y[7]) * 0.5f;

    /* Hadamard mix, energy preserving */
    for (int h = 1; h < RV_N; h <<= 1)
        for (int i = 0; i < RV_N; i += h << 1)
            for (int j = i; j < i + h; j++) {
                float p = y[j], q = y[j + h];
                y[j] = p + q; y[j + h] = p - q;
            }
    for (int i = 0; i < RV_N; i++) {
        float x = y[i] * 0.35355339f * c->g[i] + ((i & 1) ? b : a);
        delay_write(&c->line[i], x);
    }
}

/* ======================= HALL ======================= */

typedef struct { RvCore c; } Hall;

static void *hall_create(float sr)
{
    Hall *h = calloc(1, sizeof(Hall));
    if (!h) return NULL;
    if (!rv_init(&h->c, sr)) { rv_free(&h->c); free(h); return NULL; }
    return h;
}
static void hall_destroy(void *st) { Hall *h = st; rv_free(&h->c); free(h); }
static void hall_reset(void *st) { rv_clear(&((Hall *)st)->c); }

static void hall_process(void *st, float *l, float *r, int n, const float *v)
{
    Hall *h = st;
    /* v: decay, size, predelay, tone, wander, mix */
    rv_setup(&h->c, v[0], v[1], v[3], v[4], v[2]);
    float dry, wet;
    mix_gains(v[5], &dry, &wet);
    for (int i = 0; i < n; i++) {
        float ol, orr;
        rv_tick(&h->c, l[i], r[i], 0.f, &ol, &orr);
        l[i] = l[i] * dry + ol * wet;
        r[i] = r[i] * dry + orr * wet;
    }
}

const FxDef FX_HALL = {
    .key = "hall", .name = "HALL", .about = "A deep, softly moving space",
    .category = CAT_REVERB, .nparams = 6,
    .p = {
        { "DECAY",    0.5f, 40.f, 7.f,   CURVE_EXP, UNIT_SEC },
        { "SIZE",     0.f,  1.f,  0.7f,  CURVE_LIN, UNIT_PCT },
        { "PREDELAY", 0.f,  250.f, 30.f, CURVE_LIN, UNIT_MS },
        { "TONE",     1200.f, 14000.f, 5000.f, CURVE_EXP, UNIT_HZ },
        { "WANDER",   0.f,  1.f,  0.4f,  CURVE_LIN, UNIT_PCT },
        { "MIX",      0.f,  1.f,  0.45f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 1.0f,
    .create = hall_create, .destroy = hall_destroy, .process = hall_process, .reset = hall_reset,
};

/* ======================= SHIMMER ======================= */

static const char *const INTERVALS[] = { "OCTAVE", "FIFTH", "OCT+5TH", "OCT DOWN" };
static const float INTERVAL_RATIO[] = { 2.f, 1.4983071f, 2.9966142f, 0.5f };

typedef struct {
    RvCore c;
    PitchShift ps;
    float fb;              /* last mono output of the tank */
    float hp, lp;          /* filters on the shimmer path */
    float ratio_s;
} Shimmer;

static void *shimmer_create(float sr)
{
    Shimmer *s = calloc(1, sizeof(Shimmer));
    if (!s) return NULL;
    int ok = rv_init(&s->c, sr) && pitch_init(&s->ps, 0.09f * sr);
    if (!ok) { rv_free(&s->c); delay_free(&s->ps.d); free(s); return NULL; }
    s->ratio_s = 2.f;
    return s;
}
static void shimmer_destroy(void *st) { Shimmer *s = st; rv_free(&s->c); delay_free(&s->ps.d); free(s); }
static void shimmer_reset(void *st)
{
    Shimmer *s = st;
    rv_clear(&s->c);
    delay_clear(&s->ps.d);
    s->fb = s->hp = s->lp = 0;
}

static void shimmer_process(void *st, float *l, float *r, int n, const float *v)
{
    Shimmer *s = st;
    /* v: decay, shimmer, interval, tone, mix */
    rv_setup(&s->c, v[0], 0.85f, v[3], 0.35f, 20.f);
    float amount = v[1] * 0.5f;
    float target = INTERVAL_RATIO[(int)v[2] & 3];
    float a_hp = onepole_coef(250.f, s->c.sr);
    float a_lp = onepole_coef(fminf(v[3] * 1.2f, 9000.f), s->c.sr);
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        s->ratio_s += (target - s->ratio_s) * 0.0005f;
        float p = pitch_tick(&s->ps, s->fb, s->ratio_s);
        s->lp += a_lp * (p - s->lp);
        s->hp += a_hp * (s->lp - s->hp);
        float inject = soft_clip((s->lp - s->hp) * amount * 1.4f) * 0.5f;
        float ol, orr;
        rv_tick(&s->c, l[i], r[i], inject, &ol, &orr);
        s->fb = (ol + orr) * 0.5f;
        l[i] = l[i] * dry + ol * wet;
        r[i] = r[i] * dry + orr * wet;
    }
}

const FxDef FX_SHIMMER = {
    .key = "shimmer", .name = "SHIMMER", .about = "Reverb that climbs into glowing octaves",
    .category = CAT_REVERB, .nparams = 5,
    .p = {
        { "DECAY",    0.5f, 40.f, 10.f, CURVE_EXP, UNIT_SEC },
        { "SHIMMER",  0.f,  1.f,  0.5f, CURVE_LIN, UNIT_PCT },
        { "INTERVAL", 0.f,  3.f,  0.f,  CURVE_LIN, UNIT_LABEL, INTERVALS, 4 },
        { "TONE",     1500.f, 12000.f, 6000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",      0.f,  1.f,  0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 1.3f,
    .create = shimmer_create, .destroy = shimmer_destroy, .process = shimmer_process, .reset = shimmer_reset,
};

/* ======================= PLATE ======================= */
/* The same tank kept small, dense and bright: the smooth shine of a studio plate. */

static void plate_process(void *st, float *l, float *r, int n, const float *v)
{
    Hall *h = st;
    /* v: decay, predelay, tone, mix */
    rv_setup(&h->c, v[0], 0.22f, v[2], 0.15f, v[1]);
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    for (int i = 0; i < n; i++) {
        float ol, orr;
        rv_tick(&h->c, l[i], r[i], 0.f, &ol, &orr);
        l[i] = l[i] * dry + ol * wet * 1.2f;
        r[i] = r[i] * dry + orr * wet * 1.2f;
    }
}

const FxDef FX_PLATE = {
    .key = "plate", .name = "PLATE", .about = "Bright, smooth studio shine",
    .category = CAT_REVERB, .nparams = 4,
    .p = {
        { "DECAY",    0.3f, 20.f, 3.5f, CURVE_EXP, UNIT_SEC },
        { "PREDELAY", 0.f,  150.f, 10.f, CURVE_LIN, UNIT_MS },
        { "TONE",     2000.f, 16000.f, 9000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",      0.f,  1.f,  0.35f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 1.0f,
    .create = hall_create, .destroy = hall_destroy, .process = plate_process, .reset = hall_reset,
};
