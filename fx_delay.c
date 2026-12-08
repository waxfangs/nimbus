/* Tacklebox - delays: TAPE ECHO, REVERSE, PING-PONG, BLUR ECHO, MULTI-TAP, PITCH ECHO, DUB ECHO, DUCK ECHO */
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

/* ======================= PING-PONG ======================= */

typedef struct {
    float sr;
    Delay dl, dr;
    float t_s, glide;
    float lp_l, lp_r;
} PingPong;

static void *pp_create(float sr)
{
    PingPong *e = calloc(1, sizeof(PingPong));
    if (!e) return NULL;
    if (!delay_init(&e->dl, (int)(2.1f * sr)) || !delay_init(&e->dr, (int)(2.1f * sr))) {
        delay_free(&e->dl); delay_free(&e->dr); free(e); return NULL;
    }
    e->sr = sr;
    e->glide = 1.f - expf(-1.f / (0.08f * sr));
    e->t_s = -1;
    return e;
}
static void pp_destroy(void *st) { PingPong *e = st; delay_free(&e->dl); delay_free(&e->dr); free(e); }
static void pp_reset(void *st) { PingPong *e = st; delay_clear(&e->dl); delay_clear(&e->dr); e->lp_l = e->lp_r = 0; }

static void pp_process(void *st, float *l, float *r, int n, const float *v)
{
    PingPong *e = st;
    /* v: time, feedback, tone, width, mix */
    float target = v[0] * e->sr / 1000.f;
    if (e->t_s < 0) e->t_s = target;
    float fb = v[1], a = onepole_coef(v[2], e->sr), w = v[3];
    float maxd = (float)delay_size(&e->dl) - 8.f;
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        e->t_s += (target - e->t_s) * e->glide;
        float d = clampf(e->t_s, 3.f, maxd);
        float ol = delay_read_cubic(&e->dl, d), orr = delay_read_cubic(&e->dr, d);
        e->lp_l += a * (ol - e->lp_l);
        e->lp_r += a * (orr - e->lp_r);
        float x = (l[i] + r[i]) * 0.5f;
        delay_write(&e->dl, soft_clip(x + fb * e->lp_r));   /* left hears the right's echo... */
        delay_write(&e->dr, soft_clip(fb * e->lp_l));       /* ...and the right hears the left's */
        float wl = e->lp_l * (0.5f + 0.5f * w) + e->lp_r * (0.5f - 0.5f * w);
        float wr = e->lp_r * (0.5f + 0.5f * w) + e->lp_l * (0.5f - 0.5f * w);
        l[i] = l[i] * dry + wl * wet;
        r[i] = r[i] * dry + wr * wet;
    }
}

const FxDef FX_PING_PONG = {
    .key = "ping_pong", .name = "PING-PONG", .about = "Echoes that bounce left and right",
    .category = CAT_DELAY, .nparams = 5,
    .p = {
        { "TIME",     50.f, 2000.f, 380.f, CURVE_EXP, UNIT_MS },
        { "FEEDBACK", 0.f,  0.95f,  0.5f,  CURVE_LIN, UNIT_PCT },
        { "TONE",     1200.f, 14000.f, 5000.f, CURVE_EXP, UNIT_HZ },
        { "WIDTH",    0.f,  1.f,    1.f,   CURVE_LIN, UNIT_PCT },
        { "MIX",      0.f,  1.f,    0.4f,  CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = 0, .load = 0.25f,
    .create = pp_create, .destroy = pp_destroy, .process = pp_process, .reset = pp_reset,
};

/* ======================= BLUR ECHO ======================= */
/* Every repeat passes through diffusers, so the echoes smear and melt into reverb. */

#define BLUR_AP 4
static const float BLUR_MS[BLUR_AP] = { 7.3f, 11.9f, 17.1f, 23.7f };

typedef struct {
    float sr;
    Delay dl, dr;
    Allpass apl[BLUR_AP], apr[BLUR_AP];
    float t_s, glide;
    float lp_l, lp_r, hp_l, hp_r;
} BlurEcho;

static void blur_free(BlurEcho *e)
{
    delay_free(&e->dl); delay_free(&e->dr);
    for (int i = 0; i < BLUR_AP; i++) { delay_free(&e->apl[i].d); delay_free(&e->apr[i].d); }
}

static void *blur_create(float sr)
{
    BlurEcho *e = calloc(1, sizeof(BlurEcho));
    if (!e) return NULL;
    int ok = delay_init(&e->dl, (int)(1.6f * sr)) && delay_init(&e->dr, (int)(1.6f * sr));
    for (int i = 0; i < BLUR_AP; i++) {
        e->apl[i].len = (int)(BLUR_MS[i] * sr / 1000.f);
        e->apr[i].len = (int)(BLUR_MS[i] * 1.13f * sr / 1000.f);
        ok = ok && delay_init(&e->apl[i].d, e->apl[i].len + 4) && delay_init(&e->apr[i].d, e->apr[i].len + 4);
    }
    if (!ok) { blur_free(e); free(e); return NULL; }
    e->sr = sr;
    e->glide = 1.f - expf(-1.f / (0.1f * sr));
    e->t_s = -1;
    return e;
}
static void blur_destroy(void *st) { blur_free(st); free(st); }
static void blur_reset(void *st)
{
    BlurEcho *e = st;
    delay_clear(&e->dl); delay_clear(&e->dr);
    for (int i = 0; i < BLUR_AP; i++) { delay_clear(&e->apl[i].d); delay_clear(&e->apr[i].d); }
    e->lp_l = e->lp_r = e->hp_l = e->hp_r = 0;
}

static void blur_process(void *st, float *l, float *r, int n, const float *v)
{
    BlurEcho *e = st;
    /* v: time, feedback, blur, tone, mix */
    float target = v[0] * e->sr / 1000.f;
    if (e->t_s < 0) e->t_s = target;
    float fb = v[1], g = v[2] * 0.72f;
    float a = onepole_coef(v[3], e->sr), ah = onepole_coef(70.f, e->sr);
    float maxd = (float)delay_size(&e->dl) - 8.f;
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        e->t_s += (target - e->t_s) * e->glide;
        float d = clampf(e->t_s, 3.f, maxd);
        float ol = delay_read_cubic(&e->dl, d), orr = delay_read_cubic(&e->dr, d);
        for (int k = 0; k < BLUR_AP; k++) { ol = allpass_tick(&e->apl[k], ol, g); orr = allpass_tick(&e->apr[k], orr, g); }
        e->lp_l += a * (ol - e->lp_l);  e->hp_l += ah * (e->lp_l - e->hp_l);
        e->lp_r += a * (orr - e->lp_r); e->hp_r += ah * (e->lp_r - e->hp_r);
        float yl = e->lp_l - e->hp_l, yr = e->lp_r - e->hp_r;
        delay_write(&e->dl, soft_clip(l[i] + fb * yr));   /* a little crossing for width */
        delay_write(&e->dr, soft_clip(r[i] + fb * yl));
        l[i] = l[i] * dry + yl * wet;
        r[i] = r[i] * dry + yr * wet;
    }
}

const FxDef FX_BLUR_ECHO = {
    .key = "blur_echo", .name = "BLUR ECHO", .about = "Echoes that smear and melt into reverb",
    .category = CAT_DELAY, .nparams = 5,
    .p = {
        { "TIME",     80.f, 1500.f, 450.f, CURVE_EXP, UNIT_MS },
        { "FEEDBACK", 0.f,  0.95f,  0.6f,  CURVE_LIN, UNIT_PCT },
        { "BLUR",     0.f,  1.f,    0.6f,  CURVE_LIN, UNIT_PCT },
        { "TONE",     1000.f, 12000.f, 4000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",      0.f,  1.f,    0.4f,  CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = 0, .load = 0.3f,
    .create = blur_create, .destroy = blur_destroy, .process = blur_process, .reset = blur_reset,
};

/* ======================= MULTI-TAP ======================= */
/* One long delay heard at four points: rhythmic patterns of echoes. */

static const char *const MT_PATTERNS[] = { "EVEN", "DOTTED", "SCATTER", "RISING" };
static const float MT_POS[4][4] = {
    { 0.25f, 0.5f, 0.75f, 1.f },
    { 0.1875f, 0.375f, 0.75f, 1.f },
    { 0.17f, 0.41f, 0.66f, 1.f },
    { 0.25f, 0.5f, 0.75f, 1.f },
};
static const float MT_GAIN[4][4] = {
    { 1.f, 0.8f, 0.62f, 0.48f },
    { 0.9f, 0.75f, 0.6f, 0.5f },
    { 0.7f, 0.95f, 0.6f, 0.8f },
    { 0.3f, 0.5f, 0.72f, 0.95f },
};
static const float MT_PAN[4] = { -0.7f, 0.7f, -0.35f, 0.35f };

typedef struct {
    float sr;
    Delay d;
    float t_s, glide, lp;
} MultiTap;

static void *mt_create(float sr)
{
    MultiTap *m = calloc(1, sizeof(MultiTap));
    if (!m) return NULL;
    if (!delay_init(&m->d, (int)(3.1f * sr))) { free(m); return NULL; }
    m->sr = sr;
    m->glide = 1.f - expf(-1.f / (0.1f * sr));
    m->t_s = -1;
    return m;
}
static void mt_destroy(void *st) { MultiTap *m = st; delay_free(&m->d); free(m); }
static void mt_reset(void *st) { MultiTap *m = st; delay_clear(&m->d); m->lp = 0; }

static void mt_process(void *st, float *l, float *r, int n, const float *v)
{
    MultiTap *m = st;
    /* v: time, pattern, feedback, tone, mix */
    float target = v[0] * m->sr / 1000.f;
    if (m->t_s < 0) m->t_s = target;
    int pat = (int)v[1] & 3;
    float fb = v[2], a = onepole_coef(v[3], m->sr);
    float maxd = (float)delay_size(&m->d) - 8.f;
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        m->t_s += (target - m->t_s) * m->glide;
        float wl = 0, wr = 0, last = 0;
        for (int k = 0; k < 4; k++) {
            float y = delay_read(&m->d, clampf(m->t_s * MT_POS[pat][k], 3.f, maxd)) * MT_GAIN[pat][k];
            wl += y * (1.f - MT_PAN[k]) * 0.6f;
            wr += y * (1.f + MT_PAN[k]) * 0.6f;
            last = y;
        }
        m->lp += a * (last - m->lp);
        delay_write(&m->d, soft_clip((l[i] + r[i]) * 0.5f + fb * m->lp));
        l[i] = l[i] * dry + wl * wet;
        r[i] = r[i] * dry + wr * wet;
    }
}

const FxDef FX_MULTI_TAP = {
    .key = "multi_tap", .name = "MULTI-TAP", .about = "Four echoes at once in rhythmic patterns",
    .category = CAT_DELAY, .nparams = 5,
    .p = {
        { "TIME",     200.f, 3000.f, 1200.f, CURVE_EXP, UNIT_MS },
        { "PATTERN",  0.f, 3.f, 0.f, CURVE_LIN, UNIT_LABEL, MT_PATTERNS, 4 },
        { "FEEDBACK", 0.f, 0.9f, 0.3f, CURVE_LIN, UNIT_PCT },
        { "TONE",     1200.f, 14000.f, 5000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",      0.f, 1.f, 0.4f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = 0, .load = 0.2f,
    .create = mt_create, .destroy = mt_destroy, .process = mt_process, .reset = mt_reset,
};

/* ======================= PITCH ECHO ======================= */
/* Every repeat is shifted again, so the echoes climb or fall. */

static const char *const PE_STEPS[] = { "+OCTAVE", "+FIFTH", "+FOURTH", "-FIFTH", "-OCTAVE", "DETUNE" };
static const float PE_RATIO[] = { 2.f, 1.4983071f, 1.3348399f, 0.6674199f, 0.5f, 1.0057929f };

typedef struct {
    float sr;
    Delay dl, dr;
    PitchShift ps;
    float t_s, glide, lp, hp;
} PitchEcho;

static void *pe_create(float sr)
{
    PitchEcho *e = calloc(1, sizeof(PitchEcho));
    if (!e) return NULL;
    int ok = delay_init(&e->dl, (int)(1.6f * sr)) && delay_init(&e->dr, (int)(1.6f * sr)) && pitch_init(&e->ps, 0.07f * sr);
    if (!ok) { delay_free(&e->dl); delay_free(&e->dr); delay_free(&e->ps.d); free(e); return NULL; }
    e->sr = sr;
    e->glide = 1.f - expf(-1.f / (0.1f * sr));
    e->t_s = -1;
    return e;
}
static void pe_destroy(void *st) { PitchEcho *e = st; delay_free(&e->dl); delay_free(&e->dr); delay_free(&e->ps.d); free(e); }
static void pe_reset(void *st)
{
    PitchEcho *e = st;
    delay_clear(&e->dl); delay_clear(&e->dr); delay_clear(&e->ps.d);
    e->lp = e->hp = 0;
}

static void pe_process(void *st, float *l, float *r, int n, const float *v)
{
    PitchEcho *e = st;
    /* v: time, interval, feedback, tone, mix */
    float target = v[0] * e->sr / 1000.f;
    if (e->t_s < 0) e->t_s = target;
    int k = (int)v[1];
    if (k < 0 || k > 5) k = 1;
    float ratio = PE_RATIO[k], fb = v[2];
    float a = onepole_coef(v[3], e->sr), ah = onepole_coef(90.f, e->sr);
    float maxd = (float)delay_size(&e->dl) - 8.f;
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        e->t_s += (target - e->t_s) * e->glide;
        float yl = delay_read(&e->dl, clampf(e->t_s, 3.f, maxd));
        float yr = delay_read(&e->dr, clampf(e->t_s * 1.04f, 3.f, maxd));
        float shifted = pitch_tick(&e->ps, (yl + yr) * 0.5f, ratio);
        e->lp += a * (shifted - e->lp);
        e->hp += ah * (e->lp - e->hp);
        float f = soft_clip((e->lp - e->hp) * fb);
        delay_write(&e->dl, soft_clip(l[i] + f));
        delay_write(&e->dr, soft_clip(r[i] + f));
        l[i] = l[i] * dry + yl * wet;
        r[i] = r[i] * dry + yr * wet;
    }
}

const FxDef FX_PITCH_ECHO = {
    .key = "pitch_echo", .name = "PITCH ECHO", .about = "Every repeat climbs or falls in pitch",
    .category = CAT_DELAY, .nparams = 5,
    .p = {
        { "TIME",     100.f, 1500.f, 500.f, CURVE_EXP, UNIT_MS },
        { "INTERVAL", 0.f, 5.f, 1.f, CURVE_LIN, UNIT_LABEL, PE_STEPS, 6 },
        { "FEEDBACK", 0.f, 0.9f, 0.55f, CURVE_LIN, UNIT_PCT },
        { "TONE",     1200.f, 12000.f, 5000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",      0.f, 1.f, 0.4f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = 0, .load = 0.25f,
    .create = pe_create, .destroy = pe_destroy, .process = pe_process, .reset = pe_reset,
};

/* ======================= DUB ECHO ======================= */
/* Dark, saturating repeats through a narrow band, like a tape echo pushed into
 * the red: past about 100% feedback it starts feeding on itself. */

typedef struct { float sr; Delay dl, dr; float t_s; Svf bl, br; float hl, hr; Wander wow; } DubEcho;

static void *dub_create(float sr)
{
    DubEcho *e = calloc(1, sizeof(DubEcho));
    if (!e) return NULL;
    if (!delay_init(&e->dl, (int)(2.1f * sr)) || !delay_init(&e->dr, (int)(2.1f * sr))) {
        delay_free(&e->dl); delay_free(&e->dr); free(e); return NULL;
    }
    e->sr = sr;
    e->t_s = -1;
    wander_init(&e->wow, 0xD0B);
    return e;
}
static void dub_destroy(void *st) { DubEcho *e = st; delay_free(&e->dl); delay_free(&e->dr); free(e); }
static void dub_reset(void *st)
{
    DubEcho *e = st;
    delay_clear(&e->dl); delay_clear(&e->dr);
    memset(&e->bl, 0, sizeof(Svf)); memset(&e->br, 0, sizeof(Svf));
    e->hl = e->hr = 0;
}

static void dub_process(void *st, float *l, float *r, int n, const float *v)
{
    DubEcho *e = st;
    /* v: time ms, feedback, tone hz, drive, mix */
    float target = v[0] * e->sr / 1000.f;
    if (e->t_s < 0) e->t_s = target;
    float glide = 1.f - expf(-1.f / (0.2f * e->sr));
    svf_set(&e->bl, v[2], 0.35f, e->sr);
    svf_set(&e->br, v[2], 0.35f, e->sr);
    float fb = v[1], drive = 1.f + 3.f * v[3], hp = onepole_coef(120.f, e->sr);
    float maxd = (float)delay_size(&e->dl) - 8.f, wd = 0.0015f * e->sr;
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    for (int i = 0; i < n; i++) {
        e->t_s += (target - e->t_s) * glide;
        float d = clampf(e->t_s + wander_step(&e->wow, 0.5f / e->sr) * wd, 3.f, maxd);
        float rl = delay_read_cubic(&e->dl, d), rr = delay_read_cubic(&e->dr, d);
        float bl, br;
        svf_tick(&e->bl, rl, &bl, NULL);
        svf_tick(&e->br, rr, &br, NULL);
        float ml = rl * 0.35f + bl * 1.3f, mr = rr * 0.35f + br * 1.3f;   /* mostly the band */
        e->hl += hp * (ml - e->hl);
        e->hr += hp * (mr - e->hr);
        ml -= e->hl; mr -= e->hr;
        delay_write(&e->dl, soft_clip((l[i] * 0.8f + fb * mr) * drive) / drive * 1.1f);   /* repeats cross sides */
        delay_write(&e->dr, soft_clip((r[i] * 0.8f + fb * ml) * drive) / drive * 1.1f);
        l[i] = l[i] * dry + ml * wet;
        r[i] = r[i] * dry + mr * wet;
    }
}

const FxDef FX_DUB_ECHO = {
    .key = "dub_echo", .name = "DUB ECHO", .about = "Dark, gritty repeats that feed on themselves",
    .category = CAT_DELAY, .nparams = 5,
    .p = {
        { "TIME",     60.f, 2000.f, 450.f, CURVE_EXP, UNIT_MS },
        { "FEEDBACK", 0.f, 1.1f, 0.6f, CURVE_LIN, UNIT_PCT },
        { "TONE",     300.f, 4000.f, 1100.f, CURVE_EXP, UNIT_HZ },
        { "DRIVE",    0.f, 1.f, 0.4f, CURVE_LIN, UNIT_PCT },
        { "MIX",      0.f, 1.f, 0.4f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = 0, .load = 0.3f,
    .create = dub_create, .destroy = dub_destroy, .process = dub_process, .reset = dub_reset,
};

/* ======================= DUCK ECHO ======================= */
/* The echoes step back while you play and bloom out when you stop, so the
 * playing stays clear and the gaps fill up. */

typedef struct { float sr; Delay dl, dr; float t_s, env, g, lpl, lpr; } DuckEcho;

static void *duck_create(float sr)
{
    DuckEcho *e = calloc(1, sizeof(DuckEcho));
    if (!e) return NULL;
    if (!delay_init(&e->dl, (int)(2.1f * sr)) || !delay_init(&e->dr, (int)(2.1f * sr))) {
        delay_free(&e->dl); delay_free(&e->dr); free(e); return NULL;
    }
    e->sr = sr;
    e->t_s = -1;
    e->g = 1.f;
    return e;
}
static void duck_destroy(void *st) { DuckEcho *e = st; delay_free(&e->dl); delay_free(&e->dr); free(e); }
static void duck_reset(void *st) { DuckEcho *e = st; delay_clear(&e->dl); delay_clear(&e->dr); e->env = 0; e->g = 1; e->lpl = e->lpr = 0; }

static void duck_process(void *st, float *l, float *r, int n, const float *v)
{
    DuckEcho *e = st;
    /* v: time ms, feedback, duck, release ms, tone, mix */
    float target = v[0] * e->sr / 1000.f;
    if (e->t_s < 0) e->t_s = target;
    float glide = 1.f - expf(-1.f / (0.1f * e->sr));
    float ea = onepole_coef(200.f, e->sr), er = onepole_coef(8.f, e->sr);
    float gdown = onepole_coef(30.f, e->sr), gup = 1.f - expf(-1.f / (v[3] * 0.001f * e->sr));
    float a = onepole_coef(v[4], e->sr), depth = v[2];
    float maxd = (float)delay_size(&e->dl) - 8.f;
    float dry, wet;
    mix_gains(v[5], &dry, &wet);
    for (int i = 0; i < n; i++) {
        e->t_s += (target - e->t_s) * glide;
        float x = fmaxf(fabsf(l[i]), fabsf(r[i]));
        e->env += (x - e->env) * (x > e->env ? ea : er);
        float want = 1.f - depth * clampf((e->env - 0.008f) * 12.f, 0.f, 1.f);
        e->g += (want - e->g) * (want < e->g ? gdown : gup);
        float d = clampf(e->t_s, 3.f, maxd);
        float rl = delay_read_cubic(&e->dl, d), rr = delay_read_cubic(&e->dr, d);
        e->lpl += a * (rl - e->lpl);
        e->lpr += a * (rr - e->lpr);
        delay_write(&e->dl, soft_clip(l[i] + v[1] * e->lpl));
        delay_write(&e->dr, soft_clip(r[i] + v[1] * e->lpr));
        l[i] = l[i] * dry + e->lpl * e->g * wet;
        r[i] = r[i] * dry + e->lpr * e->g * wet;
    }
}

const FxDef FX_DUCK_ECHO = {
    .key = "duck_echo", .name = "DUCK ECHO", .about = "Echoes that bloom out when you stop playing",
    .category = CAT_DELAY, .nparams = 6,
    .p = {
        { "TIME",     80.f, 2000.f, 600.f, CURVE_EXP, UNIT_MS },
        { "FEEDBACK", 0.f, 0.95f, 0.55f, CURVE_LIN, UNIT_PCT },
        { "DUCK",     0.f, 1.f, 0.85f, CURVE_LIN, UNIT_PCT },
        { "RELEASE",  50.f, 2000.f, 400.f, CURVE_EXP, UNIT_MS },
        { "TONE",     1200.f, 14000.f, 5000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",      0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = 0, .load = 0.25f,
    .create = duck_create, .destroy = duck_destroy, .process = duck_process, .reset = duck_reset,
};
