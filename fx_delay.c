/* Nimbus - delays: TAPE ECHO and REVERSE */
#include <stdlib.h>
#include "fx.h"
#include "dsp.h"

/* ======================= TAPE ECHO ======================= */

typedef struct {
    float sr;
    Delay dl, dr;
    float t_s, glide;
    Wander wow_l, wow_r;
    float fph;
    float lp_l, lp_r, hp_l, hp_r;
} TapeEcho;

static void *echo_create(float sr)
{
    TapeEcho *e = calloc(1, sizeof(TapeEcho));
    if (!e) return NULL;
    if (!delay_init(&e->dl, (int)(2.1f * sr)) || !delay_init(&e->dr, (int)(2.1f * sr))) {
        delay_free(&e->dl); delay_free(&e->dr); free(e); return NULL;
    }
    e->sr = sr;
    e->glide = 1.f - expf(-1.f / (0.12f * sr));   /* tape-like slide when TIME changes */
    e->t_s = -1;
    wander_init(&e->wow_l, 0xA11CE);
    wander_init(&e->wow_r, 0xB0B);
    return e;
}
static void echo_destroy(void *st) { TapeEcho *e = st; delay_free(&e->dl); delay_free(&e->dr); free(e); }
static void echo_reset(void *st)
{
    TapeEcho *e = st;
    delay_clear(&e->dl); delay_clear(&e->dr);
    e->lp_l = e->lp_r = e->hp_l = e->hp_r = 0;
}

static void echo_process(void *st, float *l, float *r, int n, const float *v)
{
    TapeEcho *e = st;
    /* v: time ms, feedback, wow, tone, mix */
    float target = v[0] * e->sr / 1000.f;
    if (e->t_s < 0) e->t_s = target;
    float fb = v[1], wow = v[2];
    float a_lp = onepole_coef(v[3], e->sr), a_hp = onepole_coef(90.f, e->sr);
    float wow_depth = wow * 0.0025f * e->sr, flut_depth = wow * 0.00012f * e->sr;
    float fl_inc = 6.3f / e->sr, w_inc = 0.7f / e->sr;
    float maxd = (float)delay_size(&e->dl) - 8.f;
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        e->t_s += (target - e->t_s) * e->glide;
        e->fph += fl_inc;
        if (e->fph >= 1.f) e->fph -= 1.f;
        float fl = sinf(TAU * e->fph) * flut_depth;
        float dl = clampf(e->t_s + wander_step(&e->wow_l, w_inc) * wow_depth + fl, 3.f, maxd);
        float dr = clampf(e->t_s + wander_step(&e->wow_r, w_inc) * wow_depth + fl, 3.f, maxd);
        float rl = delay_read_cubic(&e->dl, dl), rr = delay_read_cubic(&e->dr, dr);
        e->lp_l += a_lp * (rl - e->lp_l);
        e->lp_r += a_lp * (rr - e->lp_r);
        e->hp_l += a_hp * (e->lp_l - e->hp_l);
        e->hp_r += a_hp * (e->lp_r - e->hp_r);
        delay_write(&e->dl, soft_clip(l[i] + fb * (e->lp_l - e->hp_l)));
        delay_write(&e->dr, soft_clip(r[i] + fb * (e->lp_r - e->hp_r)));
        l[i] = l[i] * dry + e->lp_l * wet;
        r[i] = r[i] * dry + e->lp_r * wet;
    }
}

const FxDef FX_TAPE_ECHO = {
    .key = "tape_echo", .name = "TAPE ECHO", .about = "Warm repeats on a wobbling old tape loop",
    .category = CAT_DELAY, .nparams = 5,
    .p = {
        { "TIME",     30.f, 2000.f, 450.f, CURVE_EXP, UNIT_MS },
        { "FEEDBACK", 0.f,  1.05f,  0.45f, CURVE_LIN, UNIT_PCT },
        { "WOW",      0.f,  1.f,    0.3f,  CURVE_LIN, UNIT_PCT },
        { "TONE",     1200.f, 12000.f, 4500.f, CURVE_EXP, UNIT_HZ },
        { "MIX",      0.f,  1.f,    0.4f,  CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = 0, .load = 0.35f,
    .create = echo_create, .destroy = echo_destroy, .process = echo_process, .reset = echo_reset,
};

/* ======================= REVERSE ======================= */

typedef struct {
    float sr;
    Delay dl, dr;
    float p[2], T[2];
    float lp_l, lp_r;
    float out_l, out_r;
} Reverse;

static void *rev_create(float sr)
{
    Reverse *e = calloc(1, sizeof(Reverse));
    if (!e) return NULL;
    if (!delay_init(&e->dl, (int)(4.2f * sr)) || !delay_init(&e->dr, (int)(4.2f * sr))) {
        delay_free(&e->dl); delay_free(&e->dr); free(e); return NULL;
    }
    e->sr = sr;
    e->T[0] = e->T[1] = 0.7f * sr;
    e->p[0] = 0;
    e->p[1] = e->T[1] * 0.5f;
    return e;
}
static void rev_destroy(void *st) { Reverse *e = st; delay_free(&e->dl); delay_free(&e->dr); free(e); }
static void rev_reset(void *st)
{
    Reverse *e = st;
    delay_clear(&e->dl); delay_clear(&e->dr);
    e->lp_l = e->lp_r = e->out_l = e->out_r = 0;
}

static void rev_process(void *st, float *l, float *r, int n, const float *v)
{
    Reverse *e = st;
    /* v: time ms, feedback, tone, mix */
    float target = v[0] * e->sr / 1000.f;
    float fb = v[1];
    float a_lp = onepole_coef(v[2], e->sr);
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    for (int i = 0; i < n; i++) {
        float ol = 0, orr = 0;
        for (int h = 0; h < 2; h++) {
            if (e->p[h] >= e->T[h]) { e->p[h] -= e->T[h]; e->T[h] = target; if (e->p[h] >= e->T[h]) e->p[h] = 0; }
            float s = sinf(PI_F * e->p[h] / e->T[h]);
            float g = s * s, d = 2.f + 2.f * e->p[h];
            ol += delay_read(&e->dl, d) * g;
            orr += delay_read(&e->dr, d) * g;
            e->p[h] += 1.f;
        }
        e->lp_l += a_lp * (ol - e->lp_l);
        e->lp_r += a_lp * (orr - e->lp_r);
        delay_write(&e->dl, soft_clip(l[i] + fb * e->lp_l));
        delay_write(&e->dr, soft_clip(r[i] + fb * e->lp_r));
        l[i] = l[i] * dry + e->lp_l * wet;
        r[i] = r[i] * dry + e->lp_r * wet;
    }
}

const FxDef FX_REVERSE = {
    .key = "reverse", .name = "REVERSE", .about = "Plays what you just played backwards",
    .category = CAT_DELAY, .nparams = 4,
    .p = {
        { "TIME",     150.f, 2000.f, 700.f, CURVE_EXP, UNIT_MS },
        { "FEEDBACK", 0.f,   0.95f,  0.35f, CURVE_LIN, UNIT_PCT },
        { "TONE",     1200.f, 14000.f, 6000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",      0.f,   1.f,    0.45f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = 0, .load = 0.3f,
    .create = rev_create, .destroy = rev_destroy, .process = rev_process, .reset = rev_reset,
};
