/* Tacklebox - dynamics: SWELL */
#include <stdlib.h>
#include "fx.h"
#include "dsp.h"

/* ======================= SWELL ======================= */
/* Takes the attack off every new note so it fades in, like a bowed string or
 * a volume pedal rolled up by hand. */

typedef struct {
    float sr;
    float env_f, env_s;
    float g;            /* 0..1 position of the fade-in */
    int falling;
    int holdoff;
} Swell;

static void *swell_create(float sr)
{
    Swell *s = calloc(1, sizeof(Swell));
    if (!s) return NULL;
    s->sr = sr;
    return s;
}
static void swell_destroy(void *st) { free(st); }
static void swell_reset(void *st) { Swell *s = st; s->env_f = s->env_s = s->g = 0; s->falling = 0; }

static void swell_process(void *st, float *l, float *r, int n, const float *v)
{
    Swell *s = st;
    /* v: attack s, sense, depth */
    float sr = s->sr;
    float up = 1.f / (v[0] * sr), down = 1.f / (0.004f * sr);
    float ratio = 4.f - 2.2f * v[1], depth = v[2];
    float fa = onepole_coef(1000.f, sr), fr = onepole_coef(30.f, sr), sl = onepole_coef(1.5f, sr);
    int hold = (int)(0.3f * sr);
    for (int i = 0; i < n; i++) {
        float x = fmaxf(fabsf(l[i]), fabsf(r[i]));
        s->env_f += (x - s->env_f) * (x > s->env_f ? fa : fr);
        s->env_s += (s->env_f - s->env_s) * sl;
        if (s->holdoff > 0) s->holdoff--;
        if (s->env_f < 0.002f && !s->falling) s->g = 0.f;   /* silence: the next note will swell */
        else if (s->holdoff == 0 && s->env_f > 0.01f && s->env_f > s->env_s * ratio) {
            s->falling = 1;           /* a new note: duck quickly, then swell */
            s->holdoff = hold;
        }
        if (s->falling) { s->g -= down; if (s->g <= 0.f) { s->g = 0.f; s->falling = 0; } }
        else if (s->g < 1.f) { s->g += up; if (s->g > 1.f) s->g = 1.f; }
        float shaped = s->g * s->g * (3.f - 2.f * s->g);
        float gain = 1.f - depth * (1.f - shaped);
        l[i] *= gain;
        r[i] *= gain;
    }
}

const FxDef FX_SWELL = {
    .key = "swell", .name = "SWELL", .about = "Every note fades in like a bowed string",
    .category = CAT_DYNAMICS, .nparams = 3,
    .p = {
        { "ATTACK", 0.05f, 6.f, 1.2f, CURVE_EXP, UNIT_SEC },
        { "SENSE",  0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
        { "DEPTH",  0.f, 1.f, 1.f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.03f,
    .create = swell_create, .destroy = swell_destroy, .process = swell_process, .reset = swell_reset,
};

/* ======================= COMPRESSOR ======================= */
/* Evens out the level: quiet parts come up, loud parts are held back, for
 * smooth sustained pads. MIX below 100% blends in the uncompressed sound. */

typedef struct { float sr, det, gr; } Comp;

static void *comp_create(float sr)
{
    Comp *c = calloc(1, sizeof(Comp));
    if (!c) return NULL;
    c->sr = sr;
    return c;
}
static void comp_destroy(void *st) { free(st); }
static void comp_reset(void *st) { Comp *c = st; c->det = c->gr = 0; }

static void comp_process(void *st, float *l, float *r, int n, const float *v)
{
    Comp *c = st;
    /* v: threshold db, ratio, attack ms, release ms, makeup db, mix */
    float thr = v[0], slope = 1.f - 1.f / v[1], knee = 6.f;
    float at = 1.f - expf(-1.f / (v[2] * 0.001f * c->sr));
    float rt = 1.f - expf(-1.f / (v[3] * 0.001f * c->sr));
    float det_rel = 1.f - expf(-1.f / (0.03f * c->sr));
    float makeup = db_to_gain(v[4]);
    float dry, wet;
    mix_gains(v[5], &dry, &wet);
    for (int i = 0; i < n; i++) {
        float x = fmaxf(fabsf(l[i]), fabsf(r[i]));
        c->det = x > c->det ? x : c->det + (x - c->det) * det_rel;
        float db = 20.f * log10f(c->det + 1e-6f);
        float over = db - thr, want;
        if (over <= -knee * 0.5f) want = 0.f;
        else if (over >= knee * 0.5f) want = over * slope;
        else { float t = over + knee * 0.5f; want = slope * t * t / (2.f * knee); }
        c->gr += (want - c->gr) * (want > c->gr ? at : rt);
        float g = db_to_gain(-c->gr) * makeup;
        l[i] = l[i] * dry + soft_clip(l[i] * g) * wet;   /* never louder than full scale */
        r[i] = r[i] * dry + soft_clip(r[i] * g) * wet;
    }
}

const FxDef FX_COMPRESSOR = {
    .key = "compressor", .name = "COMPRESSOR", .about = "Evens out the level for smooth pads",
    .category = CAT_DYNAMICS, .nparams = 6,
    .p = {
        { "THRESH",  -40.f, 0.f, -20.f, CURVE_LIN, UNIT_DB },
        { "RATIO",   1.f, 20.f, 4.f, CURVE_EXP, UNIT_RATIO },
        { "ATTACK",  1.f, 100.f, 15.f, CURVE_EXP, UNIT_MS },
        { "RELEASE", 30.f, 2000.f, 250.f, CURVE_EXP, UNIT_MS },
        { "MAKEUP",  0.f, 12.f, 6.f, CURVE_LIN, UNIT_DB },
        { "MIX",     0.f, 1.f, 1.f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.06f,
    .create = comp_create, .destroy = comp_destroy, .process = comp_process, .reset = comp_reset,
};

/* ======================= GATE ======================= */
/* Silences the hiss between notes and opens smoothly when you play. Put it
 * first in the chain so reverbs and delays aren't fed the noise. */

typedef struct { float sr, env, g; int open, hold; } Gate;

static void *gate_create(float sr)
{
    Gate *g = calloc(1, sizeof(Gate));
    if (!g) return NULL;
    g->sr = sr;
    return g;
}
static void gate_destroy(void *st) { free(st); }
static void gate_reset(void *st) { Gate *g = st; g->env = 0; g->g = 0; g->open = 0; g->hold = 0; }

static void gate_process(void *st, float *l, float *r, int n, const float *v)
{
    Gate *g = st;
    /* v: threshold db, release ms, range db */
    float open_at = db_to_gain(v[0]), close_at = db_to_gain(v[0] - 4.f);   /* a little hysteresis */
    float floor_g = db_to_gain(v[2]);
    float ea = onepole_coef(1000.f, g->sr), er = onepole_coef(25.f, g->sr);
    float up = onepole_coef(400.f, g->sr);                       /* opens in a couple of ms */
    float down = 1.f - expf(-1.f / (v[1] * 0.001f * g->sr));     /* closes over RELEASE */
    int hold = (int)(0.05f * g->sr);
    for (int i = 0; i < n; i++) {
        float x = fmaxf(fabsf(l[i]), fabsf(r[i]));
        g->env += (x - g->env) * (x > g->env ? ea : er);
        if (g->env > open_at) { g->open = 1; g->hold = hold; }
        else if (g->env < close_at) { if (g->hold > 0) g->hold--; else g->open = 0; }
        float target = g->open ? 1.f : floor_g;
        g->g += (target - g->g) * (target > g->g ? up : down);
        l[i] *= g->g;
        r[i] *= g->g;
    }
}

const FxDef FX_GATE = {
    .key = "gate", .name = "GATE", .about = "Silences hiss between notes; put it first",
    .category = CAT_DYNAMICS, .nparams = 3,
    .p = {
        { "THRESH",  -75.f, -20.f, -55.f, CURVE_LIN, UNIT_DB },
        { "RELEASE", 20.f, 2000.f, 300.f, CURVE_EXP, UNIT_MS },
        { "RANGE",   -80.f, 0.f, -40.f, CURVE_LIN, UNIT_DB },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.03f,
    .create = gate_create, .destroy = gate_destroy, .process = gate_process, .reset = gate_reset,
};
