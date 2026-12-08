/* Tacklebox - texture: TAPE AGE, BITCRUSH, VINYL DUST, RADIO, WARMTH, FUZZ, OCEAN */
#include <stdlib.h>
#include "fx.h"
#include "dsp.h"

typedef struct {
    float sr;
    Delay dl, dr;
    Wander wow, flut, drop;
    float fph;
    float lp1_l, lp2_l, hp_l, lp1_r, lp2_r, hp_r;
    float hiss_l, hiss_r;
    float drop_s;
    Rng rng;
} TapeAge;

static void *age_create(float sr)
{
    TapeAge *t = calloc(1, sizeof(TapeAge));
    if (!t) return NULL;
    if (!delay_init(&t->dl, (int)(0.03f * sr)) || !delay_init(&t->dr, (int)(0.03f * sr))) {
        delay_free(&t->dl); delay_free(&t->dr); free(t); return NULL;
    }
    t->sr = sr;
    wander_init(&t->wow, 0x3A9E);
    wander_init(&t->flut, 0xF1A7);
    wander_init(&t->drop, 0xD80);
    rng_seed(&t->rng, 0x415E);
    t->drop_s = 1.f;
    return t;
}
static void age_destroy(void *st) { TapeAge *t = st; delay_free(&t->dl); delay_free(&t->dr); free(t); }
static void age_reset(void *st)
{
    TapeAge *t = st;
    delay_clear(&t->dl); delay_clear(&t->dr);
    t->lp1_l = t->lp2_l = t->hp_l = t->lp1_r = t->lp2_r = t->hp_r = 0;
}

static void age_process(void *st, float *l, float *r, int n, const float *v)
{
    TapeAge *t = st;
    /* v: wow, flutter, drive, age, hiss */
    float sr = t->sr;
    float base = 0.010f * sr;
    float wow_d = v[0] * 0.0035f * sr, flut_d = v[1] * 0.0003f * sr;
    float drive = 1.f + v[2] * 7.f, comp = 1.f / sqrtf(drive);
    float age = v[3];
    float a_lp = onepole_coef(18000.f * powf(2600.f / 18000.f, age), sr);
    float a_hp = onepole_coef(20.f + 230.f * age * age, sr);
    float hiss = v[4] * v[4] * 0.03f;
    float a_hiss = onepole_coef(7000.f, sr);
    float drop_amt = age > 0.45f ? (age - 0.45f) / 0.55f : 0.f;
    float s_drop = onepole_coef(30.f, sr);
    for (int i = 0; i < n; i++) {
        delay_write(&t->dl, l[i]);
        delay_write(&t->dr, r[i]);
        t->fph += 6.7f / sr;
        if (t->fph >= 1.f) t->fph -= 1.f;
        float m = base + wander_step(&t->wow, 0.55f / sr) * wow_d
                + (0.7f * sinf(TAU * t->fph) + 0.3f * wander_step(&t->flut, 9.f / sr)) * flut_d;
        float xl = delay_read_cubic(&t->dl, m), xr = delay_read_cubic(&t->dr, m);
        xl = soft_clip(xl * drive) * comp;
        xr = soft_clip(xr * drive) * comp;
        /* two lowpasses for a softer roll-off, then the low cut */
        t->lp1_l += a_lp * (xl - t->lp1_l); t->lp2_l += a_lp * (t->lp1_l - t->lp2_l);
        t->lp1_r += a_lp * (xr - t->lp1_r); t->lp2_r += a_lp * (t->lp1_r - t->lp2_r);
        t->hp_l += a_hp * (t->lp2_l - t->hp_l);
        t->hp_r += a_hp * (t->lp2_r - t->hp_r);
        float ol = t->lp2_l - t->hp_l, orr = t->lp2_r - t->hp_r;
        /* worn tape: the level sometimes sags */
        float dw = wander_step(&t->drop, 1.3f / sr);
        float target = 1.f - drop_amt * 0.6f * clampf((dw - 0.35f) / 0.65f, 0.f, 1.f);
        t->drop_s += (target - t->drop_s) * s_drop;
        t->hiss_l += a_hiss * (rng_bi(&t->rng) - t->hiss_l);
        t->hiss_r += a_hiss * (rng_bi(&t->rng) - t->hiss_r);
        l[i] = ol * t->drop_s + t->hiss_l * hiss;
        r[i] = orr * t->drop_s + t->hiss_r * hiss;
    }
}

const FxDef FX_TAPE_AGE = {
    .key = "tape_age", .name = "TAPE AGE", .about = "A worn cassette: wobble, warmth and hiss",
    .category = CAT_TEXTURE, .nparams = 5,
    .p = {
        { "WOW",     0.f, 1.f, 0.35f, CURVE_LIN, UNIT_PCT },
        { "FLUTTER", 0.f, 1.f, 0.25f, CURVE_LIN, UNIT_PCT },
        { "DRIVE",   0.f, 1.f, 0.3f,  CURVE_LIN, UNIT_PCT },
        { "AGE",     0.f, 1.f, 0.4f,  CURVE_LIN, UNIT_PCT },
        { "HISS",    0.f, 1.f, 0.2f,  CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.15f,
    .create = age_create, .destroy = age_destroy, .process = age_process, .reset = age_reset,
};

/* ======================= BITCRUSHER ======================= */

typedef struct {
    float sr;
    float ph, hold_l, hold_r;
    float lp_l, lp_r;
} Crush;

static void *crush_create(float sr)
{
    Crush *c = calloc(1, sizeof(Crush));
    if (!c) return NULL;
    c->sr = sr;
    return c;
}
static void crush_destroy(void *st) { free(st); }
static void crush_reset(void *st) { Crush *c = st; c->hold_l = c->hold_r = c->lp_l = c->lp_r = 0; }

static void crush_process(void *st, float *l, float *r, int n, const float *v)
{
    Crush *c = st;
    /* v: bits, rate, tone, mix */
    float steps = exp2f(v[0] - 1.f), inv = 1.f / steps;
    float inc = v[1] / c->sr, a = onepole_coef(v[2], c->sr);
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    for (int i = 0; i < n; i++) {
        c->ph += inc;
        if (c->ph >= 1.f) {
            c->ph -= floorf(c->ph);
            c->hold_l = floorf(clampf(l[i], -1.f, 1.f) * steps + 0.5f) * inv;
            c->hold_r = floorf(clampf(r[i], -1.f, 1.f) * steps + 0.5f) * inv;
        }
        c->lp_l += a * (c->hold_l - c->lp_l);
        c->lp_r += a * (c->hold_r - c->lp_r);
        l[i] = l[i] * dry + c->lp_l * wet;
        r[i] = r[i] * dry + c->lp_r * wet;
    }
}

const FxDef FX_BITCRUSH = {
    .key = "bitcrush", .name = "BITCRUSH", .about = "Crunchy, low-fi digital grit",
    .category = CAT_TEXTURE, .nparams = 4,
    .p = {
        { "BITS", 2.f, 16.f, 8.f, CURVE_LIN, UNIT_INT },
        { "RATE", 500.f, 48000.f, 11000.f, CURVE_EXP, UNIT_HZ },
        { "TONE", 1000.f, 18000.f, 9000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",  0.f, 1.f, 0.6f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.03f,
    .create = crush_create, .destroy = crush_destroy, .process = crush_process, .reset = crush_reset,
};

/* ======================= VINYL DUST ======================= */
/* A record playing underneath: crackle, the odd pop, surface noise and a
 * slow warp, plus the softened top end of an old pressing. */

typedef struct {
    float sr;
    Delay dl, dr;
    Rng rng;
    float wph;
    float click_l, click_r;
    float pop_env, pop_ph, pop_hz;
    float noise_l, noise_r;
    float lp_l, lp_r;
} Vinyl;

static void *vinyl_create(float sr)
{
    Vinyl *v = calloc(1, sizeof(Vinyl));
    if (!v) return NULL;
    if (!delay_init(&v->dl, (int)(0.02f * sr)) || !delay_init(&v->dr, (int)(0.02f * sr))) {
        delay_free(&v->dl); delay_free(&v->dr); free(v); return NULL;
    }
    v->sr = sr;
    rng_seed(&v->rng, 0x5EED33);
    return v;
}
static void vinyl_destroy(void *st) { Vinyl *v = st; delay_free(&v->dl); delay_free(&v->dr); free(v); }
static void vinyl_reset(void *st)
{
    Vinyl *v = st;
    delay_clear(&v->dl); delay_clear(&v->dr);
    v->lp_l = v->lp_r = v->click_l = v->click_r = v->pop_env = 0;
}

static void vinyl_process(void *st, float *l, float *r, int n, const float *p)
{
    Vinyl *v = st;
    /* p: crackle, pops, surface, wobble, warmth */
    float sr = v->sr;
    float crackle_p = p[0] * p[0] * 0.004f, pop_p = p[1] * p[1] * 0.00004f;
    float surface = p[2] * p[2] * 0.02f;
    float wob = p[3] * 0.0016f * sr, base = 0.006f * sr;
    float a = onepole_coef(18000.f * powf(5000.f / 18000.f, p[4]), sr), an = onepole_coef(3000.f, sr);
    float drive = 1.f + p[4] * 2.f, comp = 1.f / sqrtf(drive);
    for (int i = 0; i < n; i++) {
        delay_write(&v->dl, l[i]);
        delay_write(&v->dr, r[i]);
        v->wph += 0.55f / sr;   /* 33 rpm */
        if (v->wph >= 1.f) v->wph -= 1.f;
        float d = base + sinf(TAU * v->wph) * wob;
        float xl = soft_clip(delay_read(&v->dl, d) * drive) * comp;
        float xr = soft_clip(delay_read(&v->dr, d) * drive) * comp;
        v->lp_l += a * (xl - v->lp_l);
        v->lp_r += a * (xr - v->lp_r);

        if (rng_f(&v->rng) < crackle_p) {
            float amp = (0.02f + 0.1f * rng_f(&v->rng)) * (0.5f + p[0]);
            float side = rng_f(&v->rng);
            if (side < 0.6f) v->click_l = amp;
            if (side > 0.4f) v->click_r = amp;
        }
        if (v->pop_env < 0.001f && rng_f(&v->rng) < pop_p) {
            v->pop_env = 0.15f + 0.2f * p[1];
            v->pop_hz = 60.f + 70.f * rng_f(&v->rng);
            v->pop_ph = 0;
        }
        float cl = v->click_l * rng_bi(&v->rng), cr = v->click_r * rng_bi(&v->rng);
        v->click_l *= 0.55f; v->click_r *= 0.55f;
        float pop = 0;
        if (v->pop_env > 0.0005f) {
            v->pop_ph += v->pop_hz / sr;
            pop = sinf(TAU * v->pop_ph) * v->pop_env;
            v->pop_env *= 0.9985f;
        }
        v->noise_l += an * (rng_bi(&v->rng) - v->noise_l);
        v->noise_r += an * (rng_bi(&v->rng) - v->noise_r);
        l[i] = v->lp_l + cl + pop + v->noise_l * surface;
        r[i] = v->lp_r + cr + pop + v->noise_r * surface;
    }
}

const FxDef FX_VINYL = {
    .key = "vinyl", .name = "VINYL DUST", .about = "An old record: crackle, pops and warp",
    .category = CAT_TEXTURE, .nparams = 5,
    .p = {
        { "CRACKLE", 0.f, 1.f, 0.4f, CURVE_LIN, UNIT_PCT },
        { "POPS",    0.f, 1.f, 0.25f, CURVE_LIN, UNIT_PCT },
        { "SURFACE", 0.f, 1.f, 0.2f, CURVE_LIN, UNIT_PCT },
        { "WOBBLE",  0.f, 1.f, 0.2f, CURVE_LIN, UNIT_PCT },
        { "WARMTH",  0.f, 1.f, 0.4f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.08f,
    .create = vinyl_create, .destroy = vinyl_destroy, .process = vinyl_process, .reset = vinyl_reset,
};

/* ======================= HAUNTED RADIO ======================= */
/* A distant AM station: thin, wobbling, fading in and out under static. */

typedef struct {
    float sr;
    Delay d;
    Svf b1, b2, nb;
    Wander warp, fade, tune;
    Rng rng;
    float gain_s, click;
    int count;
} Radio;

static void *radio_create(float sr)
{
    Radio *r = calloc(1, sizeof(Radio));
    if (!r) return NULL;
    if (!delay_init(&r->d, (int)(0.02f * sr))) { free(r); return NULL; }
    r->sr = sr;
    wander_init(&r->warp, 0x4AD10);
    wander_init(&r->fade, 0xFADE);
    wander_init(&r->tune, 0x7E7E);
    rng_seed(&r->rng, 0x57A71C);
    r->gain_s = 1.f;
    svf_set(&r->b1, 1000.f, 0.5f, sr);
    svf_set(&r->b2, 1000.f, 0.5f, sr);
    svf_set(&r->nb, 2200.f, 0.3f, sr);
    return r;
}
static void radio_destroy(void *st) { Radio *r = st; delay_free(&r->d); free(r); }
static void radio_reset(void *st)
{
    Radio *r = st;
    delay_clear(&r->d);
    r->b1.ic1 = r->b1.ic2 = r->b2.ic1 = r->b2.ic2 = r->nb.ic1 = r->nb.ic2 = 0;
}

static void radio_process(void *st, float *l, float *rr, int n, const float *v)
{
    Radio *r = st;
    /* v: tuning hz, drift, static, warp, mix */
    float sr = r->sr;
    float drift = v[1], stat = v[2], warp = v[3] * 0.0022f * sr;
    float smooth = onepole_coef(4.f, sr);
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        float x = (l[i] + rr[i]) * 0.5f;
        delay_write(&r->d, x);
        float y = delay_read(&r->d, 0.008f * sr + wander_step(&r->warp, 0.35f / sr) * warp);
        if ((r->count++ & 15) == 0) {   /* the dial slips a little */
            float hz = v[0] * exp2f(drift * 0.35f * wander_step(&r->tune, 16.f * 0.05f / sr));
            svf_set(&r->b1, hz, 0.45f, sr);
            svf_set(&r->b2, hz * 1.3f, 0.45f, sr);
        }
        float bp1, bp2;
        svf_tick(&r->b1, y, &bp1, NULL);
        svf_tick(&r->b2, bp1 * r->b1.k * 2.f, &bp2, NULL);
        float voice = soft_clip(bp2 * r->b2.k * 4.f);
        /* the station fades in and out, and the static rises when it does */
        float f = 0.5f + 0.5f * wander_step(&r->fade, 0.12f / sr);
        float target = 1.f - drift * 0.85f * f * f;
        r->gain_s += (target - r->gain_s) * smooth;
        float nbp;
        svf_tick(&r->nb, rng_bi(&r->rng), &nbp, NULL);
        if (rng_f(&r->rng) < stat * 0.0015f) r->click = 0.2f * stat;
        float clk = r->click * rng_bi(&r->rng);
        r->click *= 0.6f;
        float noise = nbp * r->nb.k * stat * (0.05f + 0.25f * (1.f - r->gain_s)) + clk;
        float out = voice * r->gain_s + noise;
        l[i] = l[i] * dry + out * wet;
        rr[i] = rr[i] * dry + out * wet;
    }
}

const FxDef FX_RADIO = {
    .key = "radio", .name = "RADIO", .about = "A distant station fading under static",
    .category = CAT_TEXTURE, .nparams = 5,
    .p = {
        { "TUNING", 400.f, 2500.f, 1000.f, CURVE_EXP, UNIT_HZ },
        { "DRIFT",  0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
        { "STATIC", 0.f, 1.f, 0.35f, CURVE_LIN, UNIT_PCT },
        { "WARP",   0.f, 1.f, 0.3f, CURVE_LIN, UNIT_PCT },
        { "MIX",    0.f, 1.f, 0.8f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.1f,
    .create = radio_create, .destroy = radio_destroy, .process = radio_process, .reset = radio_reset,
};

/* ======================= WARMTH ======================= */
/* Gentle tube-style saturation: rounder, thicker, a little glow on top. */

typedef struct { float sr, lp_l, lp_r, dc_xl, dc_yl, dc_xr, dc_yr; } Warmth;

static void *warmth_create(float sr) { Warmth *w = calloc(1, sizeof(Warmth)); if (w) w->sr = sr; return w; }
static void warmth_destroy(void *st) { free(st); }
static void warmth_reset(void *st) { Warmth *w = st; float sr = w->sr; memset(w, 0, sizeof(*w)); w->sr = sr; }

static void warmth_process(void *st, float *l, float *r, int n, const float *v)
{
    Warmth *w = st;
    /* v: drive, bias, tone, level db */
    float g = 1.f + v[0] * 9.f, comp = 1.f / sqrtf(g);
    float b = v[1] * 0.4f, b0 = soft_clip(b);
    float a = onepole_coef(v[2], w->sr), lvl = db_to_gain(v[3]);
    for (int i = 0; i < n; i++) {
        /* the bias makes it lopsided, like a valve: even harmonics, warmer */
        float yl = (soft_clip(l[i] * g + b) - b0) * comp;
        float yr = (soft_clip(r[i] * g + b) - b0) * comp;
        w->dc_yl = yl - w->dc_xl + 0.999f * w->dc_yl; w->dc_xl = yl;
        w->dc_yr = yr - w->dc_xr + 0.999f * w->dc_yr; w->dc_xr = yr;
        w->lp_l += a * (w->dc_yl - w->lp_l);
        w->lp_r += a * (w->dc_yr - w->lp_r);
        l[i] = w->lp_l * lvl;
        r[i] = w->lp_r * lvl;
    }
}

const FxDef FX_WARMTH = {
    .key = "warmth", .name = "WARMTH", .about = "Gentle tube saturation: round and thick",
    .category = CAT_TEXTURE, .nparams = 4,
    .p = {
        { "DRIVE", 0.f, 1.f, 0.35f, CURVE_LIN, UNIT_PCT },
        { "BIAS",  0.f, 1.f, 0.3f, CURVE_LIN, UNIT_PCT },
        { "TONE",  2000.f, 18000.f, 9000.f, CURVE_EXP, UNIT_HZ },
        { "LEVEL", -12.f, 6.f, 0.f, CURVE_LIN, UNIT_DB },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.03f,
    .create = warmth_create, .destroy = warmth_destroy, .process = warmth_process, .reset = warmth_reset,
};

/* ======================= FUZZ ======================= */
/* A thick, woolly fuzz with its level kept steady however hard it's pushed;
 * BIAS makes it lopsided and sputtery like a starved transistor. */

typedef struct { float sr, hl, hr, a1l, a2l, a1r, a2r; } Fuzz;

static void *fuzz_create(float sr)
{
    Fuzz *f = calloc(1, sizeof(Fuzz));
    if (!f) return NULL;
    f->sr = sr;
    return f;
}
static void fuzz_destroy(void *st) { free(st); }
static void fuzz_reset(void *st) { Fuzz *f = st; float sr = f->sr; memset(f, 0, sizeof(*f)); f->sr = sr; }

static void fuzz_process(void *st, float *l, float *r, int n, const float *v)
{
    Fuzz *f = st;
    /* v: fuzz, tone hz, bias, mix */
    float g = db_to_gain(6.f + 36.f * v[0]);
    float comp = 0.22f / soft_clip(0.22f * g);
    float b = v[2] * 0.7f, b0 = soft_clip(b);
    float hp = onepole_coef(110.f, f->sr), lp = onepole_coef(v[1], f->sr);
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    for (int i = 0; i < n; i++) {
        f->hl += hp * (l[i] - f->hl);
        f->hr += hp * (r[i] - f->hr);
        float yl = (soft_clip((l[i] - f->hl) * g + b) - b0) * comp;
        float yr = (soft_clip((r[i] - f->hr) * g + b) - b0) * comp;
        f->a1l += lp * (yl - f->a1l); f->a2l += lp * (f->a1l - f->a2l);
        f->a1r += lp * (yr - f->a1r); f->a2r += lp * (f->a1r - f->a2r);
        l[i] = l[i] * dry + f->a2l * wet;
        r[i] = r[i] * dry + f->a2r * wet;
    }
}

const FxDef FX_FUZZ = {
    .key = "fuzz", .name = "FUZZ", .about = "Thick, woolly fuzz at a steady level",
    .category = CAT_TEXTURE, .nparams = 4,
    .p = {
        { "FUZZ", 0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
        { "TONE", 500.f, 9000.f, 2500.f, CURVE_EXP, UNIT_HZ },
        { "BIAS", 0.f, 1.f, 0.2f, CURVE_LIN, UNIT_PCT },
        { "MIX",  0.f, 1.f, 1.f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.03f,
    .create = fuzz_create, .destroy = fuzz_destroy, .process = fuzz_process, .reset = fuzz_reset,
};

/* ======================= OCEAN ======================= */
/* Adds a bed of waves rolling in and wind moving through, under your sound.
 * FOLLOW lets the sea rise with your playing and settle when you stop. */

typedef struct {
    float sr;
    float ph[2], per[2];       /* wave phase and this wave's length (s) */
    float pk[2][2];            /* pink-ish noise state */
    Svf wind[2];
    Wander wc, wa;
    float env, fade;
    int fading, hold, cnt;
    Rng rng;
} Ocean;

static void *ocean_create(float sr)
{
    Ocean *o = calloc(1, sizeof(Ocean));
    if (!o) return NULL;
    o->sr = sr;
    rng_seed(&o->rng, 0x0CEA);
    wander_init(&o->wc, 0x3141);
    wander_init(&o->wa, 0x2718);
    o->ph[1] = 0.45f;
    o->per[0] = o->per[1] = 9.f;
    o->fade = 1.f;
    return o;
}
static void ocean_destroy(void *st) { free(st); }
static void ocean_reset(void *st) { Ocean *o = st; o->fade = 1.f; o->fading = 0; o->env = 0; }
static void ocean_bypass(void *st) { Ocean *o = st; o->fading = 1; o->hold = (int)(0.1f * o->sr); }   /* fades away instead of cutting */

static void ocean_process(void *st, float *l, float *r, int n, const float *v)
{
    Ocean *o = st;
    /* v: waves, wind, period s, tone hz, follow */
    float a = onepole_coef(v[3], o->sr), a2 = onepole_coef(v[3] * 0.25f, o->sr);
    float ea = onepole_coef(1.f, o->sr), er = onepole_coef(0.25f, o->sr);
    float fstep = 1.f / (2.f * o->sr);
    for (int i = 0; i < n; i++) {
        float x = fmaxf(fabsf(l[i]), fabsf(r[i]));
        if (o->hold > 0) o->hold--;
        else if (x > 1e-4f) o->fading = 0;   /* switched back on */
        o->fade = clampf(o->fade + (o->fading ? -fstep : fstep), 0.f, 1.f);
        o->env += (x - o->env) * (x > o->env ? ea : er);
        float follow = 1.f - v[4] * (1.f - clampf(o->env * 10.f, 0.f, 1.f));
        if ((o->cnt++ & 31) == 0) {
            float c = v[3] * 0.4f * exp2f(1.2f * wander_step(&o->wc, 32.f * 0.07f / o->sr));
            svf_set(&o->wind[0], c, 0.55f, o->sr);
            svf_set(&o->wind[1], c * 1.12f, 0.55f, o->sr);
        }
        float gust = 0.6f + 0.4f * wander_step(&o->wa, 0.15f / o->sr);
        float out[2];
        for (int ch = 0; ch < 2; ch++) {
            o->ph[ch] += 1.f / (o->per[ch] * o->sr);
            if (o->ph[ch] >= 1.f) { o->ph[ch] -= 1.f; o->per[ch] = v[2] * (0.75f + 0.5f * rng_f(&o->rng)); }
            float p = o->ph[ch];   /* a wave: quick rise as it breaks, long hiss as it draws back */
            float e = p < 0.25f ? sinf(p * 2.f * PI_F) : expf(-(p - 0.25f) * 4.f) * (1.f - p) * 1.33f;
            float w = rng_bi(&o->rng);
            o->pk[ch][0] += a * (w - o->pk[ch][0]);
            o->pk[ch][1] += a2 * (w - o->pk[ch][1]);
            float surf = (o->pk[ch][0] * 0.7f + o->pk[ch][1] * 1.2f) * e * e;
            float bp;
            svf_tick(&o->wind[ch], rng_bi(&o->rng), &bp, NULL);
            out[ch] = (surf * v[0] * 0.45f + bp * v[1] * 0.12f * gust) * follow * o->fade;
        }
        l[i] += out[0];
        r[i] += out[1];
    }
}

const FxDef FX_OCEAN = {
    .key = "ocean", .name = "OCEAN", .about = "A bed of rolling waves and wind under you",
    .category = CAT_TEXTURE, .nparams = 5,
    .p = {
        { "WAVES",  0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
        { "WIND",   0.f, 1.f, 0.3f, CURVE_LIN, UNIT_PCT },
        { "PERIOD", 3.f, 20.f, 9.f, CURVE_EXP, UNIT_SEC },
        { "TONE",   300.f, 6000.f, 1500.f, CURVE_EXP, UNIT_HZ },
        { "FOLLOW", 0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 0.05f,
    .create = ocean_create, .destroy = ocean_destroy, .process = ocean_process, .reset = ocean_reset,
    .bypass = ocean_bypass,
};
