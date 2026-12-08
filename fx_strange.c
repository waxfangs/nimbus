/* Tacklebox - strange: FREEZE, RESONATOR, GRAINS, RING MOD, DOPPLER, STUTTER, HARMONY, SUB OCTAVE, MEMORY, WHALE, DRONE BED */
#include <stdlib.h>
#include "fx.h"
#include "dsp.h"

/* ======================= FREEZE ======================= */
/* Press X to catch the last two seconds and hold them forever as a slowly
 * shifting cloud of overlapping grains. Press X again to let it fade away. */

#define FZ_GRAINS 8

typedef struct { int on; float start, inc, age, len, gl, gr; } Grain;

typedef struct {
    float sr;
    Delay ring_l, ring_r;
    float *frz_l, *frz_r;
    int frz_len;
    volatile int held;
    int want_toggle;
    float env;
    int to_next;
    Grain g[FZ_GRAINS];
    Rng rng;
} Freeze;

static void *freeze_create(float sr)
{
    Freeze *f = calloc(1, sizeof(Freeze));
    if (!f) return NULL;
    f->sr = sr;
    f->frz_len = (int)(2.f * sr);
    f->frz_l = calloc((size_t)f->frz_len, sizeof(float));
    f->frz_r = calloc((size_t)f->frz_len, sizeof(float));
    int ok = f->frz_l && f->frz_r
          && delay_init(&f->ring_l, f->frz_len + 16) && delay_init(&f->ring_r, f->frz_len + 16);
    if (!ok) {
        free(f->frz_l); free(f->frz_r);
        delay_free(&f->ring_l); delay_free(&f->ring_r);
        free(f); return NULL;
    }
    rng_seed(&f->rng, 0xF2EE2E);
    return f;
}

static void freeze_destroy(void *st)
{
    Freeze *f = st;
    free(f->frz_l); free(f->frz_r);
    delay_free(&f->ring_l); delay_free(&f->ring_r);
    free(f);
}

static void freeze_reset(void *st)
{
    Freeze *f = st;
    delay_clear(&f->ring_l); delay_clear(&f->ring_r);
    f->held = 0; f->env = 0;
    for (int i = 0; i < FZ_GRAINS; i++) f->g[i].on = 0;
}

static void freeze_act(void *st)
{
    Freeze *f = st;
    if (!f->held) {
        for (int k = 0; k < f->frz_len; k++) {   /* oldest first */
            f->frz_l[k] = delay_tap(&f->ring_l, f->frz_len - k);
            f->frz_r[k] = delay_tap(&f->ring_r, f->frz_len - k);
        }
        f->held = 1;
        f->to_next = 0;
    } else f->held = 0;
}

static void freeze_bypass(void *st) { ((Freeze *)st)->held = 0; }
static int  freeze_active(void *st) { return ((Freeze *)st)->held; }

static void spawn(Freeze *f, float len, float drift_cents)
{
    for (int i = 0; i < FZ_GRAINS; i++) {
        Grain *g = &f->g[i];
        if (g->on) continue;
        g->inc = exp2f(drift_cents / 1200.f * rng_bi(&f->rng));
        float span = (float)f->frz_len - len * g->inc - 8.f;
        /* favour the most recent part of the capture: it is what you just heard */
        float u = rng_f(&f->rng);
        g->start = clampf(span * (1.f - u * u), 0.f, span);
        g->len = len;
        g->age = 0;
        float s = rng_bi(&f->rng) * 0.6f;
        g->gl = 1.f - (s > 0 ? s : 0);
        g->gr = 1.f - (s < 0 ? -s : 0);
        g->on = 1;
        return;
    }
}

static void freeze_process(void *st, float *l, float *r, int n, const float *v)
{
    Freeze *f = st;
    /* v: grain ms, drift cents, level, dry, fade s */
    float len = v[0] * f->sr / 1000.f;
    int hop = (int)(len / 4.f);
    if (hop < 1) hop = 1;
    float level = v[2] * 0.5f, dry = v[3];
    float step = 1.f / (v[4] * f->sr);
    for (int i = 0; i < n; i++) {
        delay_write(&f->ring_l, l[i]);
        delay_write(&f->ring_r, r[i]);
        float target = f->held ? 1.f : 0.f;
        if (f->env < target) { f->env += step; if (f->env > target) f->env = target; }
        else if (f->env > target) { f->env -= step; if (f->env < target) f->env = target; }
        float gl = 0, gr = 0;
        if (f->env > 0.f) {
            if (--f->to_next <= 0) { spawn(f, len, v[1]); f->to_next = hop; }
            for (int k = 0; k < FZ_GRAINS; k++) {
                Grain *g = &f->g[k];
                if (!g->on) continue;
                float w = 0.5f - 0.5f * cosf(TAU * g->age / g->len);
                float pos = g->start + g->age * g->inc;   /* never accumulated: no drift */
                int ip = (int)pos;
                float fr = pos - (float)ip;
                float xl = f->frz_l[ip] + (f->frz_l[ip + 1] - f->frz_l[ip]) * fr;
                float xr = f->frz_r[ip] + (f->frz_r[ip + 1] - f->frz_r[ip]) * fr;
                gl += xl * w * g->gl;
                gr += xr * w * g->gr;
                g->age += 1.f;
                if (g->age >= g->len) g->on = 0;
            }
        } else {
            for (int k = 0; k < FZ_GRAINS; k++) f->g[k].on = 0;
        }
        float e = f->env * f->env * (3.f - 2.f * f->env) * level;
        l[i] = l[i] * dry + gl * e;
        r[i] = r[i] * dry + gr * e;
    }
}

const FxDef FX_FREEZE = {
    .key = "freeze", .name = "FREEZE", .about = "X catches the sound and holds it forever",
    .category = CAT_STRANGE, .nparams = 5,
    .p = {
        { "GRAIN", 60.f, 900.f, 320.f, CURVE_EXP, UNIT_MS },
        { "DRIFT", 0.f,  50.f,  8.f,   CURVE_LIN, UNIT_CENTS },
        { "LEVEL", 0.f,  1.5f,  1.f,   CURVE_LIN, UNIT_PCT },
        { "DRY",   0.f,  1.f,   1.f,   CURVE_LIN, UNIT_PCT },
        { "FADE",  0.05f, 10.f, 1.5f,  CURVE_EXP, UNIT_SEC },
    },
    .has_tail = 1, .tap_param = -1, .action = "FREEZE", .load = 0.25f,
    .create = freeze_create, .destroy = freeze_destroy, .process = freeze_process, .reset = freeze_reset,
    .act = freeze_act, .bypass = freeze_bypass, .active = freeze_active,
};

/* ======================= RESONATOR ======================= */
/* Four tuned strings, played by whatever comes in. */

#define RS_N 4
static const char *const NOTES[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
static const char *const OCTAVES[] = { "LOW", "MIDDLE", "HIGH" };
static const char *const CHORDS[] = { "DRONE", "OCTAVES", "FIFTHS", "SUS", "MINOR", "MAJOR", "CLUSTER" };
static const float CHORD_ST[7][RS_N] = {
    { 0.f, 0.12f, 7.f, 12.f },     /* drone: root, a beating twin, fifth, octave */
    { 0.f, 12.f, 24.f, 36.f },
    { 0.f, 7.f, 14.f, 21.f },
    { 0.f, 7.f, 14.f, 17.f },
    { 0.f, 7.f, 15.f, 22.f },
    { 0.f, 7.f, 16.f, 23.f },
    { 12.f, 14.f, 15.f, 19.f },
};
static const float RS_PAN[RS_N] = { -0.15f, 0.15f, -0.7f, 0.7f };

typedef struct {
    float sr;
    Delay d[RS_N];
    float len_s[RS_N], lp[RS_N];
} Resonator;

static void *res_create(float sr)
{
    Resonator *s = calloc(1, sizeof(Resonator));
    if (!s) return NULL;
    s->sr = sr;
    int ok = 1;
    for (int i = 0; i < RS_N; i++) { ok &= delay_init(&s->d[i], (int)(sr / 30.f) + 8); s->len_s[i] = -1; }
    if (!ok) { for (int i = 0; i < RS_N; i++) delay_free(&s->d[i]); free(s); return NULL; }
    return s;
}
static void res_destroy(void *st) { Resonator *s = st; for (int i = 0; i < RS_N; i++) delay_free(&s->d[i]); free(s); }
static void res_reset(void *st) { Resonator *s = st; for (int i = 0; i < RS_N; i++) { delay_clear(&s->d[i]); s->lp[i] = 0; } }

static void res_process(void *st, float *l, float *r, int n, const float *v)
{
    Resonator *s = st;
    /* v: note, octave, chord, decay, tone, mix */
    int note = (int)v[0], oct = (int)v[1], chord = (int)v[2];
    if (chord < 0 || chord > 6) chord = 0;
    float root = 36.f + 12.f * (float)oct + (float)note;
    float len[RS_N], g[RS_N], in_k[RS_N];
    float damp = onepole_coef(v[4], s->sr);
    float maxlen = (float)delay_size(&s->d[0]) - 4.f;
    for (int i = 0; i < RS_N; i++) {
        float hz = 440.f * exp2f((root + CHORD_ST[chord][i] - 69.f) / 12.f);
        len[i] = clampf(s->sr / hz, 4.f, maxlen);
        if (s->len_s[i] < 0) s->len_s[i] = len[i];
        g[i] = t60_gain(len[i], v[3], s->sr);
        in_k[i] = powf(1.f - g[i] * g[i], 0.3f) * 0.35f;
    }
    float dry, wet;
    mix_gains(v[5], &dry, &wet);
    for (int j = 0; j < n; j++) {
        float x = (l[j] + r[j]) * 0.5f;
        float ol = 0, orr = 0;
        for (int i = 0; i < RS_N; i++) {
            s->len_s[i] += (len[i] - s->len_s[i]) * 0.002f;
            float y = delay_read(&s->d[i], s->len_s[i]);
            s->lp[i] += damp * (y - s->lp[i]);
            delay_write(&s->d[i], x * in_k[i] + s->lp[i] * g[i]);
            ol += y * (1.f - RS_PAN[i]);
            orr += y * (1.f + RS_PAN[i]);
        }
        l[j] = l[j] * dry + soft_clip(ol * 0.5f) * wet;
        r[j] = r[j] * dry + soft_clip(orr * 0.5f) * wet;
    }
}

const FxDef FX_RESONATOR = {
    .key = "resonator", .name = "RESONATOR", .about = "Four tuned strings ring with your sound",
    .category = CAT_STRANGE, .nparams = 6,
    .p = {
        { "NOTE",   0.f, 11.f, 0.f, CURVE_LIN, UNIT_LABEL, NOTES, 12 },
        { "OCTAVE", 0.f, 2.f,  1.f, CURVE_LIN, UNIT_LABEL, OCTAVES, 3 },
        { "CHORD",  0.f, 6.f,  0.f, CURVE_LIN, UNIT_LABEL, CHORDS, 7 },
        { "DECAY",  0.3f, 15.f, 3.f, CURVE_EXP, UNIT_SEC },
        { "TONE",   800.f, 12000.f, 4000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",    0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 0.15f,
    .create = res_create, .destroy = res_destroy, .process = res_process, .reset = res_reset,
};

/* ======================= GRAIN CLOUD ======================= */
/* Scatters the last few seconds into a swarm of tiny overlapping grains. */

#define GC_MAX 24
static const char *const GC_PITCH[] = { "NONE", "OCTAVES", "FIFTHS", "DRIFT" };

typedef struct { int on; float d0, step, age, len, gl, gr; } CGrain;

typedef struct {
    float sr;
    Delay dl, dr;
    CGrain g[GC_MAX];
    float next;
    Rng rng;
} Cloud;

static void *cloud_create(float sr)
{
    Cloud *c = calloc(1, sizeof(Cloud));
    if (!c) return NULL;
    if (!delay_init(&c->dl, (int)(5.f * sr)) || !delay_init(&c->dr, (int)(5.f * sr))) {
        delay_free(&c->dl); delay_free(&c->dr); free(c); return NULL;
    }
    c->sr = sr;
    rng_seed(&c->rng, 0xC10D);
    return c;
}
static void cloud_destroy(void *st) { Cloud *c = st; delay_free(&c->dl); delay_free(&c->dr); free(c); }
static void cloud_reset(void *st)
{
    Cloud *c = st;
    delay_clear(&c->dl); delay_clear(&c->dr);
    for (int i = 0; i < GC_MAX; i++) c->g[i].on = 0;
}

static float cloud_ratio(Cloud *c, int mode)
{
    float u = rng_f(&c->rng);
    switch (mode) {
    case 1: return u < 0.5f ? 1.f : u < 0.75f ? 2.f : 0.5f;
    case 2: return u < 0.4f ? 1.f : u < 0.7f ? 1.4983071f : u < 0.85f ? 2.f : 0.7491535f;
    case 3: return exp2f(rng_bi(&c->rng) * 0.04f);   /* about +-50 cents */
    }
    return 1.f;
}

static void cloud_spawn(Cloud *c, float len, float spread, int mode)
{
    for (int i = 0; i < GC_MAX; i++) {
        CGrain *g = &c->g[i];
        if (g->on) continue;
        float ratio = cloud_ratio(c, mode);
        float maxd = (float)delay_size(&c->dl) - 8.f;
        float need = 4.f + (ratio > 1.f ? len * (ratio - 1.f) : 0.f);   /* never overtake the write head */
        float room = maxd - (ratio < 1.f ? len * (1.f - ratio) : 0.f);
        g->d0 = clampf(need + rng_f(&c->rng) * spread, need, room);
        g->step = 1.f - ratio;
        g->len = len;
        g->age = 0;
        float s = rng_bi(&c->rng) * 0.8f;
        g->gl = 1.f - (s > 0 ? s : 0);
        g->gr = 1.f - (s < 0 ? -s : 0);
        g->on = 1;
        return;
    }
}

static void cloud_process(void *st, float *l, float *r, int n, const float *v)
{
    Cloud *c = st;
    /* v: size ms, density /s, spread s, pitch, mix */
    float sr = c->sr;
    float len = v[0] * sr / 1000.f, spread = v[2] * sr;
    float every = sr / v[1];
    int mode = (int)v[3];
    float norm = 1.3f / sqrtf(fmaxf(1.f, v[1] * v[0] / 1000.f));
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        delay_write(&c->dl, l[i]);
        delay_write(&c->dr, r[i]);
        if ((c->next -= 1.f) <= 0.f) {
            cloud_spawn(c, len, spread, mode);
            c->next = every * (0.5f + rng_f(&c->rng));
        }
        float ol = 0, orr = 0;
        for (int k = 0; k < GC_MAX; k++) {
            CGrain *g = &c->g[k];
            if (!g->on) continue;
            float w = 0.5f - 0.5f * cosf(TAU * g->age / g->len);
            float d = g->d0 + g->age * g->step;   /* never accumulated: no drift */
            ol += delay_read(&c->dl, d) * w * g->gl;
            orr += delay_read(&c->dr, d) * w * g->gr;
            if (++g->age >= g->len) g->on = 0;
        }
        l[i] = l[i] * dry + ol * norm * wet;
        r[i] = r[i] * dry + orr * norm * wet;
    }
}

const FxDef FX_GRAIN_CLOUD = {
    .key = "grain_cloud", .name = "GRAINS", .about = "Scatters sound into a swarm of particles",
    .category = CAT_STRANGE, .nparams = 5,
    .p = {
        { "SIZE",    30.f, 600.f, 180.f, CURVE_EXP, UNIT_MS },
        { "DENSITY", 2.f, 60.f, 14.f, CURVE_EXP, UNIT_PER_SEC },
        { "SPREAD",  0.05f, 4.f, 1.f, CURVE_EXP, UNIT_SEC },
        { "PITCH",   0.f, 3.f, 0.f, CURVE_LIN, UNIT_LABEL, GC_PITCH, 4 },
        { "MIX",     0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 0.4f,
    .create = cloud_create, .destroy = cloud_destroy, .process = cloud_process, .reset = cloud_reset,
};

/* ======================= RING MOD ======================= */

typedef struct { float sr, pl, pr; Wander wn; } RingMod;

static void *ring_create(float sr)
{
    RingMod *m = calloc(1, sizeof(RingMod));
    if (!m) return NULL;
    m->sr = sr;
    wander_init(&m->wn, 0x819);
    return m;
}
static void ring_destroy(void *st) { free(st); }

static void ring_process(void *st, float *l, float *r, int n, const float *v)
{
    RingMod *m = st;
    /* v: freq, drift, spread, mix */
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    float spread = 1.f + v[2] * 0.03f;
    for (int i = 0; i < n; i++) {
        float hz = v[0] * exp2f(v[1] * wander_step(&m->wn, 0.12f / m->sr));
        m->pl += hz / m->sr;          if (m->pl >= 1.f) m->pl -= 1.f;
        m->pr += hz * spread / m->sr; if (m->pr >= 1.f) m->pr -= 1.f;
        l[i] = l[i] * dry + l[i] * sinf(TAU * m->pl) * wet;
        r[i] = r[i] * dry + r[i] * sinf(TAU * m->pr) * wet;
    }
}

const FxDef FX_RING_MOD = {
    .key = "ring_mod", .name = "RING MOD", .about = "Metallic, bell-like tones",
    .category = CAT_STRANGE, .nparams = 4,
    .p = {
        { "FREQ",   20.f, 3000.f, 180.f, CURVE_EXP, UNIT_HZ },
        { "DRIFT",  0.f, 1.f, 0.3f, CURVE_LIN, UNIT_PCT },
        { "SPREAD", 0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
        { "MIX",    0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.05f,
    .create = ring_create, .destroy = ring_destroy, .process = ring_process,
};

/* ======================= DOPPLER ======================= */
/* The sound becomes a moving source: it passes by, circles you or swings
 * side to side, rising and falling in pitch, loudness and brightness. */

static const char *const DOP_PATHS[] = { "PASS BY", "ORBIT", "SWING" };

typedef struct {
    float sr;
    Delay d;
    float ph;
    float lp[2][2];   /* head, channel */
} Doppler;

static void *dop_create(float sr)
{
    Doppler *d = calloc(1, sizeof(Doppler));
    if (!d) return NULL;
    if (!delay_init(&d->d, (int)(0.16f * sr))) { free(d); return NULL; }
    d->sr = sr;
    return d;
}
static void dop_destroy(void *st) { Doppler *d = st; delay_free(&d->d); free(d); }
static void dop_reset(void *st) { Doppler *d = st; delay_clear(&d->d); memset(d->lp, 0, sizeof(d->lp)); }

/* where the source is (metres) at point p of its path; the listener is at 0,0 */
static void dop_pos(int path, float p, float h, float *x, float *y)
{
    switch (path) {
    case 1:  *x = 8.f * cosf(TAU * p); *y = h + 9.f + 8.f * sinf(TAU * p); break;
    case 2:  *x = 25.f * sinf(TAU * p); *y = h; break;
    default: *x = -30.f + 60.f * p; *y = h; break;
    }
}

static void dop_process(void *st, float *l, float *r, int n, const float *v)
{
    Doppler *d = st;
    /* v: period s, close, path, mix */
    float sr = d->sr;
    float inc = 1.f / (v[0] * sr), h = 20.f - 19.f * v[1];
    int path = (int)v[2];
    int heads = path == 0 ? 2 : 1;   /* passing: two sources take turns, so it never jumps */
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    float maxd = (float)delay_size(&d->d) - 8.f;
    for (int i = 0; i < n; i++) {
        delay_write(&d->d, (l[i] + r[i]) * 0.5f);
        d->ph += inc;
        if (d->ph >= 1.f) d->ph -= 1.f;
        float ol = 0, orr = 0;
        for (int k = 0; k < heads; k++) {
            float p = d->ph + 0.5f * (float)k;
            if (p >= 1.f) p -= 1.f;
            float x, y;
            dop_pos(path, p, h, &x, &y);
            float dist = sqrtf(x * x + y * y) + 0.5f;
            float near = (h + 1.f) / (dist + 1.f);
            float s = heads == 2 ? sinf(PI_F * p) : 1.f;
            float amp = sqrtf(near) * (heads == 2 ? s * s : 1.f);
            float a = onepole_coef(16000.f * clampf(near, 0.12f, 1.f), sr);
            float y0 = delay_read(&d->d, clampf(dist / 343.f * sr + 2.f, 2.f, maxd));
            float pan = clampf(x / dist, -1.f, 1.f);
            float ang = (pan + 1.f) * (PI_F * 0.25f);
            d->lp[k][0] += a * (y0 * cosf(ang) * 1.41421356f - d->lp[k][0]);
            d->lp[k][1] += a * (y0 * sinf(ang) * 1.41421356f - d->lp[k][1]);
            ol += d->lp[k][0] * amp;
            orr += d->lp[k][1] * amp;
        }
        l[i] = l[i] * dry + ol * wet;
        r[i] = r[i] * dry + orr * wet;
    }
}

const FxDef FX_DOPPLER = {
    .key = "doppler", .name = "DOPPLER", .about = "The sound passes by you like a train",
    .category = CAT_STRANGE, .nparams = 4,
    .p = {
        { "PERIOD", 1.f, 30.f, 8.f, CURVE_EXP, UNIT_SEC },
        { "CLOSE",  0.f, 1.f, 0.6f, CURVE_LIN, UNIT_PCT },
        { "PATH",   0.f, 2.f, 0.f, CURVE_LIN, UNIT_LABEL, DOP_PATHS, 3 },
        { "MIX",    0.f, 1.f, 1.f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = 0, .load = 0.12f,
    .create = dop_create, .destroy = dop_destroy, .process = dop_process, .reset = dop_reset,
};

/* ======================= STUTTER ======================= */
/* Now and then, the slice you just played is caught and repeated: glitchy
 * echoes, backwards flips, half-speed drops. */

static const char *const ST_MODES[] = { "REPEAT", "REVERSE", "HALF SPEED", "DOUBLE" };

typedef struct {
    float sr;
    Delay dl, dr;
    long t;            /* samples written so far */
    int count;
    int on, reps;
    long cap;          /* where the caught slice starts */
    float len, pos, g;
    Rng rng;
} Stutter;

static void *stut_create(float sr)
{
    Stutter *s = calloc(1, sizeof(Stutter));
    if (!s) return NULL;
    if (!delay_init(&s->dl, (int)(9.f * sr)) || !delay_init(&s->dr, (int)(9.f * sr))) {
        delay_free(&s->dl); delay_free(&s->dr); free(s); return NULL;
    }
    s->sr = sr;
    rng_seed(&s->rng, 0x57077);
    return s;
}
static void stut_destroy(void *st) { Stutter *s = st; delay_free(&s->dl); delay_free(&s->dr); free(s); }
static void stut_reset(void *st) { Stutter *s = st; delay_clear(&s->dl); delay_clear(&s->dr); s->on = 0; s->g = 0; }

static void stut_process(void *st, float *l, float *r, int n, const float *v)
{
    Stutter *s = st;
    /* v: slice ms, chance, repeats, mode, mix */
    int len = (int)(v[0] * s->sr / 1000.f);
    if (len < 64) len = 64;
    int mode = (int)v[3];
    float fade = 0.004f * s->sr, gstep = 1.f / (0.006f * s->sr);
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        delay_write(&s->dl, l[i]);
        delay_write(&s->dr, r[i]);
        s->t++;
        if (++s->count >= len) {   /* a slice boundary */
            s->count = 0;
            if (s->on) { if (--s->reps <= 0) s->on = 0; else s->pos = 0; }
            else if (rng_f(&s->rng) < v[1]) {
                s->on = 1;
                s->reps = (int)v[2];
                s->cap = s->t - len;
                s->len = (float)len;
                s->pos = 0;
            }
        }
        float yl = l[i], yr = r[i];
        if (s->on || s->g > 0.f) {
            float p = s->pos, src;
            switch (mode) {
            case 1:  src = s->len - 1.f - p; break;
            case 2:  src = p * 0.5f; break;
            case 3:  src = fmodf(p * 2.f, s->len); break;
            default: src = p; break;
            }
            float d = (float)(s->t - s->cap) - src;
            float w = fminf(1.f, fminf(p / fade, (s->len - p) / fade));
            if (w < 0.f) w = 0.f;
            float ll = delay_read(&s->dl, clampf(d, 1.f, (float)delay_size(&s->dl) - 4.f)) * w;
            float rr = delay_read(&s->dr, clampf(d, 1.f, (float)delay_size(&s->dr) - 4.f)) * w;
            if (s->on) { s->g += gstep; if (s->g > 1.f) s->g = 1.f; } else { s->g -= gstep; if (s->g < 0.f) s->g = 0.f; }
            yl = yl * (1.f - s->g) + ll * s->g;
            yr = yr * (1.f - s->g) + rr * s->g;
            if (s->on) s->pos += 1.f;
        }
        l[i] = l[i] * dry + yl * wet;
        r[i] = r[i] * dry + yr * wet;
    }
}

const FxDef FX_STUTTER = {
    .key = "stutter", .name = "STUTTER", .about = "Catches slices and repeats them: glitches",
    .category = CAT_STRANGE, .nparams = 5,
    .p = {
        { "SLICE",   30.f, 1000.f, 180.f, CURVE_EXP, UNIT_MS },
        { "CHANCE",  0.f, 1.f, 0.35f, CURVE_LIN, UNIT_PCT },
        { "REPEATS", 2.f, 8.f, 4.f, CURVE_LIN, UNIT_INT },
        { "MODE",    0.f, 3.f, 0.f, CURVE_LIN, UNIT_LABEL, ST_MODES, 4 },
        { "MIX",     0.f, 1.f, 1.f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = 0, .load = 0.05f,
    .create = stut_create, .destroy = stut_destroy, .process = stut_process, .reset = stut_reset,
};

/* ======================= HARMONY ======================= */
/* Two extra voices a set interval away: fifths, octaves, thirds. */

static const char *const HARM_STEPS[] = { "-OCTAVE", "-FIFTH", "-FOURTH", "+MIN 3RD", "+MAJ 3RD", "+FOURTH", "+FIFTH", "+OCTAVE", "OFF" };
static const float HARM_RATIO[] = { 0.5f, 0.6674199f, 0.7491535f, 1.1892071f, 1.2599210f, 1.3348399f, 1.4983071f, 2.f, 0.f };

typedef struct { float sr; PitchShift a, b; } Harmony;

static void *harm_create(float sr)
{
    Harmony *h = calloc(1, sizeof(Harmony));
    if (!h) return NULL;
    if (!pitch_init(&h->a, 0.08f * sr) || !pitch_init(&h->b, 0.083f * sr)) {
        delay_free(&h->a.d); delay_free(&h->b.d); free(h); return NULL;
    }
    h->sr = sr;
    return h;
}
static void harm_destroy(void *st) { Harmony *h = st; delay_free(&h->a.d); delay_free(&h->b.d); free(h); }
static void harm_reset(void *st) { Harmony *h = st; delay_clear(&h->a.d); delay_clear(&h->b.d); }

static void harm_process(void *st, float *l, float *r, int n, const float *v)
{
    Harmony *h = st;
    /* v: voice a, voice b, detune cents, mix */
    int ia = (int)v[0], ib = (int)v[1];
    if (ia < 0 || ia > 8) ia = 8;
    if (ib < 0 || ib > 8) ib = 8;
    float ra = HARM_RATIO[ia] * exp2f(v[2] / 1200.f), rb = HARM_RATIO[ib] * exp2f(-v[2] / 1200.f);
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    for (int i = 0; i < n; i++) {
        float x = (l[i] + r[i]) * 0.5f;
        float ya = ia < 8 ? pitch_tick(&h->a, x, ra) : 0.f;
        float yb = ib < 8 ? pitch_tick(&h->b, x, rb) : 0.f;
        l[i] = l[i] * dry + (ya * 0.85f + yb * 0.45f) * wet;
        r[i] = r[i] * dry + (yb * 0.85f + ya * 0.45f) * wet;
    }
}

const FxDef FX_HARMONY = {
    .key = "harmony", .name = "HARMONY", .about = "Adds voices a fifth, octave or third away",
    .category = CAT_STRANGE, .nparams = 4,
    .p = {
        { "VOICE A", 0.f, 8.f, 6.f, CURVE_LIN, UNIT_LABEL, HARM_STEPS, 9 },
        { "VOICE B", 0.f, 8.f, 7.f, CURVE_LIN, UNIT_LABEL, HARM_STEPS, 9 },
        { "DETUNE",  0.f, 30.f, 8.f, CURVE_LIN, UNIT_CENTS },
        { "MIX",     0.f, 1.f, 0.45f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.15f,
    .create = harm_create, .destroy = harm_destroy, .process = harm_process, .reset = harm_reset,
};

/* ======================= SUB OCTAVE ======================= */
/* A deep shadow one (and two) octaves below whatever you play. */

typedef struct { float sr; PitchShift o1, o2; float pre1, pre2, post1, post2; } SubOct;

static void *sub_create(float sr)
{
    SubOct *s = calloc(1, sizeof(SubOct));
    if (!s) return NULL;
    if (!pitch_init(&s->o1, 0.12f * sr) || !pitch_init(&s->o2, 0.2f * sr)) {
        delay_free(&s->o1.d); delay_free(&s->o2.d); free(s); return NULL;
    }
    s->sr = sr;
    return s;
}
static void sub_destroy(void *st) { SubOct *s = st; delay_free(&s->o1.d); delay_free(&s->o2.d); free(s); }
static void sub_reset(void *st)
{
    SubOct *s = st;
    delay_clear(&s->o1.d); delay_clear(&s->o2.d);
    s->pre1 = s->pre2 = s->post1 = s->post2 = 0;
}

static void sub_process(void *st, float *l, float *r, int n, const float *v)
{
    SubOct *s = st;
    /* v: sub 1, sub 2, tone, dry */
    float a_pre = onepole_coef(900.f, s->sr), a_post = onepole_coef(v[2], s->sr);
    for (int i = 0; i < n; i++) {
        float x = (l[i] + r[i]) * 0.5f;
        s->pre1 += a_pre * (x - s->pre1);
        s->pre2 += a_pre * (s->pre1 - s->pre2);
        float y = pitch_tick(&s->o1, s->pre2, 0.5f) * v[0] * 1.1f;
        if (v[1] > 0.001f) y += pitch_tick(&s->o2, s->pre2, 0.25f) * v[1] * 1.1f;
        s->post1 += a_post * (y - s->post1);
        s->post2 += a_post * (s->post1 - s->post2);
        float sub = soft_clip(s->post2);
        l[i] = l[i] * v[3] + sub;
        r[i] = r[i] * v[3] + sub;
    }
}

const FxDef FX_SUB_OCTAVE = {
    .key = "sub_octave", .name = "SUB OCTAVE", .about = "A deep drone an octave beneath",
    .category = CAT_STRANGE, .nparams = 4,
    .p = {
        { "SUB 1", 0.f, 1.f, 0.8f, CURVE_LIN, UNIT_PCT },
        { "SUB 2", 0.f, 1.f, 0.f, CURVE_LIN, UNIT_PCT },
        { "TONE",  100.f, 2000.f, 500.f, CURVE_EXP, UNIT_HZ },
        { "DRY",   0.f, 1.f, 1.f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.12f,
    .create = sub_create, .destroy = sub_destroy, .process = sub_process, .reset = sub_reset,
};

/* ======================= MEMORY ======================= */
/* Keeps the last minute of what you played and every so often lets a moment
 * of it drift back, softened, as if half remembered. */

#define MEM_SECONDS 60
static const char *const MEM_PITCH[] = { "SAME", "OCT DOWN", "OCT UP", "ANY" };

typedef struct { int on; float pos, rate, age, len, pan; } MemVoice;

typedef struct {
    float sr;
    int16_t *buf;            /* interleaved stereo */
    int size, w, filled;
    float next;              /* seconds until the next memory */
    int resting, hold;       /* switched off: no new memories */
    MemVoice vc[2];
    float lpl, lpr;
    Rng rng;
} Memory;

static void *mem_create(float sr)
{
    Memory *m = calloc(1, sizeof(Memory));
    if (!m) return NULL;
    m->sr = sr;
    m->size = (int)(MEM_SECONDS * sr);
    m->buf = calloc((size_t)m->size * 2, sizeof(int16_t));
    if (!m->buf) { free(m); return NULL; }
    rng_seed(&m->rng, 0x3E3);
    m->next = 4.f + 6.f * rng_f(&m->rng);
    return m;
}
static void mem_destroy(void *st) { Memory *m = st; free(m->buf); free(m); }
static void mem_reset(void *st)
{
    Memory *m = st;
    m->filled = 0;   /* old sound is never read again, so the buffer needn't be wiped */
    m->vc[0].on = m->vc[1].on = 0;
    m->lpl = m->lpr = 0;
    m->resting = 0;
}
static void mem_bypass(void *st) { Memory *m = st; m->resting = 1; m->hold = (int)(0.1f * m->sr); }   /* let memories finish, start no new ones */

static inline float mem_read(const Memory *m, float pos, int ch)
{
    int i = (int)floorf(pos);
    float f = pos - (float)i;
    i %= m->size; if (i < 0) i += m->size;
    int j = i + 1 == m->size ? 0 : i + 1;
    float a = m->buf[i * 2 + ch], b = m->buf[j * 2 + ch];
    return (a + (b - a) * f) * (1.f / 32767.f);
}

static void mem_start(Memory *m, const float *v)
{
    MemVoice *vc = !m->vc[0].on ? &m->vc[0] : !m->vc[1].on ? &m->vc[1] : NULL;
    if (!vc) return;
    int p = (int)v[3];
    if (p == 3) p = (int)(rng_f(&m->rng) * 4.f);   /* ANY: includes playing it backwards */
    vc->rate = p == 1 ? 0.5f : p == 2 ? 2.f : p == 3 ? -1.f : 1.f;
    vc->len = v[1] * m->sr;
    float need = vc->len * fmaxf(vc->rate, 0.f) + 0.5f * m->sr;    /* must stay behind the newest sound */
    float lo = fmaxf(need, 3.f * m->sr), hi = fminf(v[2] * m->sr, (float)m->filled - 0.1f * m->sr);
    if (hi < lo) return;   /* not enough remembered yet */
    float back = lo + (hi - lo) * rng_f(&m->rng);
    vc->pos = (float)m->w - back;
    vc->age = 0;
    vc->pan = 0.5f + 0.4f * rng_bi(&m->rng);
    vc->on = 1;
}

static void mem_process(void *st, float *l, float *r, int n, const float *v)
{
    Memory *m = st;
    /* v: often per min, length s, reach s, pitch, tone hz, mix */
    float a = onepole_coef(v[4], m->sr);
    float dry, wet;
    mix_gains(v[5], &dry, &wet);
    m->next -= (float)n / m->sr;
    if (m->hold > 0) m->hold -= n;
    else for (int i = 0; i < n; i++) if (fabsf(l[i]) > 1e-4f || fabsf(r[i]) > 1e-4f) { m->resting = 0; break; }
    if (m->next <= 0) { if (!m->resting) mem_start(m, v); m->next = 60.f / v[0] * (0.4f + 1.2f * rng_f(&m->rng)); }
    for (int i = 0; i < n; i++) {
        m->buf[m->w * 2] = (int16_t)(clampf(l[i], -1.f, 1.f) * 32767.f);
        m->buf[m->w * 2 + 1] = (int16_t)(clampf(r[i], -1.f, 1.f) * 32767.f);
        if (++m->w == m->size) m->w = 0;
        if (m->filled < m->size) m->filled++;
        float ol = 0, orr = 0;
        for (int k = 0; k < 2; k++) {
            MemVoice *vc = &m->vc[k];
            if (!vc->on) continue;
            float s = sinf(PI_F * vc->age / vc->len), g = s * s;
            float x = 0.5f * (mem_read(m, vc->pos, 0) + mem_read(m, vc->pos, 1)) * g;
            ol += x * (1.f - vc->pan) * 1.6f;
            orr += x * vc->pan * 1.6f;
            vc->pos += vc->rate;
            if (++vc->age >= vc->len) vc->on = 0;
        }
        m->lpl += a * (ol - m->lpl);
        m->lpr += a * (orr - m->lpr);
        l[i] = l[i] * dry + m->lpl * wet;
        r[i] = r[i] * dry + m->lpr * wet;
    }
}

const FxDef FX_MEMORY = {
    .key = "memory", .name = "MEMORY", .about = "Moments from the last minute drift back",
    .category = CAT_STRANGE, .nparams = 6,
    .p = {
        { "OFTEN",  1.f, 30.f, 6.f, CURVE_EXP, UNIT_PER_MIN },
        { "LENGTH", 0.5f, 8.f, 3.f, CURVE_EXP, UNIT_SEC },
        { "REACH",  5.f, 60.f, 30.f, CURVE_LIN, UNIT_SEC },
        { "PITCH",  0.f, 3.f, 0.f, CURVE_LIN, UNIT_LABEL, MEM_PITCH, 4 },
        { "TONE",   600.f, 12000.f, 3000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",    0.f, 1.f, 0.45f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 0.05f,
    .create = mem_create, .destroy = mem_destroy, .process = mem_process, .reset = mem_reset, .bypass = mem_bypass,
};

/* ======================= WHALE ======================= */
/* A copy of your sound that bends slowly up and down in pitch, gliding like
 * whale song - wandering freely, or singing from one interval to the next. */

static const char *const WHALE_MOODS[] = { "DRIFT", "SONG" };
static const float WHALE_STEPS[] = { 0.f, -2.f, -5.f, -7.f, -12.f, 2.f, 5.f, 7.f, 12.f, -3.f, 3.f };

typedef struct { float sr; PitchShift pl, pr; Wander w; float semi, target, hold; float lpl, lpr; Rng rng; } Whale;

static void *whale_create(float sr)
{
    Whale *h = calloc(1, sizeof(Whale));
    if (!h) return NULL;
    if (!pitch_init(&h->pl, 0.085f * sr) || !pitch_init(&h->pr, 0.093f * sr)) { delay_free(&h->pl.d); delay_free(&h->pr.d); free(h); return NULL; }
    h->sr = sr;
    wander_init(&h->w, 0x3A1E);
    rng_seed(&h->rng, 0x50C6);
    return h;
}
static void whale_destroy(void *st) { Whale *h = st; delay_free(&h->pl.d); delay_free(&h->pr.d); free(h); }
static void whale_reset(void *st) { Whale *h = st; delay_clear(&h->pl.d); delay_clear(&h->pr.d); h->lpl = h->lpr = 0; }

static void whale_process(void *st, float *l, float *r, int n, const float *v)
{
    Whale *h = st;
    /* v: range semitones, glide s, mood, tone hz, mix */
    float range = v[0], glide = v[1];
    int song = (int)v[2] == 1;
    float a = onepole_coef(v[3], h->sr), sm = 1.f - expf(-3.f / (glide * h->sr));
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        float want;
        if (song) {
            h->hold -= 1.f / h->sr;
            if (h->hold <= 0) {
                int tries = 0;
                do h->target = WHALE_STEPS[(int)(rng_f(&h->rng) * 11.f) % 11]; while (fabsf(h->target) > range + 0.01f && ++tries < 20);
                if (fabsf(h->target) > range + 0.01f) h->target = 0;
                h->hold = glide * (1.2f + 1.5f * rng_f(&h->rng));
            }
            want = h->target;
        } else want = range * wander_step(&h->w, 0.6f / (glide * h->sr));
        h->semi += (want - h->semi) * sm;
        float ratio = exp2f(h->semi / 12.f);
        float yl = pitch_tick(&h->pl, l[i], ratio), yr = pitch_tick(&h->pr, r[i], ratio);
        h->lpl += a * (yl - h->lpl);
        h->lpr += a * (yr - h->lpr);
        l[i] = l[i] * dry + h->lpl * wet;
        r[i] = r[i] * dry + h->lpr * wet;
    }
}

const FxDef FX_WHALE = {
    .key = "whale", .name = "WHALE", .about = "Slow gliding pitch bends, like whale song",
    .category = CAT_STRANGE, .nparams = 5,
    .p = {
        { "RANGE", 1.f, 12.f, 7.f, CURVE_LIN, UNIT_SEMI },
        { "GLIDE", 0.5f, 10.f, 3.f, CURVE_EXP, UNIT_SEC },
        { "MOOD",  0.f, 1.f, 1.f, CURVE_LIN, UNIT_LABEL, WHALE_MOODS, 2 },
        { "TONE",  800.f, 12000.f, 4000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",   0.f, 1.f, 0.45f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.08f,
    .create = whale_create, .destroy = whale_destroy, .process = whale_process, .reset = whale_reset,
};

/* ======================= DRONE BED ======================= */
/* Listens for the note you're playing and, once it's held steady, hums it
 * back as a warm sustained drone that stays when you stop, until you settle
 * on a new note. */

static const char *const DB_VOICES[] = { "ROOT", "FIFTH", "OCTAVES", "OPEN" };
static const float DB_SEMIS[4][3] = { { 0, 0, 0 }, { 0, 7, -12 }, { -12, 0, 12 }, { -12, 7, 12 } };
static const int DB_NV[4] = { 1, 3, 3, 3 };

#define DB_DS 4
#define DB_BUF 1024
#define DB_WIN 400
#define DB_TMIN 12
#define DB_TMAX 300

typedef struct {
    float sr;
    float ring[DB_BUF];
    int rw, acc_n, since;
    float acc;
    float env;
    int cand, note;            /* candidate and current drone note (MIDI), -1 = none */
    float cand_t;
    float amp, fade;
    int fading, hold;
    float freq;                /* gliding root frequency */
    float ph[3][3];
    float lpl, lpr, lp2l, lp2r;
    float d[DB_TMAX + 1];
} DroneBed;

#define DB_TAB 2048
static float db_tab[DB_TAB + 1];
static void db_tab_init(void)
{
    if (db_tab[DB_TAB / 4] != 0.f) return;
    for (int i = 0; i <= DB_TAB; i++) {
        float ph = (float)i / DB_TAB;
        db_tab[i] = sinf(TAU * ph) + 0.3f * sinf(2.f * TAU * ph) + 0.12f * sinf(3.f * TAU * ph);
    }
}
static inline float db_wave(float ph)
{
    float x = ph * DB_TAB;
    int i = (int)x;
    return db_tab[i] + (db_tab[i + 1] - db_tab[i]) * (x - (float)i);
}

static void *db_create(float sr)
{
    db_tab_init();
    DroneBed *b = calloc(1, sizeof(DroneBed));
    if (!b) return NULL;
    b->sr = sr;
    b->cand = b->note = -1;
    b->fade = 1.f;
    return b;
}
static void db_destroy(void *st) { free(st); }
static void db_reset(void *st)
{
    DroneBed *b = st;
    float sr = b->sr;
    memset(b, 0, sizeof(*b));
    b->sr = sr;
    b->cand = b->note = -1;
    b->fade = 1.f;
}
static void db_bypass(void *st) { DroneBed *b = st; b->fading = 1; b->hold = (int)(0.1f * b->sr); }

/* YIN pitch detection on the downsampled ring; returns Hz or 0 */
static float db_detect(DroneBed *b)
{
    float x[DB_WIN + DB_TMAX];
    int start = b->rw - (DB_WIN + DB_TMAX);
    float e = 0;
    for (int i = 0; i < DB_WIN + DB_TMAX; i++) { x[i] = b->ring[(start + i) & (DB_BUF - 1)]; e += x[i] * x[i]; }
    if (e / (DB_WIN + DB_TMAX) < 1e-5f) return 0;
    float run = 0;
    b->d[0] = 1;
    for (int t = 1; t <= DB_TMAX; t++) {
        float s = 0;
        if (t >= DB_TMIN - 1)
            for (int j = 0; j < DB_WIN; j++) { float q = x[j] - x[j + t]; s += q * q; }
        else {
            for (int j = 0; j < DB_WIN; j += 4) { float q = x[j] - x[j + t]; s += q * q; }   /* only needed for the running mean */
            s *= 4.f;
        }
        run += s;
        b->d[t] = run > 0 ? s * (float)t / run : 1.f;
    }
    for (int t = DB_TMIN; t < DB_TMAX; t++)
        if (b->d[t] < 0.15f) {
            while (t + 1 < DB_TMAX && b->d[t + 1] < b->d[t]) t++;
            float a = b->d[t - 1], c = b->d[t + 1], den = a - 2.f * b->d[t] + c;
            float tt = (float)t + (fabsf(den) > 1e-9f ? 0.5f * (a - c) / den : 0.f);
            return b->sr / DB_DS / tt;
        }
    return 0;
}

static void db_process(void *st, float *l, float *r, int n, const float *v)
{
    DroneBed *b = st;
    /* v: voicing, change s, fade s, tone hz, level */
    int voicing = (int)v[0], nv = DB_NV[voicing];
    float ea = onepole_coef(50.f, b->sr), er = onepole_coef(5.f, b->sr);
    float att = 1.f / (1.5f * b->sr), rel = 1.f - expf(-1.f / (v[2] * 0.35f * b->sr));
    float glide = onepole_coef(1.2f, b->sr), a = onepole_coef(v[3], b->sr);
    float lvl = 0.16f * v[4] / sqrtf((float)nv), fstep = 1.f / (2.f * b->sr);
    static const float DET[3] = { 0.9977f, 1.f, 1.0023f };
    for (int i = 0; i < n; i++) {
        float x = 0.5f * (l[i] + r[i]), ax = fmaxf(fabsf(l[i]), fabsf(r[i]));
        b->env += (ax - b->env) * (ax > b->env ? ea : er);
        if (b->hold > 0) b->hold--;
        else if (ax > 1e-4f) b->fading = 0;   /* switched back on */
        b->fade = clampf(b->fade + (b->fading ? -fstep : fstep), 0.f, 1.f);
        b->acc += x;
        if (++b->acc_n == DB_DS) {
            b->ring[b->rw] = b->acc / DB_DS;
            b->rw = (b->rw + 1) & (DB_BUF - 1);
            b->acc = 0; b->acc_n = 0;
            if (++b->since == 256) {   /* about 47 times a second */
                b->since = 0;
                float f = b->env > 0.006f ? db_detect(b) : 0;
                int note = f > 30.f ? (int)lrintf(12.f * log2f(f / 440.f)) + 69 : -1;
                float dt = 256.f * DB_DS / b->sr;
                if (note >= 0 && note == b->cand) {
                    b->cand_t += dt;
                    if (b->cand_t >= v[1] && note != b->note) {
                        if (b->note < 0) b->freq = 440.f * exp2f((float)(note - 69) / 12.f);
                        b->note = note;
                    }
                } else { b->cand = note; b->cand_t = note >= 0 ? dt : 0; }
            }
        }
        /* the drone: comes up while you play, lingers for FADE after you stop */
        if (b->note >= 0) {
            if (b->env > 0.004f) b->amp = fminf(1.f, b->amp + att);
            else b->amp -= b->amp * rel;
        }
        float target = b->note >= 0 ? 440.f * exp2f((float)(b->note - 69) / 12.f) : b->freq;
        b->freq += (target - b->freq) * glide;
        float sl = 0, sr_ = 0;
        if (b->amp > 1e-5f) {
            for (int k = 0; k < nv; k++) {
                float f0 = b->freq * exp2f(DB_SEMIS[voicing][k] / 12.f);
                for (int u = 0; u < 3; u++) {
                    b->ph[k][u] += f0 * DET[u] / b->sr;
                    if (b->ph[k][u] >= 1.f) b->ph[k][u] -= 1.f;
                    float w = db_wave(b->ph[k][u]);
                    if (u == 0) sl += w; else if (u == 2) sr_ += w; else { sl += 0.5f * w; sr_ += 0.5f * w; }
                }
            }
        }
        float g = b->amp * b->fade * lvl;
        b->lpl += a * (sl * g - b->lpl); b->lp2l += a * (b->lpl - b->lp2l);
        b->lpr += a * (sr_ * g - b->lpr); b->lp2r += a * (b->lpr - b->lp2r);
        l[i] += b->lp2l;
        r[i] += b->lp2r;
    }
}

const FxDef FX_DRONE_BED = {
    .key = "drone_bed", .name = "DRONE BED", .about = "Hums the note you hold as a sustained drone",
    .category = CAT_STRANGE, .nparams = 5,
    .p = {
        { "VOICING", 0.f, 3.f, 1.f, CURVE_LIN, UNIT_LABEL, DB_VOICES, 4 },
        { "CHANGE",  0.1f, 4.f, 0.8f, CURVE_EXP, UNIT_SEC },
        { "FADE",    1.f, 60.f, 12.f, CURVE_EXP, UNIT_SEC },
        { "TONE",    300.f, 8000.f, 1800.f, CURVE_EXP, UNIT_HZ },
        { "LEVEL",   0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 0.12f,
    .create = db_create, .destroy = db_destroy, .process = db_process, .reset = db_reset, .bypass = db_bypass,
};
