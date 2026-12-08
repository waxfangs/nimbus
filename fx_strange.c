/* Nimbus - strange: FREEZE and RESONATOR */
#include <stdlib.h>
#include "fx.h"
#include "dsp.h"

/* ======================= FREEZE ======================= */
/* Press B to catch the last two seconds and hold them forever as a slowly
 * shifting cloud of overlapping grains. Press B again to let it fade away. */

#define FZ_GRAINS 8

typedef struct { int on; float pos, inc, age, len, gl, gr; } Grain;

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
        g->pos = clampf(span * (1.f - u * u), 0.f, span);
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
                int ip = (int)g->pos;
                float fr = g->pos - (float)ip;
                float xl = f->frz_l[ip] + (f->frz_l[ip + 1] - f->frz_l[ip]) * fr;
                float xr = f->frz_r[ip] + (f->frz_r[ip + 1] - f->frz_r[ip]) * fr;
                gl += xl * w * g->gl;
                gr += xr * w * g->gr;
                g->pos += g->inc;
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
    .key = "freeze", .name = "FREEZE", .about = "B catches the sound and holds it forever",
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
