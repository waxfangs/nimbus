/* SKIFF - reverbs: HALL, SHIMMER, PLATE, BLOOM, SPRING, INFINITE, CATHEDRAL, CLOUD, GHOST, DARK, CRYSTALS,
 * and SEASONS (a texture that lives on the same tank).
 * The big ones share one 8-line feedback delay network with input diffusion,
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

/* ======================= BLOOM ======================= */
/* A big reverb whose tail swells in behind each new phrase instead of
 * arriving all at once. */

typedef struct {
    RvCore c;
    float env_f, env_s, g;
    int falling, holdoff;
} Bloom;

static void *bloom_create(float sr)
{
    Bloom *b = calloc(1, sizeof(Bloom));
    if (!b) return NULL;
    if (!rv_init(&b->c, sr)) { rv_free(&b->c); free(b); return NULL; }
    return b;
}
static void bloom_destroy(void *st) { Bloom *b = st; rv_free(&b->c); free(b); }
static void bloom_reset(void *st) { Bloom *b = st; rv_clear(&b->c); b->env_f = b->env_s = b->g = 0; b->falling = 0; }

static void bloom_process(void *st, float *l, float *r, int n, const float *v)
{
    Bloom *b = st;
    /* v: decay, bloom s, tone, mix */
    float sr = b->c.sr;
    rv_setup(&b->c, v[0], 0.95f, v[2], 0.5f, 40.f);
    float up = 1.f / (v[1] * sr), down = 1.f / (0.15f * sr);
    float fa = onepole_coef(400.f, sr), fr = onepole_coef(8.f, sr), sl = onepole_coef(1.f, sr);
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    for (int i = 0; i < n; i++) {
        float x = fmaxf(fabsf(l[i]), fabsf(r[i]));
        b->env_f += (x - b->env_f) * (x > b->env_f ? fa : fr);
        b->env_s += (b->env_f - b->env_s) * sl;
        if (b->holdoff > 0) b->holdoff--;
        if (b->holdoff == 0 && b->env_f > 0.01f && b->env_f > b->env_s * 1.8f) { b->falling = 1; b->holdoff = (int)(0.4f * sr); }
        if (b->falling) { b->g -= down; if (b->g <= 0.25f) { b->g = 0.25f; b->falling = 0; } }
        else if (b->g < 1.f) { b->g += up; if (b->g > 1.f) b->g = 1.f; }
        float gg = b->g * b->g * (3.f - 2.f * b->g);
        float ol, orr;
        rv_tick(&b->c, l[i], r[i], 0.f, &ol, &orr);
        l[i] = l[i] * dry + ol * wet * gg * 0.9f;
        r[i] = r[i] * dry + orr * wet * gg * 0.9f;
    }
}

const FxDef FX_BLOOM = {
    .key = "bloom", .name = "BLOOM", .about = "A reverb that swells in slowly behind you",
    .category = CAT_REVERB, .nparams = 4,
    .p = {
        { "DECAY", 1.f, 40.f, 12.f, CURVE_EXP, UNIT_SEC },
        { "BLOOM", 0.2f, 8.f, 2.f, CURVE_EXP, UNIT_SEC },
        { "TONE",  1200.f, 12000.f, 4500.f, CURVE_EXP, UNIT_HZ },
        { "MIX",   0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 1.0f,
    .create = bloom_create, .destroy = bloom_destroy, .process = bloom_process, .reset = bloom_reset,
};

/* ======================= SPRING ======================= */
/* A delay loop full of dispersive allpasses: the chirpy, drippy boing of
 * an amp's spring tank. */

#define SPR_AP 16

typedef struct {
    float sr;
    Delay d[2];
    float len[2];
    float s[2][SPR_AP];
    float lp[2], hp[2];
} Spring;

static void *spring_create(float sr)
{
    Spring *s = calloc(1, sizeof(Spring));
    if (!s) return NULL;
    s->sr = sr;
    s->len[0] = 0.037f * sr;
    s->len[1] = 0.0413f * sr;
    if (!delay_init(&s->d[0], (int)(0.05f * sr)) || !delay_init(&s->d[1], (int)(0.05f * sr))) {
        delay_free(&s->d[0]); delay_free(&s->d[1]); free(s); return NULL;
    }
    return s;
}
static void spring_destroy(void *st) { Spring *s = st; delay_free(&s->d[0]); delay_free(&s->d[1]); free(s); }
static void spring_reset(void *st)
{
    Spring *s = st;
    delay_clear(&s->d[0]); delay_clear(&s->d[1]);
    memset(s->s, 0, sizeof(s->s));
    s->lp[0] = s->lp[1] = s->hp[0] = s->hp[1] = 0;
}

static void spring_process(void *st, float *l, float *r, int n, const float *v)
{
    Spring *s = st;
    /* v: decay, drip, tone, mix */
    float a = -0.35f - 0.4f * v[1];
    float alp = onepole_coef(v[2], s->sr), ahp = onepole_coef(120.f, s->sr);
    float g[2] = { t60_gain(s->len[0], v[0], s->sr), t60_gain(s->len[1], v[0], s->sr) };
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    for (int i = 0; i < n; i++) {
        float *io[2] = { &l[i], &r[i] };
        for (int c = 0; c < 2; c++) {
            float y = delay_read(&s->d[c], s->len[c]);
            for (int k = 0; k < SPR_AP; k++) {   /* first-order allpasses: high notes arrive first */
                float o = a * y + s->s[c][k];
                s->s[c][k] = y - a * o;
                y = o;
            }
            s->lp[c] += alp * (y - s->lp[c]);
            s->hp[c] += ahp * (s->lp[c] - s->hp[c]);
            float out = s->lp[c] - s->hp[c];
            delay_write(&s->d[c], soft_clip(*io[c] * 0.6f + out * g[c]));
            *io[c] = *io[c] * dry + out * wet * 1.4f;
        }
    }
}

const FxDef FX_SPRING = {
    .key = "spring", .name = "SPRING", .about = "Drippy, boingy amp-style spring tank",
    .category = CAT_REVERB, .nparams = 4,
    .p = {
        { "DECAY", 0.5f, 6.f, 2.f, CURVE_EXP, UNIT_SEC },
        { "DRIP",  0.f, 1.f, 0.6f, CURVE_LIN, UNIT_PCT },
        { "TONE",  1500.f, 9000.f, 4000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",   0.f, 1.f, 0.35f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 0.2f,
    .create = spring_create, .destroy = spring_destroy, .process = spring_process, .reset = spring_reset,
};

/* ======================= INFINITE ======================= */
/* A long reverb that X can hold forever: the tail stops decaying and becomes
 * a pad you play over. Press X again to let it fade. */

typedef struct {
    RvCore c;
    volatile int held;
    float in_g;
} Infinite;

static void *inf_create(float sr)
{
    Infinite *f = calloc(1, sizeof(Infinite));
    if (!f) return NULL;
    if (!rv_init(&f->c, sr)) { rv_free(&f->c); free(f); return NULL; }
    f->in_g = 1.f;
    return f;
}
static void inf_destroy(void *st) { Infinite *f = st; rv_free(&f->c); free(f); }
static void inf_reset(void *st) { Infinite *f = st; rv_clear(&f->c); f->held = 0; f->in_g = 1.f; }
static void inf_act(void *st) { Infinite *f = st; f->held = !f->held; }
static void inf_bypass(void *st) { ((Infinite *)st)->held = 0; }
static int  inf_active(void *st) { return ((Infinite *)st)->held; }

static void inf_process(void *st, float *l, float *r, int n, const float *v)
{
    Infinite *f = st;
    /* v: decay, size, tone, mix */
    rv_setup(&f->c, v[0], v[1], v[2], 0.45f, 20.f);
    if (f->held) {   /* nothing leaves the tank and nothing new goes in */
        for (int k = 0; k < RV_N; k++) f->c.g[k] = 1.f;
        f->c.damp = 1.f;
        f->c.mod_depth = 0.f;   /* the wobble would slowly soften a held pad */
    }
    float step = 1.f / (0.08f * f->c.sr);
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    for (int i = 0; i < n; i++) {
        if (f->held) { f->in_g -= step; if (f->in_g < 0.f) f->in_g = 0.f; }
        else { f->in_g += step; if (f->in_g > 1.f) f->in_g = 1.f; }
        float ol, orr;
        rv_tick(&f->c, l[i] * f->in_g, r[i] * f->in_g, 0.f, &ol, &orr);
        l[i] = l[i] * dry + ol * wet;
        r[i] = r[i] * dry + orr * wet;
    }
}

const FxDef FX_INFINITE = {
    .key = "infinite", .name = "INFINITE", .about = "X holds the reverb forever as a pad",
    .category = CAT_REVERB, .nparams = 4,
    .p = {
        { "DECAY", 2.f, 60.f, 20.f, CURVE_EXP, UNIT_SEC },
        { "SIZE",  0.f, 1.f, 0.85f, CURVE_LIN, UNIT_PCT },
        { "TONE",  1200.f, 12000.f, 5000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",   0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .action = "HOLD", .load = 1.0f,
    .create = inf_create, .destroy = inf_destroy, .process = inf_process, .reset = inf_reset,
    .act = inf_act, .bypass = inf_bypass, .active = inf_active,
};

/* ======================= CATHEDRAL ======================= */
/* The biggest room: a ring of stone first reflections, then a long, dark tail. */

static const float CATH_L[6] = { 23.f, 41.f, 67.f, 97.f, 131.f, 173.f };
static const float CATH_R[6] = { 29.f, 47.f, 73.f, 103.f, 139.f, 181.f };
static const float CATH_G[6] = { 0.55f, 0.45f, 0.38f, 0.3f, 0.24f, 0.18f };

typedef struct { RvCore c; Delay el, er; float lpl, lpr; } Cathedral;

static void *cath_create(float sr)
{
    Cathedral *h = calloc(1, sizeof(Cathedral));
    if (!h) return NULL;
    int ok = rv_init(&h->c, sr) && delay_init(&h->el, (int)(0.2f * sr)) && delay_init(&h->er, (int)(0.2f * sr));
    if (!ok) { rv_free(&h->c); delay_free(&h->el); delay_free(&h->er); free(h); return NULL; }
    return h;
}
static void cath_destroy(void *st) { Cathedral *h = st; rv_free(&h->c); delay_free(&h->el); delay_free(&h->er); free(h); }
static void cath_reset(void *st) { Cathedral *h = st; rv_clear(&h->c); delay_clear(&h->el); delay_clear(&h->er); h->lpl = h->lpr = 0; }

static void cath_process(void *st, float *l, float *r, int n, const float *v)
{
    Cathedral *h = st;
    /* v: decay, predelay, tone, early, mix */
    rv_setup(&h->c, v[0], 1.f, v[2], 0.3f, v[1]);
    float er_amt = v[3] * 0.6f, a = onepole_coef(v[2] * 1.5f, h->c.sr);
    int tl[6], tr[6];
    for (int k = 0; k < 6; k++) { tl[k] = (int)(CATH_L[k] * h->c.sr / 1000.f); tr[k] = (int)(CATH_R[k] * h->c.sr / 1000.f); }
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        delay_write(&h->el, l[i]);
        delay_write(&h->er, r[i]);
        float el = 0, er = 0;
        for (int k = 0; k < 6; k++) { el += delay_tap(&h->el, tl[k]) * CATH_G[k]; er += delay_tap(&h->er, tr[k]) * CATH_G[k]; }
        h->lpl += a * (el - h->lpl);
        h->lpr += a * (er - h->lpr);
        float ol, orr;
        rv_tick(&h->c, l[i] + h->lpr * 0.3f, r[i] + h->lpl * 0.3f, 0.f, &ol, &orr);
        l[i] = l[i] * dry + (ol + h->lpl * er_amt) * wet;
        r[i] = r[i] * dry + (orr + h->lpr * er_amt) * wet;
    }
}

const FxDef FX_CATHEDRAL = {
    .key = "cathedral", .name = "CATHEDRAL", .about = "A vast stone room with a long, dark tail",
    .category = CAT_REVERB, .nparams = 5,
    .p = {
        { "DECAY",    3.f, 60.f, 14.f, CURVE_EXP, UNIT_SEC },
        { "PREDELAY", 0.f, 250.f, 60.f, CURVE_LIN, UNIT_MS },
        { "TONE",     800.f, 9000.f, 3000.f, CURVE_EXP, UNIT_HZ },
        { "EARLY",    0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
        { "MIX",      0.f, 1.f, 0.45f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 1.05f,
    .create = cath_create, .destroy = cath_destroy, .process = cath_process, .reset = cath_reset,
};

/* ======================= CLOUD ======================= */
/* Smeared so far before it reaches the room that notes lose their edges and
 * hang in a swirling, slowly turning wash. */

static const float CLOUD_MS[6] = { 23.1f, 31.7f, 41.3f, 53.9f, 67.1f, 79.3f };

typedef struct { RvCore c; Allpass al[6], ar[6]; } CloudVerb;

static void *cv_create(float sr)
{
    CloudVerb *h = calloc(1, sizeof(CloudVerb));
    if (!h) return NULL;
    int ok = rv_init(&h->c, sr);
    for (int k = 0; k < 6; k++) {
        h->al[k].len = (int)(CLOUD_MS[k] * sr / 1000.f);
        h->ar[k].len = (int)(CLOUD_MS[k] * 1.09f * sr / 1000.f);
        ok &= delay_init(&h->al[k].d, h->al[k].len + 4);
        ok &= delay_init(&h->ar[k].d, h->ar[k].len + 4);
    }
    if (!ok) {
        rv_free(&h->c);
        for (int k = 0; k < 6; k++) { delay_free(&h->al[k].d); delay_free(&h->ar[k].d); }
        free(h);
        return NULL;
    }
    return h;
}
static void cv_destroy(void *st)
{
    CloudVerb *h = st;
    rv_free(&h->c);
    for (int k = 0; k < 6; k++) { delay_free(&h->al[k].d); delay_free(&h->ar[k].d); }
    free(h);
}
static void cv_reset(void *st)
{
    CloudVerb *h = st;
    rv_clear(&h->c);
    for (int k = 0; k < 6; k++) { delay_clear(&h->al[k].d); delay_clear(&h->ar[k].d); }
}

static void cv_process(void *st, float *l, float *r, int n, const float *v)
{
    CloudVerb *h = st;
    /* v: decay, diffuse, swirl, tone, mix */
    rv_setup(&h->c, v[0], 0.85f, v[3], 0.4f + 2.2f * v[2], 20.f);
    float g = 0.35f + 0.4f * v[1];
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        float a = l[i], b = r[i];
        for (int k = 0; k < 6; k++) { a = allpass_tick(&h->al[k], a, g); b = allpass_tick(&h->ar[k], b, g); }
        float ol, orr;
        rv_tick(&h->c, a, b, 0.f, &ol, &orr);
        l[i] = l[i] * dry + ol * wet;
        r[i] = r[i] * dry + orr * wet;
    }
}

const FxDef FX_CLOUD = {
    .key = "cloud_verb", .name = "CLOUD", .about = "A soft, swirling wash with no edges at all",
    .category = CAT_REVERB, .nparams = 5,
    .p = {
        { "DECAY",   1.f, 40.f, 10.f, CURVE_EXP, UNIT_SEC },
        { "DIFFUSE", 0.f, 1.f, 0.7f, CURVE_LIN, UNIT_PCT },
        { "SWIRL",   0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
        { "TONE",    1200.f, 12000.f, 4500.f, CURVE_EXP, UNIT_HZ },
        { "MIX",     0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 1.1f,
    .create = cv_create, .destroy = cv_destroy, .process = cv_process, .reset = cv_reset,
};

/* ======================= GHOST ======================= */
/* A reverse reverb: the room is played backwards, so every note is preceded
 * by its own reverb swelling up into it. */

typedef struct { RvCore c; Delay bl, br; float p[2], T[2]; float lp_l, lp_r; } Ghost;

static void *ghost_create(float sr)
{
    Ghost *h = calloc(1, sizeof(Ghost));
    if (!h) return NULL;
    int ok = rv_init(&h->c, sr) && delay_init(&h->bl, (int)(5.2f * sr)) && delay_init(&h->br, (int)(5.2f * sr));
    if (!ok) { rv_free(&h->c); delay_free(&h->bl); delay_free(&h->br); free(h); return NULL; }
    h->T[0] = h->T[1] = 1.5f * sr;
    h->p[1] = h->T[1] * 0.5f;
    return h;
}
static void ghost_destroy(void *st) { Ghost *h = st; rv_free(&h->c); delay_free(&h->bl); delay_free(&h->br); free(h); }
static void ghost_reset(void *st) { Ghost *h = st; rv_clear(&h->c); delay_clear(&h->bl); delay_clear(&h->br); h->lp_l = h->lp_r = 0; }

static void ghost_process(void *st, float *l, float *r, int n, const float *v)
{
    Ghost *h = st;
    /* v: length ms, decay, tone, mix */
    float target = v[0] * h->c.sr / 1000.f;
    rv_setup(&h->c, v[1], 0.7f, 9000.f, 0.3f, 0.f);
    float a = onepole_coef(v[2], h->c.sr);
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    for (int i = 0; i < n; i++) {
        float tl, tr;
        rv_tick(&h->c, l[i], r[i], 0.f, &tl, &tr);
        delay_write(&h->bl, tl);
        delay_write(&h->br, tr);
        float ol = 0, orr = 0;
        for (int k = 0; k < 2; k++) {
            if (h->p[k] >= h->T[k]) { h->p[k] -= h->T[k]; h->T[k] = target; if (h->p[k] >= h->T[k]) h->p[k] = 0; }
            float s = sinf(PI_F * h->p[k] / h->T[k]), g = s * s, d = 2.f + 2.f * h->p[k];
            ol += delay_read(&h->bl, d) * g;
            orr += delay_read(&h->br, d) * g;
            h->p[k] += 1.f;
        }
        h->lp_l += a * (ol - h->lp_l);
        h->lp_r += a * (orr - h->lp_r);
        l[i] = l[i] * dry + h->lp_l * 1.3f * wet;
        r[i] = r[i] * dry + h->lp_r * 1.3f * wet;
    }
}

const FxDef FX_GHOST = {
    .key = "ghost", .name = "GHOST", .about = "Reverse reverb that swells up into each note",
    .category = CAT_REVERB, .nparams = 4,
    .p = {
        { "LENGTH", 300.f, 2500.f, 1500.f, CURVE_EXP, UNIT_MS },
        { "DECAY",  0.5f, 20.f, 4.f, CURVE_EXP, UNIT_SEC },
        { "TONE",   1000.f, 14000.f, 5000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",    0.f, 1.f, 0.45f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 1.05f,
    .create = ghost_create, .destroy = ghost_destroy, .process = ghost_process, .reset = ghost_reset,
};

/* ======================= DARK ======================= */
/* After Walrus Audio's Slo "Dark" mode: the sound is dropped an octave before
 * it goes into a big, warm reverb, so a deep shadow hangs under the tail. */

typedef struct {
    RvCore c;
    PitchShift ps;
    float lp1, lp2, hp;
} Dark;

static void *dark_create(float sr)
{
    Dark *d = calloc(1, sizeof(Dark));
    if (!d) return NULL;
    int ok = rv_init(&d->c, sr) && pitch_init(&d->ps, 0.1f * sr);
    if (!ok) { rv_free(&d->c); delay_free(&d->ps.d); free(d); return NULL; }
    return d;
}
static void dark_destroy(void *st) { Dark *d = st; rv_free(&d->c); delay_free(&d->ps.d); free(d); }
static void dark_reset(void *st) { Dark *d = st; rv_clear(&d->c); delay_clear(&d->ps.d); d->lp1 = d->lp2 = d->hp = 0; }

static void dark_process(void *st, float *l, float *r, int n, const float *v)
{
    Dark *d = st;
    /* v: decay, octave, size, tone, mix */
    float sr = d->c.sr;
    rv_setup(&d->c, v[0], v[2], v[3], 0.45f, 25.f);
    float oct = v[1], a_lp = onepole_coef(fminf(v[3], 2500.f), sr), a_hp = onepole_coef(35.f, sr);
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        float m = 0.5f * (l[i] + r[i]);
        float p = pitch_tick(&d->ps, m, 0.5f);
        d->lp1 += a_lp * (p - d->lp1);
        d->lp2 += a_lp * (d->lp1 - d->lp2);
        d->hp += a_hp * (d->lp2 - d->hp);
        float low = (d->lp2 - d->hp) * oct * 1.3f;
        float ol, orr;
        rv_tick(&d->c, l[i] * (1.f - 0.5f * oct) + low, r[i] * (1.f - 0.5f * oct) + low, 0.f, &ol, &orr);
        l[i] = l[i] * dry + ol * wet;
        r[i] = r[i] * dry + orr * wet;
    }
}

const FxDef FX_DARK = {
    .key = "dark", .name = "DARK", .about = "A reverb with a deep octave-down shadow",
    .category = CAT_REVERB, .nparams = 5,
    .p = {
        { "DECAY",  0.5f, 40.f, 9.f, CURVE_EXP, UNIT_SEC },
        { "OCTAVE", 0.f,  1.f,  0.6f, CURVE_LIN, UNIT_PCT },
        { "SIZE",   0.f,  1.f,  0.8f, CURVE_LIN, UNIT_PCT },
        { "TONE",   800.f, 9000.f, 2600.f, CURVE_EXP, UNIT_HZ },
        { "MIX",    0.f,  1.f,  0.45f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 1.1f,
    .create = dark_create, .destroy = dark_destroy, .process = dark_process, .reset = dark_reset,
};

/* ======================= CRYSTALS ======================= */
/* After Eventide's "Crystals": short pieces of what you play are flipped
 * backwards and sped up an octave, then scattered into a reverb, like glass
 * chimes behind the synth. SPARKLE feeds some of the reverb back in. */

typedef struct {
    RvCore c;
    Delay ring;
    float ph;            /* 0..1 through a reversed piece */
    float fb, lp, hp;
} Crystals;

static void *cry_create(float sr)
{
    Crystals *c = calloc(1, sizeof(Crystals));
    if (!c) return NULL;
    int ok = rv_init(&c->c, sr) && delay_init(&c->ring, (int)(2.f * sr));
    if (!ok) { rv_free(&c->c); delay_free(&c->ring); free(c); return NULL; }
    return c;
}
static void cry_destroy(void *st) { Crystals *c = st; rv_free(&c->c); delay_free(&c->ring); free(c); }
static void cry_reset(void *st) { Crystals *c = st; rv_clear(&c->c); delay_clear(&c->ring); c->fb = c->lp = c->hp = 0; }

static void cry_process(void *st, float *l, float *r, int n, const float *v)
{
    Crystals *c = st;
    /* v: decay, piece ms, sparkle, tone, mix */
    float sr = c->c.sr;
    rv_setup(&c->c, v[0], 0.9f, v[3], 0.4f, 30.f);
    /* a read head running backwards at double speed: the delay grows by 3 per sample */
    float L = v[1] * sr / 1000.f, inc = 3.f / L, sparkle = v[2];
    float a_lp = onepole_coef(fminf(v[3] * 1.3f, 12000.f), sr), a_hp = onepole_coef(300.f, sr);
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        float m = 0.5f * (l[i] + r[i]);
        delay_write(&c->ring, soft_clip(m + sparkle * c->fb));
        c->ph += inc;
        if (c->ph >= 1.f) c->ph -= 1.f;
        float pa = c->ph, pb = pa + 0.5f;
        if (pb >= 1.f) pb -= 1.f;
        float sa = sinf(PI_F * pa), sb = sinf(PI_F * pb);
        float x = delay_read(&c->ring, 2.f + L * pa) * sa * sa + delay_read(&c->ring, 2.f + L * pb) * sb * sb;
        c->lp += a_lp * (x - c->lp);
        c->hp += a_hp * (c->lp - c->hp);
        float glass = (c->lp - c->hp) * 0.8f;
        float ol, orr;
        rv_tick(&c->c, l[i] * 0.35f + glass, r[i] * 0.35f + glass, 0.f, &ol, &orr);
        c->fb = 0.5f * (ol + orr);
        l[i] = l[i] * dry + ol * wet * 1.1f;
        r[i] = r[i] * dry + orr * wet * 1.1f;
    }
}

const FxDef FX_CRYSTALS = {
    .key = "crystals", .name = "CRYSTALS", .about = "Backwards octave sparkles in a reverb",
    .category = CAT_REVERB, .nparams = 5,
    .p = {
        { "DECAY",   1.f, 40.f, 9.f, CURVE_EXP, UNIT_SEC },
        { "PIECE",   80.f, 600.f, 260.f, CURVE_EXP, UNIT_MS },
        { "SPARKLE", 0.f, 0.55f, 0.3f, CURVE_LIN, UNIT_PCT },
        { "TONE",    2000.f, 14000.f, 7000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",     0.f, 1.f, 0.45f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 1.15f,
    .create = cry_create, .destroy = cry_destroy, .process = cry_process, .reset = cry_reset,
};

/* ======================= SEASONS ======================= */
/* A year that takes many minutes. The sound turns bright and open (spring),
 * lush and wide (summer), dusty and soft (autumn), then dark and still
 * (winter), so slowly you hardly notice it changing. */

static const char *const SEASON_NAMES[] = { "SPRING", "SUMMER", "AUTUMN", "WINTER" };

typedef struct {
    RvCore c;
    float sr;
    double t;                  /* seconds into the year */
    float start_s;
    Svf f_l, f_r;
    float cut_s, wet_s, dec_s, mod_s, dust_s;
    float vph;
    Delay vd_l, vd_r;
    Rng rng;
    float dust_lp;
} Seasons;

static void *sea_create(float sr)
{
    Seasons *s = calloc(1, sizeof(Seasons));
    if (!s) return NULL;
    int ok = rv_init(&s->c, sr) && delay_init(&s->vd_l, (int)(0.02f * sr)) && delay_init(&s->vd_r, (int)(0.02f * sr));
    if (!ok) { rv_free(&s->c); delay_free(&s->vd_l); delay_free(&s->vd_r); free(s); return NULL; }
    s->sr = sr;
    s->start_s = -1;
    s->cut_s = 8000.f; s->wet_s = 0.5f; s->dec_s = 6.f;
    rng_seed(&s->rng, 0x5EA5);
    return s;
}
static void sea_destroy(void *st) { Seasons *s = st; rv_free(&s->c); delay_free(&s->vd_l); delay_free(&s->vd_r); free(s); }
static void sea_reset(void *st) { Seasons *s = st; rv_clear(&s->c); delay_clear(&s->vd_l); delay_clear(&s->vd_r); }

static void sea_process(void *st, float *l, float *r, int n, const float *v)
{
    Seasons *s = st;
    /* v: year (min), start season, depth, mix */
    float sr = s->sr, depth = v[2];
    if ((int)v[1] != (int)s->start_s) { s->start_s = v[1]; s->t = 0; }   /* picking a season starts the year there */
    s->t += (double)n / sr;
    double year = (double)v[0] * 60.0;
    float ph = (float)fmod((double)v[1] / 4.0 + s->t / year, 1.0);
    /* each quality follows a smooth curve through the year: 0 spring, .25 summer, .5 autumn, .75 winter */
    float bright = 0.5f + 0.5f * cosf(TAU * (ph - 0.15f));          /* most in late spring / summer */
    float lush   = 0.5f + 0.5f * cosf(TAU * (ph - 0.25f));          /* summer */
    float dust   = fmaxf(0.f, cosf(TAU * (ph - 0.5f)));             /* autumn */
    float still  = fmaxf(0.f, cosf(TAU * (ph - 0.75f)));            /* winter */
    float cut = 9000.f * powf(0.2f, depth * (1.f - bright)) + 0.f;
    float wetv = 0.35f + depth * (0.25f * lush + 0.2f * still);
    float dec = 3.f + depth * (6.f * lush + 10.f * still);
    float mod = depth * 0.8f * lush * (1.f - still);
    float k = 1.f - expf(-(float)n / (4.f * sr));   /* everything eases over seconds */
    s->cut_s += (cut - s->cut_s) * k; s->wet_s += (wetv - s->wet_s) * k;
    s->dec_s += (dec - s->dec_s) * k; s->mod_s += (mod - s->mod_s) * k; s->dust_s += (depth * dust - s->dust_s) * k;
    svf_set(&s->f_l, s->cut_s, 0.1f, sr);
    svf_set(&s->f_r, s->cut_s, 0.1f, sr);
    rv_setup(&s->c, s->dec_s, 0.7f + 0.25f * lush, fminf(s->cut_s, 9000.f), 0.3f + 0.5f * s->mod_s, 25.f);
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    float vinc = 0.35f / sr, vdep = s->mod_s * 0.0025f * sr, a_d = onepole_coef(2500.f, sr);
    for (int i = 0; i < n; i++) {
        float xl = svf_tick(&s->f_l, l[i], NULL, NULL), xr = svf_tick(&s->f_r, r[i], NULL, NULL);
        /* summer: a slow, gentle shimmer of pitch */
        s->vph += vinc;
        if (s->vph >= 1.f) s->vph -= 1.f;
        delay_write(&s->vd_l, xl); delay_write(&s->vd_r, xr);
        float sw = sinf(TAU * s->vph);
        xl = delay_read(&s->vd_l, 3.f + vdep * (1.f + sw));
        xr = delay_read(&s->vd_r, 3.f + vdep * (1.f - sw));
        /* autumn: a little soft dust, only while there is sound */
        float lvl = fabsf(xl) + fabsf(xr);
        s->dust_lp += a_d * (rng_bi(&s->rng) - s->dust_lp);
        float dst = s->dust_lp * s->dust_s * 0.05f * fminf(1.f, lvl * 8.f);
        xl = soft_clip(xl * (1.f + s->dust_s)) / (1.f + 0.5f * s->dust_s) + dst;
        xr = soft_clip(xr * (1.f + s->dust_s)) / (1.f + 0.5f * s->dust_s) + dst;
        float ol, orr;
        rv_tick(&s->c, xl, xr, 0.f, &ol, &orr);
        float wv = s->wet_s * wet * 1.6f;
        float dg = dry * (1.f - 0.3f * s->wet_s);   /* the season colours the dry sound too */
        l[i] = (0.2f * l[i] + 0.8f * xl) * dg + ol * wv;
        r[i] = (0.2f * r[i] + 0.8f * xr) * dg + orr * wv;
    }
}

const FxDef FX_SEASONS = {
    .key = "seasons", .name = "SEASONS", .about = "A slow year: bright, lush, dusty, still",
    .category = CAT_TEXTURE, .nparams = 4,
    .p = {
        { "YEAR",  2.f, 60.f, 12.f, CURVE_EXP, UNIT_MIN },
        { "FROM",  0.f, 3.f, 0.f, CURVE_LIN, UNIT_LABEL, SEASON_NAMES, 4 },
        { "DEPTH", 0.f, 1.f, 0.7f, CURVE_LIN, UNIT_PCT },
        { "MIX",   0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 1.1f,
    .create = sea_create, .destroy = sea_destroy, .process = sea_process, .reset = sea_reset,
};
