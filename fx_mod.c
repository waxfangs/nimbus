/* Tacklebox - modulation: CHORUS and TIDE */
#include <stdlib.h>
#include "fx.h"
#include "dsp.h"

/* ======================= CHORUS ======================= */
/* Three-voice ensemble chorus with a little vibrato, like old string machines. */

typedef struct {
    float sr;
    Delay dl, dr;
    float ph, vph;
} Chorus;

static void *chorus_create(float sr)
{
    Chorus *c = calloc(1, sizeof(Chorus));
    if (!c) return NULL;
    if (!delay_init(&c->dl, (int)(0.05f * sr)) || !delay_init(&c->dr, (int)(0.05f * sr))) {
        delay_free(&c->dl); delay_free(&c->dr); free(c); return NULL;
    }
    c->sr = sr;
    return c;
}
static void chorus_destroy(void *st) { Chorus *c = st; delay_free(&c->dl); delay_free(&c->dr); free(c); }
static void chorus_reset(void *st) { Chorus *c = st; delay_clear(&c->dl); delay_clear(&c->dr); }

static void chorus_process(void *st, float *l, float *r, int n, const float *v)
{
    Chorus *c = st;
    /* v: rate, depth, spread, mix */
    float inc = v[0] / c->sr, vinc = 5.7f / c->sr;
    float base = 0.007f * c->sr, depth = v[1] * 0.008f * c->sr, vib = v[1] * 0.0003f * c->sr;
    float off_r = v[2] * (0.5f / 3.f);
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    for (int i = 0; i < n; i++) {
        delay_write(&c->dl, l[i]);
        delay_write(&c->dr, r[i]);
        c->ph += inc;   if (c->ph >= 1.f) c->ph -= 1.f;
        c->vph += vinc; if (c->vph >= 1.f) c->vph -= 1.f;
        float vb = sinf(TAU * c->vph) * vib;
        float wl = 0, wr = 0;
        for (int k = 0; k < 3; k++) {
            float pk = c->ph + (float)k / 3.f;
            float ml = 0.5f + 0.5f * sinf(TAU * pk);
            float mr = 0.5f + 0.5f * sinf(TAU * (pk + off_r));
            wl += delay_read_cubic(&c->dl, base + depth * ml + vb);
            wr += delay_read_cubic(&c->dr, base + depth * mr - vb);
        }
        l[i] = l[i] * dry + wl * (wet / 3.f) * 2.f;
        r[i] = r[i] * dry + wr * (wet / 3.f) * 2.f;
    }
}

const FxDef FX_CHORUS = {
    .key = "chorus", .name = "CHORUS", .about = "Lush three-voice ensemble shimmer",
    .category = CAT_MOD, .nparams = 4,
    .p = {
        { "RATE",   0.05f, 4.f, 0.35f, CURVE_EXP, UNIT_HZ },
        { "DEPTH",  0.f,   1.f, 0.5f,  CURVE_LIN, UNIT_PCT },
        { "SPREAD", 0.f,   1.f, 0.8f,  CURVE_LIN, UNIT_PCT },
        { "MIX",    0.f,   1.f, 0.5f,  CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.2f,
    .create = chorus_create, .destroy = chorus_destroy, .process = chorus_process, .reset = chorus_reset,
};

/* ======================= TIDE ======================= */
/* Very slow swells and drifting stereo position. */

static const char *const TIDE_SHAPES[] = { "SINE", "BREATH", "WANDER" };

typedef struct {
    float sr;
    float ph;
    Wander wg, wp;
    float g_s, pan_s;
} Tide;

static void *tide_create(float sr)
{
    Tide *t = calloc(1, sizeof(Tide));
    if (!t) return NULL;
    t->sr = sr;
    t->g_s = 1.f;
    wander_init(&t->wg, 0x7D1E);
    wander_init(&t->wp, 0x5EA);
    return t;
}
static void tide_destroy(void *st) { free(st); }

static void tide_process(void *st, float *l, float *r, int n, const float *v)
{
    Tide *t = st;
    /* v: period s, depth, shape, pan */
    float inc = 1.f / (v[0] * t->sr);
    float depth = v[1], pan_amt = v[3];
    int shape = (int)v[2];
    float smooth = 1.f - expf(-1.f / (0.02f * t->sr));
    for (int i = 0; i < n; i++) {
        t->ph += inc;
        if (t->ph >= 1.f) t->ph -= 1.f;
        float lfo, pan;
        if (shape == 2) {
            lfo = 0.5f + 0.5f * wander_step(&t->wg, inc * 1.5f);
            pan = wander_step(&t->wp, inc);
        } else {
            float p = t->ph;
            if (shape == 1) p = p < 0.4f ? p * 1.25f : 0.5f + (p - 0.4f) * (0.5f / 0.6f);   /* slow in, slower out */
            lfo = 0.5f - 0.5f * cosf(TAU * p);
            pan = sinf(TAU * (t->ph + 0.25f));
        }
        float g = 1.f - depth * (1.f - lfo * lfo * (3.f - 2.f * lfo));
        t->g_s += (g - t->g_s) * smooth;
        t->pan_s += (pan * pan_amt - t->pan_s) * smooth;
        float a = (t->pan_s + 1.f) * (PI_F * 0.25f);
        float gl = cosf(a) * 1.41421356f, gr = sinf(a) * 1.41421356f;
        l[i] *= t->g_s * gl;
        r[i] *= t->g_s * gr;
    }
}

const FxDef FX_TIDE = {
    .key = "tide", .name = "TIDE", .about = "Slow swells that drift across the stereo",
    .category = CAT_MOD, .nparams = 4,
    .p = {
        { "PERIOD", 0.5f, 60.f, 8.f, CURVE_EXP, UNIT_SEC },
        { "DEPTH",  0.f,  1.f,  0.6f, CURVE_LIN, UNIT_PCT },
        { "SHAPE",  0.f,  2.f,  1.f,  CURVE_LIN, UNIT_LABEL, TIDE_SHAPES, 3 },
        { "PAN",    0.f,  1.f,  0.4f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = 0, .load = 0.05f,
    .create = tide_create, .destroy = tide_destroy, .process = tide_process,
};

/* ======================= PHASER ======================= */

static const char *const PHASER_STAGES[] = { "4", "6", "8" };
#define PH_MAX 8

typedef struct {
    float sr;
    float ph;
    float x1[2][PH_MAX], y1[2][PH_MAX];
    float a[2];
    float last[2];
    int count;
} Phaser;

static void *phaser_create(float sr)
{
    Phaser *p = calloc(1, sizeof(Phaser));
    if (!p) return NULL;
    p->sr = sr;
    return p;
}
static void phaser_destroy(void *st) { free(st); }
static void phaser_reset(void *st)
{
    Phaser *p = st;
    memset(p->x1, 0, sizeof(p->x1)); memset(p->y1, 0, sizeof(p->y1));
    p->last[0] = p->last[1] = 0;
}

static void phaser_process(void *st, float *l, float *r, int n, const float *v)
{
    Phaser *p = st;
    /* v: rate, depth, feedback, stages, mix */
    float inc = v[0] / p->sr, depth = v[1], fb = v[2] * 0.9f;
    int stages = 4 + 2 * (int)v[3];
    if (stages > PH_MAX) stages = PH_MAX;
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        p->ph += inc;
        if (p->ph >= 1.f) p->ph -= 1.f;
        if ((p->count++ & 7) == 0)
            for (int c = 0; c < 2; c++) {
                float pos = 0.5f + 0.5f * depth * sinf(TAU * (p->ph + 0.25f * c));
                float fc = 150.f * powf(30.f, pos);
                float t = tanf(PI_F * fc / p->sr);
                p->a[c] = (t - 1.f) / (t + 1.f);
            }
        float *io[2] = { &l[i], &r[i] };
        for (int c = 0; c < 2; c++) {
            float x = *io[c];
            float y = soft_clip(x + fb * p->last[c]);
            for (int s = 0; s < stages; s++) {
                float o = p->a[c] * y + p->x1[c][s] - p->a[c] * p->y1[c][s];
                p->x1[c][s] = y;
                p->y1[c][s] = o;
                y = o;
            }
            p->last[c] = y;
            *io[c] = x * dry + y * wet;
        }
    }
}

const FxDef FX_PHASER = {
    .key = "phaser", .name = "PHASER", .about = "Slow, swirling sweeps through the sound",
    .category = CAT_MOD, .nparams = 5,
    .p = {
        { "RATE",     0.02f, 4.f, 0.15f, CURVE_EXP, UNIT_HZ },
        { "DEPTH",    0.f, 1.f, 0.7f, CURVE_LIN, UNIT_PCT },
        { "FEEDBACK", 0.f, 1.f, 0.45f, CURVE_LIN, UNIT_PCT },
        { "STAGES",   0.f, 2.f, 1.f, CURVE_LIN, UNIT_LABEL, PHASER_STAGES, 3 },
        { "MIX",      0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.15f,
    .create = phaser_create, .destroy = phaser_destroy, .process = phaser_process, .reset = phaser_reset,
};

/* ======================= TREMOLO ======================= */

static const char *const TREM_SHAPES[] = { "SINE", "PULSE", "WANDER" };

typedef struct {
    float sr;
    float ph;
    Wander wl, wr;
    float gl, gr;
} Tremolo;

static void *trem_create(float sr)
{
    Tremolo *t = calloc(1, sizeof(Tremolo));
    if (!t) return NULL;
    t->sr = sr;
    t->gl = t->gr = 1.f;
    wander_init(&t->wl, 0x7E3);
    wander_init(&t->wr, 0x7E4);
    return t;
}
static void trem_destroy(void *st) { free(st); }

static float trem_shape(int shape, float ph)
{
    float s = sinf(TAU * ph);
    if (shape == 1) s = soft_clip(s * 3.f);
    return 0.5f + 0.5f * s;
}

static void trem_process(void *st, float *l, float *r, int n, const float *v)
{
    Tremolo *t = st;
    /* v: rate, depth, shape, stereo */
    float inc = v[0] / t->sr, depth = v[1], off = v[3] * 0.5f;
    int shape = (int)v[2];
    float smooth = onepole_coef(120.f, t->sr);
    for (int i = 0; i < n; i++) {
        t->ph += inc;
        if (t->ph >= 1.f) t->ph -= 1.f;
        float a, b;
        if (shape == 2) {
            a = 0.5f + 0.5f * wander_step(&t->wl, inc * 2.f);
            b = v[3] > 0.01f ? 0.5f + 0.5f * wander_step(&t->wr, inc * 2.f) : a;
        } else {
            a = trem_shape(shape, t->ph);
            b = trem_shape(shape, t->ph + off);
        }
        t->gl += (1.f - depth * (1.f - a) - t->gl) * smooth;
        t->gr += (1.f - depth * (1.f - b) - t->gr) * smooth;
        l[i] *= t->gl;
        r[i] *= t->gr;
    }
}

const FxDef FX_TREMOLO = {
    .key = "tremolo", .name = "TREMOLO", .about = "Pulsing volume, from shimmer to throb",
    .category = CAT_MOD, .nparams = 4,
    .p = {
        { "RATE",   0.1f, 12.f, 4.f, CURVE_EXP, UNIT_HZ },
        { "DEPTH",  0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
        { "SHAPE",  0.f, 2.f, 0.f, CURVE_LIN, UNIT_LABEL, TREM_SHAPES, 3 },
        { "STEREO", 0.f, 1.f, 0.3f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.05f,
    .create = trem_create, .destroy = trem_destroy, .process = trem_process,
};

/* ======================= FLANGER ======================= */

typedef struct {
    float sr;
    Delay dl, dr;
    float ph, fl, fr;
} Flanger;

static void *flanger_create(float sr)
{
    Flanger *f = calloc(1, sizeof(Flanger));
    if (!f) return NULL;
    if (!delay_init(&f->dl, (int)(0.02f * sr)) || !delay_init(&f->dr, (int)(0.02f * sr))) {
        delay_free(&f->dl); delay_free(&f->dr); free(f); return NULL;
    }
    f->sr = sr;
    return f;
}
static void flanger_destroy(void *st) { Flanger *f = st; delay_free(&f->dl); delay_free(&f->dr); free(f); }
static void flanger_reset(void *st) { Flanger *f = st; delay_clear(&f->dl); delay_clear(&f->dr); f->fl = f->fr = 0; }

static void flanger_process(void *st, float *l, float *r, int n, const float *v)
{
    Flanger *f = st;
    /* v: rate, depth, feedback (-0.9..0.9), mix */
    float inc = v[0] / f->sr;
    float lo = 0.0003f * f->sr, span = v[1] * 0.0075f * f->sr;
    float fb = v[2];
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    for (int i = 0; i < n; i++) {
        f->ph += inc;
        if (f->ph >= 1.f) f->ph -= 1.f;
        float ml = 0.5f - 0.5f * cosf(TAU * f->ph), mr = 0.5f - 0.5f * cosf(TAU * (f->ph + 0.25f));
        float yl = delay_read_cubic(&f->dl, 2.f + lo + span * ml * ml);
        float yr = delay_read_cubic(&f->dr, 2.f + lo + span * mr * mr);
        delay_write(&f->dl, soft_clip(l[i] + fb * yl));
        delay_write(&f->dr, soft_clip(r[i] + fb * yr));
        l[i] = l[i] * dry + yl * wet * 0.8f;
        r[i] = r[i] * dry + yr * wet * 0.8f;
    }
}

const FxDef FX_FLANGER = {
    .key = "flanger", .name = "FLANGER", .about = "Jet-plane whoosh and metallic sweeps",
    .category = CAT_MOD, .nparams = 4,
    .p = {
        { "RATE",     0.02f, 3.f, 0.12f, CURVE_EXP, UNIT_HZ },
        { "DEPTH",    0.f, 1.f, 0.7f, CURVE_LIN, UNIT_PCT },
        { "FEEDBACK", -0.9f, 0.9f, 0.5f, CURVE_LIN, UNIT_PCT },
        { "MIX",      0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.1f,
    .create = flanger_create, .destroy = flanger_destroy, .process = flanger_process, .reset = flanger_reset,
};

/* ======================= VIBRATO ======================= */

static const char *const VIB_SHAPES[] = { "SINE", "WANDER" };

typedef struct {
    float sr;
    Delay dl, dr;
    float ph;
    Wander wl, wr;
} Vibrato;

static void *vib_create(float sr)
{
    Vibrato *v = calloc(1, sizeof(Vibrato));
    if (!v) return NULL;
    if (!delay_init(&v->dl, (int)(0.03f * sr)) || !delay_init(&v->dr, (int)(0.03f * sr))) {
        delay_free(&v->dl); delay_free(&v->dr); free(v); return NULL;
    }
    v->sr = sr;
    wander_init(&v->wl, 0xB1B);
    wander_init(&v->wr, 0xB1C);
    return v;
}
static void vib_destroy(void *st) { Vibrato *v = st; delay_free(&v->dl); delay_free(&v->dr); free(v); }
static void vib_reset(void *st) { Vibrato *v = st; delay_clear(&v->dl); delay_clear(&v->dr); }

static void vib_process(void *st, float *l, float *r, int n, const float *p)
{
    Vibrato *v = st;
    /* p: rate, depth, shape, stereo */
    float inc = p[0] / v->sr;
    float base = 0.009f * v->sr, depth = p[1] * 0.006f * v->sr;
    int shape = (int)p[2];
    float off = p[3] * 0.5f;
    for (int i = 0; i < n; i++) {
        delay_write(&v->dl, l[i]);
        delay_write(&v->dr, r[i]);
        v->ph += inc;
        if (v->ph >= 1.f) v->ph -= 1.f;
        float a, b;
        if (shape == 1) {
            a = wander_step(&v->wl, inc * 2.f);
            b = p[3] > 0.01f ? wander_step(&v->wr, inc * 2.f) : a;
        } else {
            a = sinf(TAU * v->ph);
            b = sinf(TAU * (v->ph + off));
        }
        l[i] = delay_read_cubic(&v->dl, base + depth * a);
        r[i] = delay_read_cubic(&v->dr, base + depth * b);
    }
}

const FxDef FX_VIBRATO = {
    .key = "vibrato", .name = "VIBRATO", .about = "Wavering pitch, from gentle to seasick",
    .category = CAT_MOD, .nparams = 4,
    .p = {
        { "RATE",   0.1f, 10.f, 4.5f, CURVE_EXP, UNIT_HZ },
        { "DEPTH",  0.f, 1.f, 0.3f, CURVE_LIN, UNIT_PCT },
        { "SHAPE",  0.f, 1.f, 0.f, CURVE_LIN, UNIT_LABEL, VIB_SHAPES, 2 },
        { "STEREO", 0.f, 1.f, 0.3f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.08f,
    .create = vib_create, .destroy = vib_destroy, .process = vib_process, .reset = vib_reset,
};

/* ======================= ROTARY ======================= */
/* A spinning organ speaker: a horn for the highs and a drum for the lows,
 * each whirling at its own speed, speeding up and slowing down with weight. */

static const char *const ROT_SPEEDS[] = { "SLOW", "FAST" };

typedef struct {
    float sr;
    Delay hl, hr, dl, dr;
    float xo_l, xo_r;          /* crossover lowpass */
    float h_ph, d_ph, h_hz, d_hz;
} Rotary;

static void *rot_create(float sr)
{
    Rotary *r = calloc(1, sizeof(Rotary));
    if (!r) return NULL;
    int n = (int)(0.01f * sr);
    if (!delay_init(&r->hl, n) || !delay_init(&r->hr, n) || !delay_init(&r->dl, n) || !delay_init(&r->dr, n)) {
        delay_free(&r->hl); delay_free(&r->hr); delay_free(&r->dl); delay_free(&r->dr); free(r); return NULL;
    }
    r->sr = sr;
    r->h_hz = 0.8f; r->d_hz = 0.67f;
    r->d_ph = 0.3f;
    return r;
}
static void rot_destroy(void *st) { Rotary *r = st; delay_free(&r->hl); delay_free(&r->hr); delay_free(&r->dl); delay_free(&r->dr); free(r); }
static void rot_reset(void *st)
{
    Rotary *r = st;
    delay_clear(&r->hl); delay_clear(&r->hr); delay_clear(&r->dl); delay_clear(&r->dr);
    r->xo_l = r->xo_r = 0;
}

static void rot_process(void *st, float *l, float *r_, int n, const float *v)
{
    Rotary *r = st;
    /* v: speed, ramp s, depth, mix */
    int fast = (int)v[0] == 1;
    float ht = fast ? 6.7f : 0.8f, dt = fast ? 5.8f : 0.67f;
    float hk = 1.f - expf(-1.f / (v[1] * r->sr)), dk = 1.f - expf(-1.f / (v[1] * 1.6f * r->sr));
    float depth = v[2], a = onepole_coef(800.f, r->sr);
    float hd = 0.0006f * r->sr * depth, dd = 0.0003f * r->sr * depth;
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    for (int i = 0; i < n; i++) {
        r->h_hz += (ht - r->h_hz) * hk;
        r->d_hz += (dt - r->d_hz) * dk;
        r->h_ph += r->h_hz / r->sr; if (r->h_ph >= 1.f) r->h_ph -= 1.f;
        r->d_ph += r->d_hz / r->sr; if (r->d_ph >= 1.f) r->d_ph -= 1.f;
        float x = (l[i] + r_[i]) * 0.5f;
        r->xo_l += a * (x - r->xo_l);
        float lo = r->xo_l, hi = x - lo;
        delay_write(&r->hl, hi); delay_write(&r->hr, hi);
        delay_write(&r->dl, lo); delay_write(&r->dr, lo);
        float hs = sinf(TAU * r->h_ph), hc = cosf(TAU * r->h_ph);
        float ds = sinf(TAU * r->d_ph), dc = cosf(TAU * r->d_ph);
        /* each rotor: pitch wobble (moving toward/away), loudness and side-to-side */
        float h_l = delay_read(&r->hl, 2.f + hd * (1.f + hc)) * (1.f + 0.6f * depth * hs);
        float h_r = delay_read(&r->hr, 2.f + hd * (1.f - hc)) * (1.f - 0.6f * depth * hs);
        float d_l = delay_read(&r->dl, 2.f + dd * (1.f + dc)) * (1.f + 0.35f * depth * ds);
        float d_r = delay_read(&r->dr, 2.f + dd * (1.f - dc)) * (1.f - 0.35f * depth * ds);
        l[i] = l[i] * dry + (h_l + d_l) * wet;
        r_[i] = r_[i] * dry + (h_r + d_r) * wet;
    }
}

const FxDef FX_ROTARY = {
    .key = "rotary", .name = "ROTARY", .about = "A spinning organ-speaker swirl",
    .category = CAT_MOD, .nparams = 4,
    .p = {
        { "SPEED", 0.f, 1.f, 0.f, CURVE_LIN, UNIT_LABEL, ROT_SPEEDS, 2 },
        { "RAMP",  0.2f, 5.f, 1.5f, CURVE_EXP, UNIT_SEC },
        { "DEPTH", 0.f, 1.f, 0.7f, CURVE_LIN, UNIT_PCT },
        { "MIX",   0.f, 1.f, 1.f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.1f,
    .create = rot_create, .destroy = rot_destroy, .process = rot_process, .reset = rot_reset,
};
