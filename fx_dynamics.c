/* Tacklebox - dynamics: SWELL, COMPRESSOR, GATE, BREATH, SOFTEN, LIMITER */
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

/* ======================= BREATH ======================= */
/* The sound slowly breathes in and out - or, with SHAPE turned up, pumps like
 * a sidechained pad ducking under a kick drum that isn't there. */

typedef struct { float sr, ph; } Breath;

static void *breath_create(float sr)
{
    Breath *b = calloc(1, sizeof(Breath));
    if (!b) return NULL;
    b->sr = sr;
    return b;
}
static void breath_destroy(void *st) { free(st); }

static inline float breath_curve(float ph, float shape)
{
    ph -= floorf(ph);
    float smooth = 0.5f - 0.5f * cosf(TAU * ph);                                   /* 0 at the top, 1 at the dip */
    float pump = ph < 0.04f ? ph / 0.04f : expf(-(ph - 0.04f) * 6.f);              /* sudden dip, slow recovery */
    return smooth + (pump - smooth) * shape;
}

static void breath_process(void *st, float *l, float *r, int n, const float *v)
{
    Breath *b = st;
    /* v: time s, depth, shape, width */
    float inc = 1.f / (v[0] * b->sr), depth = v[1], shape = v[2], off = v[3] * 0.5f;
    for (int i = 0; i < n; i++) {
        b->ph += inc;
        if (b->ph >= 1.f) b->ph -= 1.f;
        l[i] *= 1.f - depth * breath_curve(b->ph, shape);
        r[i] *= 1.f - depth * breath_curve(b->ph + off, shape);
    }
}

const FxDef FX_BREATH = {
    .key = "breath", .name = "BREATH", .about = "Slowly breathes in and out, or pumps",
    .category = CAT_DYNAMICS, .nparams = 4,
    .p = {
        { "TIME",  0.25f, 20.f, 4.f, CURVE_EXP, UNIT_SEC },
        { "DEPTH", 0.f, 1.f, 0.6f, CURVE_LIN, UNIT_PCT },
        { "SHAPE", 0.f, 1.f, 0.f, CURVE_LIN, UNIT_PCT },
        { "WIDTH", 0.f, 1.f, 0.2f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = 0, .load = 0.02f,
    .create = breath_create, .destroy = breath_destroy, .process = breath_process,
};

/* ======================= SOFTEN ======================= */
/* Rounds off the attack of every note - quieter and duller for a moment -
 * so plucky sounds turn into soft, padded ones. */

typedef struct { float sr, ms, db_s, g, lpl, lpr; } Soften;

static void *soften_create(float sr)
{
    Soften *s = calloc(1, sizeof(Soften));
    if (!s) return NULL;
    s->sr = sr;
    s->g = 1.f;
    s->db_s = -80.f;
    return s;
}
static void soften_destroy(void *st) { free(st); }
static void soften_reset(void *st) { Soften *s = st; s->ms = s->lpl = s->lpr = 0; s->db_s = -80.f; s->g = 1.f; }

static void soften_process(void *st, float *l, float *r, int n, const float *v)
{
    Soften *s = st;
    /* v: amount, speed ms, dull */
    float em = onepole_coef(16.f, s->sr);                              /* ~10 ms loudness */
    float catch_up = 1.f - expf(-1.f / (v[1] * 0.001f * s->sr));
    float gs = onepole_coef(300.f, s->sr);
    float bright = onepole_coef(16000.f, s->sr), dark = onepole_coef(1200.f, s->sr);
    for (int i = 0; i < n; i++) {
        float x = 0.5f * (l[i] * l[i] + r[i] * r[i]);
        s->ms += (x - s->ms) * em;
        float db = 10.f * log10f(s->ms + 1e-8f);
        if (db < s->db_s) s->db_s = db;                                  /* follows a fall at once */
        else s->db_s += (db - s->db_s) * catch_up;                       /* and a rise only slowly */
        float t = clampf((db - s->db_s - 3.f) / 12.f, 0.f, 1.f);         /* how sudden this rise is */
        float want = 1.f - v[0] * 0.9f * t;
        s->g += (want - s->g) * gs;
        float a = bright + (dark - bright) * clampf((1.f - s->g) * 2.5f * v[2], 0.f, 1.f);
        s->lpl += a * (l[i] - s->lpl);
        s->lpr += a * (r[i] - s->lpr);
        l[i] = s->lpl * s->g;
        r[i] = s->lpr * s->g;
    }
}

const FxDef FX_SOFTEN = {
    .key = "soften", .name = "SOFTEN", .about = "Rounds off attacks so plucks turn to pads",
    .category = CAT_DYNAMICS, .nparams = 3,
    .p = {
        { "AMOUNT", 0.f, 1.f, 0.6f, CURVE_LIN, UNIT_PCT },
        { "SPEED",  5.f, 300.f, 60.f, CURVE_EXP, UNIT_MS },
        { "DULL",   0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.03f,
    .create = soften_create, .destroy = soften_destroy, .process = soften_process, .reset = soften_reset,
};

/* ======================= LIMITER ======================= */
/* A safety ceiling: it looks a moment ahead and turns peaks down before they
 * arrive, so nothing goes over. DRIVE pushes the sound up into it. */

#define LIM_LEN 128
typedef struct { float sr, bl[LIM_LEN], br[LIM_LEN]; int w, hold; float peak, g; } Limiter;

static void *lim_create(float sr)
{
    Limiter *m = calloc(1, sizeof(Limiter));
    if (!m) return NULL;
    m->sr = sr;
    m->g = 1.f;
    return m;
}
static void lim_destroy(void *st) { free(st); }
static void lim_reset(void *st) { Limiter *m = st; memset(m->bl, 0, sizeof(m->bl)); memset(m->br, 0, sizeof(m->br)); m->peak = 0; m->g = 1.f; m->hold = 0; }

static void lim_process(void *st, float *l, float *r, int n, const float *v)
{
    Limiter *m = st;
    /* v: drive db, ceiling db, release ms */
    int la = (int)(0.0015f * m->sr);
    if (la > LIM_LEN - 1) la = LIM_LEN - 1;
    float drive = db_to_gain(v[0]), c = db_to_gain(v[1]);
    float att = 1.f - expf(-3.f / (float)la), rel = 1.f - expf(-1.f / (v[2] * 0.001f * m->sr));
    float pdec = expf(-1.f / (0.01f * m->sr));
    for (int i = 0; i < n; i++) {
        float xl = l[i] * drive, xr = r[i] * drive;
        float x = fmaxf(fabsf(xl), fabsf(xr));
        if (x >= m->peak) { m->peak = x; m->hold = la; }
        else if (m->hold > 0) m->hold--;
        else m->peak *= pdec;
        float want = m->peak > c ? c / m->peak : 1.f;
        m->g += (want - m->g) * (want < m->g ? att : rel);
        m->bl[m->w] = xl; m->br[m->w] = xr;
        int rd = (m->w - la) & (LIM_LEN - 1);
        m->w = (m->w + 1) & (LIM_LEN - 1);
        l[i] = clampf(m->bl[rd] * m->g, -c, c);
        r[i] = clampf(m->br[rd] * m->g, -c, c);
    }
}

const FxDef FX_LIMITER = {
    .key = "limiter", .name = "LIMITER", .about = "A ceiling nothing goes over; DRIVE pushes up",
    .category = CAT_DYNAMICS, .nparams = 3,
    .p = {
        { "DRIVE",   0.f, 18.f, 0.f, CURVE_LIN, UNIT_DB },
        { "CEILING", -12.f, 0.f, -1.f, CURVE_LIN, UNIT_DB },
        { "RELEASE", 20.f, 1000.f, 150.f, CURVE_EXP, UNIT_MS },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.03f,
    .create = lim_create, .destroy = lim_destroy, .process = lim_process, .reset = lim_reset,
};
