/* Nimbus - modulation: CHORUS and TIDE */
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
