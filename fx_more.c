/* SKIFF - batch 5. Ideas from favourite pedals: CASCADE (Meris Hedra), LAYERS (tape
 * loops), SPLIT TREM (harmonic tremolo), SLICER (Boss Slicer), MICRO LOOP (Chase
 * Bliss MOOD), ARPEGGIO (Hologram Dream Sequence), BRAKE (tape stop), SHADOW
 * (Meris Enzo / EQD Data Corrupter). And some that don't exist as pedals:
 * PENDULUM, UNDERWATER, HORIZON, SYMPATHY, REPLY, SHEPARD.
 * All of them are light on the processor. */
#include <stdlib.h>
#include "fx.h"
#include "dsp.h"

static inline float smooth01(float t) { t = clampf(t, 0.f, 1.f); return t * t * (3.f - 2.f * t); }

/* ---------- a small pitch listener shared by SHADOW and SYMPATHY ----------
 * YIN on a quarter-rate copy of the input, about 47 times a second. */

#define TR_DS 4
#define TR_BUF 1024
#define TR_WIN 400
#define TR_TMIN 12
#define TR_TMAX 300

typedef struct {
    float sr;
    float ring[TR_BUF];
    int rw, acc_n, since;
    float acc, env;
    float d[TR_TMAX + 1];
} Tracker;

static void tr_init(Tracker *t, float sr) { memset(t, 0, sizeof(*t)); t->sr = sr; }

static float tr_detect(Tracker *b)
{
    float x[TR_WIN + TR_TMAX];
    int start = b->rw - (TR_WIN + TR_TMAX);
    float e = 0;
    for (int i = 0; i < TR_WIN + TR_TMAX; i++) { x[i] = b->ring[(start + i) & (TR_BUF - 1)]; e += x[i] * x[i]; }
    if (e / (TR_WIN + TR_TMAX) < 1e-5f) return 0;
    float run = 0;
    b->d[0] = 1;
    for (int t = 1; t <= TR_TMAX; t++) {
        float s = 0;
        if (t >= TR_TMIN - 1)
            for (int j = 0; j < TR_WIN; j++) { float q = x[j] - x[j + t]; s += q * q; }
        else {
            for (int j = 0; j < TR_WIN; j += 4) { float q = x[j] - x[j + t]; s += q * q; }
            s *= 4.f;
        }
        run += s;
        b->d[t] = run > 0 ? s * (float)t / run : 1.f;
    }
    for (int t = TR_TMIN; t < TR_TMAX; t++)
        if (b->d[t] < 0.15f) {
            while (t + 1 < TR_TMAX && b->d[t + 1] < b->d[t]) t++;
            float a = b->d[t - 1], c = b->d[t + 1], den = a - 2.f * b->d[t] + c;
            float tt = (float)t + (fabsf(den) > 1e-9f ? 0.5f * (a - c) / den : 0.f);
            return b->sr / TR_DS / tt;
        }
    return 0;
}

/* Feed one sample. Returns 1 when a new reading is ready in *hz (0 = no clear pitch). */
static inline int tr_feed(Tracker *b, float x, float *hz)
{
    float ax = fabsf(x);
    b->env += (ax - b->env) * (ax > b->env ? 0.01f : 0.0002f);
    b->acc += x;
    if (++b->acc_n < TR_DS) return 0;
    b->ring[b->rw] = b->acc / TR_DS;
    b->rw = (b->rw + 1) & (TR_BUF - 1);
    b->acc = 0; b->acc_n = 0;
    if (++b->since < 256) return 0;
    b->since = 0;
    *hz = b->env > 0.006f ? tr_detect(b) : 0.f;
    return 1;
}

/* ======================= CASCADE ======================= */
/* After the Meris Hedra: three harmony voices that arrive one after another,
 * so a single held note falls into a gentle arpeggio. FEEDBACK brings the
 * whole cascade round again. */

static const char *const CC_CHORDS[] = { "MAJOR", "MINOR", "SUS", "FIFTHS", "OCTAVES", "FALLING" };
static const float CC_SEMI[6][3] = { { 4, 7, 12 }, { 3, 7, 12 }, { 5, 7, 12 }, { 7, 12, 19 }, { 12, 24, -12 }, { -5, -12, -17 } };

typedef struct {
    float sr;
    Delay d;
    PitchShift ps[3];
    float t_s, lp[3], fbl;
} Cascade;

static void *cc_create(float sr)
{
    Cascade *c = calloc(1, sizeof(Cascade));
    if (!c) return NULL;
    c->sr = sr;
    int ok = delay_init(&c->d, (int)(4.8f * sr));
    for (int k = 0; k < 3; k++) ok &= pitch_init(&c->ps[k], 0.07f * sr);
    if (!ok) { delay_free(&c->d); for (int k = 0; k < 3; k++) delay_free(&c->ps[k].d); free(c); return NULL; }
    c->t_s = -1;
    return c;
}
static void cc_destroy(void *st) { Cascade *c = st; delay_free(&c->d); for (int k = 0; k < 3; k++) delay_free(&c->ps[k].d); free(c); }
static void cc_reset(void *st)
{
    Cascade *c = st;
    delay_clear(&c->d);
    for (int k = 0; k < 3; k++) { delay_clear(&c->ps[k].d); c->lp[k] = 0; }
    c->fbl = 0;
}

static void cc_process(void *st, float *l, float *r, int n, const float *v)
{
    Cascade *c = st;
    /* v: time ms, chord, feedback, tone, mix */
    float target = v[0] * c->sr / 1000.f;
    if (c->t_s < 0) c->t_s = target;
    int ch = (int)v[1];
    float ratio[3];
    for (int k = 0; k < 3; k++) ratio[k] = exp2f(CC_SEMI[ch][k] / 12.f);
    float fb = v[2], a = onepole_coef(v[3], c->sr), glide = onepole_coef(4.f, c->sr);
    float maxd = (float)delay_size(&c->d) - 8.f;
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    static const float PAN_L[3] = { 0.85f, 0.35f, 0.6f }, PAN_R[3] = { 0.35f, 0.85f, 0.6f };
    for (int i = 0; i < n; i++) {
        c->t_s += (target - c->t_s) * glide;
        float x = 0.5f * (l[i] + r[i]);
        /* the cascade comes round again at its own pitch, never stacking higher */
        float back = delay_read(&c->d, clampf(4.f * c->t_s, 2.f, maxd));
        c->fbl += a * (back - c->fbl);
        delay_write(&c->d, soft_clip(x + fb * c->fbl));
        float ol = 0, orr = 0;
        for (int k = 0; k < 3; k++) {
            float s = delay_read(&c->d, clampf((float)(k + 1) * c->t_s, 2.f, maxd));
            s = pitch_tick(&c->ps[k], s, ratio[k]);
            c->lp[k] += a * (s - c->lp[k]);
            ol += c->lp[k] * PAN_L[k];
            orr += c->lp[k] * PAN_R[k];
        }
        l[i] = l[i] * dry + ol * wet * 0.8f;
        r[i] = r[i] * dry + orr * wet * 0.8f;
    }
}

const FxDef FX_CASCADE = {
    .key = "cascade", .name = "CASCADE", .about = "Harmonies that fall in one after another",
    .category = CAT_DELAY, .nparams = 5,
    .p = {
        { "TIME",     60.f, 1200.f, 350.f, CURVE_EXP, UNIT_MS },
        { "CHORD",    0.f, 5.f, 0.f, CURVE_LIN, UNIT_LABEL, CC_CHORDS, 6 },
        { "FEEDBACK", 0.f, 0.85f, 0.35f, CURVE_LIN, UNIT_PCT },
        { "TONE",     1500.f, 12000.f, 5000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",      0.f, 1.f, 0.45f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = 0, .load = 0.2f,
    .create = cc_create, .destroy = cc_destroy, .process = cc_process, .reset = cc_reset,
};

/* ======================= LAYERS ======================= */
/* After Fripp and Eno's tape loops and the Volante's sound-on-sound: a long
 * loop where every pass fades and softens a little, so what you play builds
 * into a slowly changing drone. X clears it. */

typedef struct {
    float sr;
    Delay dl, dr;
    float len_s, lp_l, lp_r, hp_l, hp_r;
    int clearing;
    float wet_g;
    Wander wow;
} Layers;

static void *ly_create(float sr)
{
    Layers *y = calloc(1, sizeof(Layers));
    if (!y) return NULL;
    y->sr = sr;
    if (!delay_init(&y->dl, (int)(41.f * sr)) || !delay_init(&y->dr, (int)(41.f * sr))) {
        delay_free(&y->dl); delay_free(&y->dr); free(y); return NULL;
    }
    y->len_s = -1;
    y->wet_g = 1.f;
    wander_init(&y->wow, 0x1A7E5);
    return y;
}
static void ly_destroy(void *st) { Layers *y = st; delay_free(&y->dl); delay_free(&y->dr); free(y); }
static void ly_reset(void *st)
{
    Layers *y = st;
    delay_clear(&y->dl); delay_clear(&y->dr);
    y->lp_l = y->lp_r = y->hp_l = y->hp_r = 0;
    y->clearing = 0; y->wet_g = 1.f;
}
static void ly_act(void *st) { Layers *y = st; y->clearing = (int)(y->len_s > 0 ? y->len_s : y->sr) + 64; }
static int  ly_active(void *st) { return ((Layers *)st)->clearing > 0; }

static void ly_process(void *st, float *l, float *r, int n, const float *v)
{
    Layers *y = st;
    /* v: length s, keep, soften hz, mix */
    float target = v[0] * y->sr;
    if (y->len_s < 0) y->len_s = target;
    float keep = v[1], a_lp = onepole_coef(v[2], y->sr), a_hp = onepole_coef(30.f, y->sr);
    float glide = onepole_coef(0.5f, y->sr), winc = 0.4f / y->sr, wdep = 0.0006f * y->sr;
    float gstep = 1.f / (0.05f * y->sr), maxd = (float)delay_size(&y->dl) - 8.f;
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    for (int i = 0; i < n; i++) {
        y->len_s += (target - y->len_s) * glide;   /* changing LENGTH slides like tape */
        float d = clampf(y->len_s + wander_step(&y->wow, winc) * wdep, 4.f, maxd);
        float rl = delay_read(&y->dl, d), rr = delay_read(&y->dr, d);
        float k = keep;
        if (y->clearing > 0) { y->clearing--; k = 0.f; y->wet_g = fmaxf(0.f, y->wet_g - gstep); }
        else y->wet_g = fminf(1.f, y->wet_g + gstep);
        /* each pass a little softer and quieter */
        y->lp_l += a_lp * (rl - y->lp_l); y->lp_r += a_lp * (rr - y->lp_r);
        y->hp_l += a_hp * (y->lp_l - y->hp_l); y->hp_r += a_hp * (y->lp_r - y->hp_r);
        delay_write(&y->dl, soft_clip(l[i] + k * (y->lp_l - y->hp_l)));
        delay_write(&y->dr, soft_clip(r[i] + k * (y->lp_r - y->hp_r)));
        l[i] = l[i] * dry + rl * wet * y->wet_g;
        r[i] = r[i] * dry + rr * wet * y->wet_g;
    }
}

const FxDef FX_LAYERS = {
    .key = "layers", .name = "LAYERS", .about = "A long loop that builds layers as it fades",
    .category = CAT_DELAY, .nparams = 4,
    .p = {
        { "LENGTH", 2.f, 40.f, 12.f, CURVE_EXP, UNIT_SEC },
        { "KEEP",   0.3f, 0.98f, 0.85f, CURVE_LIN, UNIT_PCT },
        { "SOFTEN", 800.f, 16000.f, 5000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",    0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .action = "CLEAR", .load = 0.08f,
    .create = ly_create, .destroy = ly_destroy, .process = ly_process, .reset = ly_reset,
    .act = ly_act, .active = ly_active,
};

/* ======================= SPLIT TREM ======================= */
/* A harmonic tremolo, like old brownface amps and EQD's Night Wire: the lows
 * and highs pulse in turn, for a watery, almost phaser-like throb. */

typedef struct { float sr, ph; Svf a, b; } SplitTrem;

static void *st_create(float sr) { SplitTrem *t = calloc(1, sizeof(SplitTrem)); if (t) t->sr = sr; return t; }
static void st_destroy(void *st) { free(st); }

static void st_process(void *st, float *l, float *r, int n, const float *v)
{
    SplitTrem *t = st;
    /* v: cycle ms, depth, cross hz */
    float inc = 1000.f / (v[0] * t->sr), depth = v[1];
    svf_set(&t->a, v[2], 0.3f, t->sr);
    svf_set(&t->b, v[2], 0.3f, t->sr);
    for (int i = 0; i < n; i++) {
        t->ph += inc;
        if (t->ph >= 1.f) t->ph -= 1.f;
        float s = sinf(TAU * t->ph);
        float gl = 1.f - depth * (0.5f + 0.5f * s), gh = 1.f - depth * (0.5f - 0.5f * s);
        float ll = svf_tick(&t->a, l[i], NULL, NULL), lr = svf_tick(&t->b, r[i], NULL, NULL);
        float hl = l[i] - ll, hr = r[i] - lr;   /* the two halves always add back up to the whole */
        float mk = 1.f + 0.4f * depth;   /* keeps the level steady as it pulses */
        l[i] = (ll * gl + hl * gh) * mk;
        r[i] = (lr * gl + hr * gh) * mk;
    }
}

const FxDef FX_SPLIT_TREM = {
    .key = "split_trem", .name = "SPLIT TREM", .about = "Lows and highs pulse in turn, like water",
    .category = CAT_MOD, .nparams = 3,
    .p = {
        { "CYCLE", 100.f, 8000.f, 900.f, CURVE_EXP, UNIT_MS },
        { "DEPTH", 0.f, 1.f, 0.75f, CURVE_LIN, UNIT_PCT },
        { "CROSS", 200.f, 2000.f, 700.f, CURVE_EXP, UNIT_HZ },
    },
    .has_tail = 0, .tap_param = 0, .load = 0.04f,
    .create = st_create, .destroy = st_destroy, .process = st_process,
};

/* ======================= SLICER ======================= */
/* After the Boss Slicer: the sound is chopped in rhythmic patterns locked to
 * your tapped tempo, with soft edges so it pulses rather than clicks. */

static const char *const SL_PATTERNS[] = { "PULSE", "HEART", "SWING", "SPARSE", "TRAIN", "BUILD" };
static const unsigned SL_BITS[6] = { 0xAAAA, 0xC0C0, 0xB6B6, 0x8240, 0xEEEC, 0x88AF };

typedef struct { float sr, ph, g; int step; } Slicer;

static void *sl_create(float sr) { Slicer *s = calloc(1, sizeof(Slicer)); if (s) { s->sr = sr; s->g = 1.f; } return s; }
static void sl_destroy(void *st) { free(st); }
static void sl_reset(void *st) { Slicer *s = st; s->ph = 0; s->step = 0; s->g = 1.f; }

static void sl_process(void *st, float *l, float *r, int n, const float *v)
{
    Slicer *s = st;
    /* v: step ms, pattern, soft ms, depth */
    float inc = 1000.f / (v[0] * s->sr), a = 1.f - expf(-1.f / (v[2] * 0.001f * s->sr * 0.5f));
    unsigned bits = SL_BITS[(int)v[1] % 6];
    float floor_ = 1.f - v[3];
    for (int i = 0; i < n; i++) {
        s->ph += inc;
        if (s->ph >= 1.f) { s->ph -= 1.f; s->step = (s->step + 1) & 15; }
        int on = (bits >> (15 - s->step)) & 1;
        float want = on && s->ph < 0.85f ? 1.f : floor_;   /* every open step closes a little before the next */
        s->g += (want - s->g) * a;
        l[i] *= s->g;
        r[i] *= s->g;
    }
}

const FxDef FX_SLICER = {
    .key = "slicer", .name = "SLICER", .about = "Chops the sound in soft rhythmic patterns",
    .category = CAT_MOD, .nparams = 4,
    .p = {
        { "STEP",    40.f, 1000.f, 160.f, CURVE_EXP, UNIT_MS },
        { "PATTERN", 0.f, 5.f, 0.f, CURVE_LIN, UNIT_LABEL, SL_PATTERNS, 6 },
        { "SOFT",    2.f, 80.f, 20.f, CURVE_EXP, UNIT_MS },
        { "DEPTH",   0.f, 1.f, 0.85f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = 0, .load = 0.02f,
    .create = sl_create, .destroy = sl_destroy, .process = sl_process, .reset = sl_reset,
};

/* ======================= PENDULUM ======================= */
/* Every new note gives a pendulum a push: the sound swings across the stereo
 * field with a slight sway of pitch, slowing until it settles in the middle. */

typedef struct {
    float sr;
    Delay dl, dr;
    float x, vel, ef, es;
    int holdoff;
    float dir;
} Pendulum;

static void *pd_create(float sr)
{
    Pendulum *p = calloc(1, sizeof(Pendulum));
    if (!p) return NULL;
    p->sr = sr;
    if (!delay_init(&p->dl, (int)(0.02f * sr)) || !delay_init(&p->dr, (int)(0.02f * sr))) {
        delay_free(&p->dl); delay_free(&p->dr); free(p); return NULL;
    }
    p->dir = 1.f;
    return p;
}
static void pd_destroy(void *st) { Pendulum *p = st; delay_free(&p->dl); delay_free(&p->dr); free(p); }
static void pd_reset(void *st) { Pendulum *p = st; delay_clear(&p->dl); delay_clear(&p->dr); p->x = p->vel = p->ef = p->es = 0; }

static void pd_process(void *st, float *l, float *r, int n, const float *v)
{
    Pendulum *p = st;
    /* v: swing s, settle s, width, sway */
    float sr = p->sr, w = TAU / v[0], c = 2.f / v[1], dt = 1.f / sr;
    float fa = onepole_coef(300.f, sr), fr = onepole_coef(15.f, sr), sa = onepole_coef(2.f, sr);
    float width = v[2], sway = v[3] * 0.002f * sr;
    for (int i = 0; i < n; i++) {
        float ax = fmaxf(fabsf(l[i]), fabsf(r[i]));
        p->ef += (ax - p->ef) * (ax > p->ef ? fa : fr);
        p->es += (p->ef - p->es) * sa;
        if (p->holdoff > 0) p->holdoff--;
        else if (p->ef > 0.01f && p->ef > 1.6f * p->es) {   /* a new note: push the pendulum */
            p->vel += p->dir * w * 0.9f;
            p->dir = -p->dir;
            p->holdoff = (int)(0.3f * sr);
        }
        p->vel += (-w * w * p->x - c * p->vel) * dt;
        p->x += p->vel * dt;
        p->x = clampf(p->x, -1.f, 1.f);
        float pan = p->x * width;   /* -1 left .. +1 right */
        float a = (pan + 1.f) * 0.25f * PI_F;
        float gl = cosf(a) * 1.4142f, gr = sinf(a) * 1.4142f;
        delay_write(&p->dl, l[i]);
        delay_write(&p->dr, r[i]);
        float d = 2.f + sway * (1.f + p->x);
        float m = 0.5f * (delay_read(&p->dl, d) + delay_read(&p->dr, d));
        float side = 0.5f * (l[i] - r[i]) * (1.f - fabsf(pan));
        l[i] = m * gl + side;
        r[i] = m * gr - side;
    }
}

const FxDef FX_PENDULUM = {
    .key = "pendulum", .name = "PENDULUM", .about = "Each note swings side to side, then settles",
    .category = CAT_MOD, .nparams = 4,
    .p = {
        { "SWING",  0.6f, 8.f, 2.5f, CURVE_EXP, UNIT_SEC },
        { "SETTLE", 1.f, 30.f, 6.f, CURVE_EXP, UNIT_SEC },
        { "WIDTH",  0.f, 1.f, 0.8f, CURVE_LIN, UNIT_PCT },
        { "SWAY",   0.f, 1.f, 0.35f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.04f,
    .create = pd_create, .destroy = pd_destroy, .process = pd_process, .reset = pd_reset,
};

/* ======================= UNDERWATER ======================= */
/* Muffled, slowly wobbling, with soft bubbles rising when you play louder. */

#define UW_B 6
typedef struct { float f, a, age, life, gl, gr, ph; } Bubble;

typedef struct {
    float sr;
    Svf f_l, f_r;
    Delay dl, dr;
    Wander w1, w2;
    float env;
    Bubble b[UW_B];
    Rng rng;
} Underwater;

static void *uw_create(float sr)
{
    Underwater *u = calloc(1, sizeof(Underwater));
    if (!u) return NULL;
    u->sr = sr;
    if (!delay_init(&u->dl, (int)(0.03f * sr)) || !delay_init(&u->dr, (int)(0.03f * sr))) {
        delay_free(&u->dl); delay_free(&u->dr); free(u); return NULL;
    }
    wander_init(&u->w1, 0x0CEA);
    wander_init(&u->w2, 0xB0BB1E);
    rng_seed(&u->rng, 0xB0B1);
    return u;
}
static void uw_destroy(void *st) { Underwater *u = st; delay_free(&u->dl); delay_free(&u->dr); free(u); }
static void uw_reset(void *st)
{
    Underwater *u = st;
    delay_clear(&u->dl); delay_clear(&u->dr);
    memset(&u->f_l, 0, sizeof(Svf)); memset(&u->f_r, 0, sizeof(Svf));
    for (int k = 0; k < UW_B; k++) u->b[k].a = 0;
    u->env = 0;
}

static void uw_process(void *st, float *l, float *r, int n, const float *v)
{
    Underwater *u = st;
    /* v: depth, waves, bubbles, mix */
    float sr = u->sr;
    float drift = 1.f + 0.2f * wander_step(&u->w2, (float)n * 0.05f / sr);
    float cut = 3000.f * powf(0.12f, v[0]) * drift;
    svf_set(&u->f_l, cut, 0.35f, sr);
    svf_set(&u->f_r, cut, 0.35f, sr);
    float wdep = v[1] * 0.003f * sr, winc = 0.35f / sr, ea = onepole_coef(20.f, sr), er = onepole_coef(3.f, sr);
    float spawn = v[2] * 6.f / sr;
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    for (int i = 0; i < n; i++) {
        float ax = fmaxf(fabsf(l[i]), fabsf(r[i]));
        u->env += (ax - u->env) * (ax > u->env ? ea : er);
        float wb = wander_step(&u->w1, winc);
        delay_write(&u->dl, l[i]); delay_write(&u->dr, r[i]);
        float xl = delay_read(&u->dl, 3.f + wdep * (1.f + wb)), xr = delay_read(&u->dr, 3.f + wdep * (1.f - wb));
        xl = svf_tick(&u->f_l, xl, NULL, NULL);
        xr = svf_tick(&u->f_r, xr, NULL, NULL);
        /* bubbles: more of them the louder you play */
        if (rng_f(&u->rng) < spawn * fminf(1.f, u->env * 12.f)) {
            for (int k = 0; k < UW_B; k++) if (u->b[k].a <= 0.f) {
                Bubble *b = &u->b[k];
                b->f = 280.f + 600.f * rng_f(&u->rng);
                b->life = (0.06f + 0.1f * rng_f(&u->rng)) * sr;
                b->age = 0; b->a = 1.f; b->ph = 0;
                float pn = rng_bi(&u->rng) * 0.8f;
                b->gl = 1.f - fmaxf(0.f, pn); b->gr = 1.f + fminf(0.f, pn);
                break;
            }
        }
        float bl = 0, br = 0;
        for (int k = 0; k < UW_B; k++) {
            Bubble *b = &u->b[k];
            if (b->a <= 0.f) continue;
            float t = b->age / b->life;
            float f = b->f * exp2f(1.3f * t);   /* rises as it goes */
            b->ph += f / sr;
            if (b->ph >= 1.f) b->ph -= 1.f;
            float e = sinf(PI_F * t);
            e *= e;
            float s = sinf(TAU * b->ph) * e * 0.05f * v[2];
            bl += s * b->gl; br += s * b->gr;
            b->age += 1.f;
            if (b->age >= b->life) b->a = 0.f;
        }
        l[i] = l[i] * dry + (xl * 1.15f + bl) * wet;
        r[i] = r[i] * dry + (xr * 1.15f + br) * wet;
    }
}

const FxDef FX_UNDERWATER = {
    .key = "underwater", .name = "UNDERWATER", .about = "Muffled and wobbly, with rising bubbles",
    .category = CAT_FILTER, .nparams = 4,
    .p = {
        { "DEPTH",   0.f, 1.f, 0.6f, CURVE_LIN, UNIT_PCT },
        { "WAVES",   0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
        { "BUBBLES", 0.f, 1.f, 0.4f, CURVE_LIN, UNIT_PCT },
        { "MIX",     0.f, 1.f, 0.85f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.06f,
    .create = uw_create, .destroy = uw_destroy, .process = uw_process, .reset = uw_reset,
};

/* ======================= HORIZON ======================= */
/* One control moves the sound from right beside you to far across a valley:
 * quieter, darker, hazier, narrower and a little later. WANDER lets it drift
 * between near and far by itself. */

typedef struct {
    float sr, d_s;
    Delay pl, pr;
    Allpass ap_l[4], ap_r[4];
    float a1l, a2l, a1r, a2r;
    Wander w;
} Horizon;

static void *hz_create(float sr)
{
    Horizon *h = calloc(1, sizeof(Horizon));
    if (!h) return NULL;
    h->sr = sr;
    static const float AP[4] = { 7.1f, 11.3f, 17.9f, 23.7f };
    int ok = delay_init(&h->pl, (int)(0.1f * sr)) && delay_init(&h->pr, (int)(0.1f * sr));
    for (int k = 0; k < 4; k++) {
        int nl = (int)(AP[k] * sr / 1000.f), nr = (int)(AP[k] * 1.09f * sr / 1000.f);
        ok &= delay_init(&h->ap_l[k].d, nl + 4) && delay_init(&h->ap_r[k].d, nr + 4);
        h->ap_l[k].len = nl; h->ap_r[k].len = nr;
    }
    if (!ok) {
        delay_free(&h->pl); delay_free(&h->pr);
        for (int k = 0; k < 4; k++) { delay_free(&h->ap_l[k].d); delay_free(&h->ap_r[k].d); }
        free(h); return NULL;
    }
    h->d_s = -1;
    wander_init(&h->w, 0x40214);
    return h;
}
static void hz_destroy(void *st)
{
    Horizon *h = st;
    delay_free(&h->pl); delay_free(&h->pr);
    for (int k = 0; k < 4; k++) { delay_free(&h->ap_l[k].d); delay_free(&h->ap_r[k].d); }
    free(h);
}
static void hz_reset(void *st)
{
    Horizon *h = st;
    delay_clear(&h->pl); delay_clear(&h->pr);
    for (int k = 0; k < 4; k++) { delay_clear(&h->ap_l[k].d); delay_clear(&h->ap_r[k].d); }
    h->a1l = h->a2l = h->a1r = h->a2r = 0;
}

static void hz_process(void *st, float *l, float *r, int n, const float *v)
{
    Horizon *h = st;
    /* v: distance, wander, haze */
    float sr = h->sr;
    float target = clampf(v[0] + v[1] * 0.45f * wander_step(&h->w, (float)n * 0.04f / sr), 0.f, 1.f);
    if (h->d_s < 0) h->d_s = target;
    h->d_s += (target - h->d_s) * (1.f - expf(-(float)n / (2.f * sr)));
    float d = h->d_s, nf = 1.f - d;
    /* it sounds farther away long before it gets much quieter */
    float a = onepole_coef(500.f + 17500.f * nf * nf, sr);
    float gain = 1.f - 0.55f * d * d, pre = 2.f + d * 0.06f * sr, g = 0.65f * v[2] * d;
    float diff = v[2] * d, side_k = 1.f - 0.7f * d;
    for (int i = 0; i < n; i++) {
        delay_write(&h->pl, l[i]); delay_write(&h->pr, r[i]);
        float xl = delay_read(&h->pl, pre), xr = delay_read(&h->pr, pre);
        h->a1l += a * (xl - h->a1l); h->a2l += a * (h->a1l - h->a2l);
        h->a1r += a * (xr - h->a1r); h->a2r += a * (h->a1r - h->a2r);
        float hl = h->a2l, hr = h->a2r;
        for (int k = 0; k < 4; k++) { hl = allpass_tick(&h->ap_l[k], hl, g); hr = allpass_tick(&h->ap_r[k], hr, g); }
        float ol = h->a2l + (hl - h->a2l) * diff, orr = h->a2r + (hr - h->a2r) * diff;
        float mid = 0.5f * (ol + orr), side = 0.5f * (ol - orr) * side_k;
        l[i] = (mid + side) * gain;
        r[i] = (mid - side) * gain;
    }
}

const FxDef FX_HORIZON = {
    .key = "horizon", .name = "HORIZON", .about = "Moves the sound from near to far away",
    .category = CAT_TEXTURE, .nparams = 3,
    .p = {
        { "DISTANCE", 0.f, 1.f, 0.4f, CURVE_LIN, UNIT_PCT },
        { "WANDER",   0.f, 1.f, 0.3f, CURVE_LIN, UNIT_PCT },
        { "HAZE",     0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 0.08f,
    .create = hz_create, .destroy = hz_destroy, .process = hz_process, .reset = hz_reset,
};

/* ======================= MICRO LOOP ======================= */
/* After the Chase Bliss MOOD: it's always listening. X catches the last
 * moment as a small loop, which can play at half speed or backwards.
 * X again lets it go. */

static const char *const ML_SPEEDS[] = { "NORMAL", "HALF", "BACKWARD", "HALF BACK" };
static const float ML_RATE[4] = { 1.f, 0.5f, -1.f, -0.5f };
#define ML_MAX 4.1f
#define ML_XF 0.02f

typedef struct {
    float sr;
    Delay rl, rr;
    float *bl, *br;
    int len, xf, want_len;
    long heard;               /* samples recorded since it last woke up */
    volatile int held, pending;
    float pos, env;
} MicroLoop;

static void *ml_create(float sr)
{
    MicroLoop *m = calloc(1, sizeof(MicroLoop));
    if (!m) return NULL;
    m->sr = sr;
    int cap = (int)((ML_MAX + ML_XF) * sr) + 8;
    m->bl = calloc((size_t)cap, sizeof(float));
    m->br = calloc((size_t)cap, sizeof(float));
    int ok = m->bl && m->br && delay_init(&m->rl, cap + 16) && delay_init(&m->rr, cap + 16);
    if (!ok) { free(m->bl); free(m->br); delay_free(&m->rl); delay_free(&m->rr); free(m); return NULL; }
    m->xf = (int)(ML_XF * sr);
    m->want_len = (int)(1.5f * sr);
    return m;
}
static void ml_destroy(void *st) { MicroLoop *m = st; free(m->bl); free(m->br); delay_free(&m->rl); delay_free(&m->rr); free(m); }
static void ml_reset(void *st) { MicroLoop *m = st; delay_clear(&m->rl); delay_clear(&m->rr); m->held = 0; m->pending = 0; m->env = 0; m->heard = 0; }
static void ml_catch(MicroLoop *m)
{
    int len = m->want_len, tot = len + m->xf;
    for (int k = 0; k < tot; k++) {   /* oldest first; the first xf samples are run-in for the loop seam */
        m->bl[k] = delay_tap(&m->rl, tot - k);
        m->br[k] = delay_tap(&m->rr, tot - k);
    }
    m->len = len;
    m->pos = 0;
    m->held = 1;
    m->pending = 0;
}
static void ml_act(void *st)
{
    MicroLoop *m = st;
    if (m->pending) { m->pending = 0; return; }
    /* just switched on and hasn't heard a whole loop yet: wait until it has */
    if (!m->held && m->heard < m->want_len + m->xf) { m->pending = 1; return; }
    if (!m->held) ml_catch(m);
    else m->held = 0;
}
static void ml_bypass(void *st) { MicroLoop *m = st; m->held = 0; m->pending = 0; m->heard = 0; }
static int  ml_active(void *st) { MicroLoop *m = st; return m->held || m->pending; }

static inline float ml_read(const float *b, int len, int xf, float pos)
{
    int i = (int)pos;
    float f = pos - (float)i;
    float a = b[xf + i], c = b[xf + (i + 1 < len ? i + 1 : 0)];
    float s = a + (c - a) * f;
    if (i >= len - xf) {   /* blend the end of the loop into the run-in before its start */
        float t = (pos - (float)(len - xf)) / (float)xf;
        int j = i - (len - xf);
        float s2 = b[j] + (b[j + 1 < xf ? j + 1 : j] - b[j]) * f;
        s = s * (1.f - t) + s2 * t;
    }
    return s;
}

static void ml_process(void *st, float *l, float *r, int n, const float *v)
{
    MicroLoop *m = st;
    /* v: length s, speed, level, dry */
    m->want_len = (int)(clampf(v[0], 0.25f, ML_MAX - 0.05f) * m->sr);
    float rate = ML_RATE[(int)v[1] & 3], step = 1.f / (0.15f * m->sr), level = v[2], dryg = v[3];
    for (int i = 0; i < n; i++) {
        delay_write(&m->rl, l[i]);
        delay_write(&m->rr, r[i]);
        if (m->heard < 1L << 30) m->heard++;
        if (m->pending && m->heard >= m->want_len + m->xf) ml_catch(m);
        m->env = clampf(m->env + (m->held ? step : -step * 0.5f), 0.f, 1.f);
        float ol = 0, orr = 0;
        if (m->env > 0.f && m->len > m->xf * 2) {
            ol = ml_read(m->bl, m->len, m->xf, m->pos);
            orr = ml_read(m->br, m->len, m->xf, m->pos);
            m->pos += rate;
            float L = (float)m->len;
            if (m->pos >= L) m->pos -= L;
            if (m->pos < 0.f) m->pos += L;
            float e = smooth01(m->env) * level;
            ol *= e; orr *= e;
        }
        l[i] = l[i] * dryg + ol;
        r[i] = r[i] * dryg + orr;
    }
}

const FxDef FX_MICRO_LOOP = {
    .key = "micro_loop", .name = "MICRO LOOP", .about = "X catches the last moment as a small loop",
    .category = CAT_STRANGE, .nparams = 4,
    .p = {
        { "LENGTH", 0.25f, 4.f, 1.5f, CURVE_EXP, UNIT_SEC },
        { "SPEED",  0.f, 3.f, 0.f, CURVE_LIN, UNIT_LABEL, ML_SPEEDS, 4 },
        { "LEVEL",  0.f, 1.5f, 1.f, CURVE_LIN, UNIT_PCT },
        { "DRY",    0.f, 1.f, 1.f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .action = "LOOP", .load = 0.05f,
    .create = ml_create, .destroy = ml_destroy, .process = ml_process, .reset = ml_reset,
    .act = ml_act, .bypass = ml_bypass, .active = ml_active,
};

/* ======================= ARPEGGIO ======================= */
/* After Hologram's Dream Sequence: a tap-tempo pattern steps your sound
 * through octaves and fifths, so one held pad becomes a gentle arpeggio. */

static const char *const AR_PATTERNS[] = { "RISE", "FALL", "BOUNCE", "WIDE", "FIFTHS" };
static const float AR_SEMI[5][4] = { { 0, 7, 12, 19 }, { 19, 12, 7, 0 }, { 0, 12, 7, 12 }, { -12, 0, 7, 12 }, { 0, 7, 0, -5 } };

typedef struct {
    float sr;
    PitchShift ps[2];
    float ratio[2];
    int cur, step;
    float ph, xf;      /* step phase 0..1, crossfade toward the current head */
    float pan;
} Arpeggio;

static void *ar_create(float sr)
{
    Arpeggio *a = calloc(1, sizeof(Arpeggio));
    if (!a) return NULL;
    a->sr = sr;
    if (!pitch_init(&a->ps[0], 0.06f * sr) || !pitch_init(&a->ps[1], 0.06f * sr)) {
        delay_free(&a->ps[0].d); delay_free(&a->ps[1].d); free(a); return NULL;
    }
    a->ratio[0] = a->ratio[1] = 1.f;
    a->xf = 1.f;
    return a;
}
static void ar_destroy(void *st) { Arpeggio *a = st; delay_free(&a->ps[0].d); delay_free(&a->ps[1].d); free(a); }
static void ar_reset(void *st) { Arpeggio *a = st; delay_clear(&a->ps[0].d); delay_clear(&a->ps[1].d); a->ph = 0; a->step = 0; }

static void ar_process(void *st, float *l, float *r, int n, const float *v)
{
    Arpeggio *a = st;
    /* v: step ms, pattern, gate, mix */
    float sr = a->sr, inc = 1000.f / (v[0] * sr), gate = v[2];
    int pat = (int)v[1] % 5;
    float xstep = 1.f / (0.03f * sr), att = 0.012f / (v[0] * 0.001f), rel = 0.05f / (v[0] * 0.001f);
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    for (int i = 0; i < n; i++) {
        a->ph += inc;
        if (a->ph >= 1.f) {   /* next step: the other head takes the new pitch and fades in */
            a->ph -= 1.f;
            a->step = (a->step + 1) & 3;
            a->cur ^= 1;
            a->ratio[a->cur] = exp2f(AR_SEMI[pat][a->step] / 12.f);
            a->xf = 0.f;
            a->pan = (a->step & 1) ? 0.3f : -0.3f;
        }
        a->xf = fminf(1.f, a->xf + xstep);
        float x = 0.5f * (l[i] + r[i]);
        float s0 = pitch_tick(&a->ps[a->cur], x, a->ratio[a->cur]);
        float s1 = pitch_tick(&a->ps[a->cur ^ 1], x, a->ratio[a->cur ^ 1]);
        float s = s0 * a->xf + s1 * (1.f - a->xf);
        /* each step: a soft rise, held for GATE of the step, then a soft fall */
        float e = fminf(1.f, a->ph / fmaxf(att, 1e-4f));
        if (a->ph > gate) e *= fmaxf(0.f, 1.f - (a->ph - gate) / fmaxf(rel, 1e-4f));
        e = smooth01(e);
        s *= e;
        l[i] = l[i] * dry + s * (1.f - a->pan) * wet;
        r[i] = r[i] * dry + s * (1.f + a->pan) * wet;
    }
}

const FxDef FX_ARPEGGIO = {
    .key = "arpeggio", .name = "ARPEGGIO", .about = "Steps your sound through octaves and fifths",
    .category = CAT_STRANGE, .nparams = 4,
    .p = {
        { "STEP",    80.f, 1500.f, 260.f, CURVE_EXP, UNIT_MS },
        { "PATTERN", 0.f, 4.f, 0.f, CURVE_LIN, UNIT_LABEL, AR_PATTERNS, 5 },
        { "GATE",    0.2f, 1.f, 0.85f, CURVE_LIN, UNIT_PCT },
        { "MIX",     0.f, 1.f, 0.6f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = 0, .load = 0.12f,
    .create = ar_create, .destroy = ar_destroy, .process = ar_process, .reset = ar_reset,
};

/* ======================= BRAKE ======================= */
/* Like a tape machine with the power cut: X slows the sound to a stop (or to
 * LOWEST speed), X again spins it back up, and it slips back to live. */

enum { BR_LIVE, BR_STOPPING, BR_HELD, BR_STARTING, BR_RETURN };

typedef struct {
    float sr;
    Delay dl, dr;
    double rp;           /* read position, samples behind the write head */
    int state;
    float u, speed, from, ret, lp_l, lp_r;
} Brake;

static void *br_create(float sr)
{
    Brake *b = calloc(1, sizeof(Brake));
    if (!b) return NULL;
    b->sr = sr;
    if (!delay_init(&b->dl, (int)(20.f * sr)) || !delay_init(&b->dr, (int)(20.f * sr))) {
        delay_free(&b->dl); delay_free(&b->dr); free(b); return NULL;
    }
    b->speed = 1.f;
    return b;
}
static void br_destroy(void *st) { Brake *b = st; delay_free(&b->dl); delay_free(&b->dr); free(b); }
static void br_reset(void *st) { Brake *b = st; delay_clear(&b->dl); delay_clear(&b->dr); b->state = BR_LIVE; b->speed = 1.f; b->rp = 0; }
static void br_act(void *st)
{
    Brake *b = st;
    if (b->state == BR_LIVE || b->state == BR_RETURN) { b->state = BR_STOPPING; b->u = 0; if (b->rp < 2.0) b->rp = 2.0; }
    else if (b->state == BR_STOPPING || b->state == BR_HELD) { b->state = BR_STARTING; b->u = 0; b->from = b->speed; }
}
static void br_bypass(void *st) { Brake *b = st; b->state = BR_LIVE; b->speed = 1.f; b->rp = 0; }
static int  br_active(void *st) { int s = ((Brake *)st)->state; return s == BR_STOPPING || s == BR_HELD || s == BR_STARTING; }

static void br_process(void *st, float *l, float *r, int n, const float *v)
{
    Brake *b = st;
    /* v: stop s, start s, lowest speed */
    float sr = b->sr, low = v[2];
    float stop_inc = 1.f / (v[0] * sr), start_inc = 1.f / (v[1] * sr), ret_inc = 1.f / (0.3f * sr);
    double maxlag = (double)delay_size(&b->dl) - 2.0 * sr;
    for (int i = 0; i < n; i++) {
        delay_write(&b->dl, l[i]);
        delay_write(&b->dr, r[i]);
        if (b->state == BR_LIVE) continue;
        if (b->state == BR_STOPPING) {
            b->u = fminf(1.f, b->u + stop_inc);
            b->speed = 1.f - (1.f - low) * smooth01(b->u);
            if (b->u >= 1.f) b->state = BR_HELD;
        } else if (b->state == BR_STARTING) {
            b->u = fminf(1.f, b->u + start_inc);
            b->speed = b->from + (1.f - b->from) * smooth01(b->u);
            if (b->u >= 1.f) { b->speed = 1.f; b->state = BR_RETURN; b->ret = 0; }
        } else if (b->state == BR_RETURN) {
            b->ret = fminf(1.f, b->ret + ret_inc);
        }
        /* the read head falls behind the live sound by (1 - speed) each sample */
        b->rp += 1.0 - (double)b->speed;
        if (b->rp > maxlag && b->state != BR_RETURN) { b->state = BR_RETURN; b->ret = 0; b->speed = 1.f; }
        float d = (float)b->rp + 1.f;
        float a = onepole_coef(200.f + 15000.f * b->speed * b->speed, sr);
        b->lp_l += a * (delay_read(&b->dl, d) - b->lp_l);
        b->lp_r += a * (delay_read(&b->dr, d) - b->lp_r);
        float g = sqrtf(fmaxf(b->speed, 0.f));   /* slower is quieter, and silent when it stops */
        float ol = b->lp_l * g, orr = b->lp_r * g;
        if (b->state == BR_RETURN) {   /* slip back to the live sound */
            float t = smooth01(b->ret);
            ol = ol * (1.f - t) + l[i] * t;
            orr = orr * (1.f - t) + r[i] * t;
            if (b->ret >= 1.f) { b->state = BR_LIVE; b->rp = 0; }
        }
        l[i] = ol;
        r[i] = orr;
    }
}

const FxDef FX_BRAKE = {
    .key = "brake", .name = "BRAKE", .about = "X slows the sound to a stop like old tape",
    .category = CAT_STRANGE, .nparams = 3,
    .p = {
        { "STOP",   0.2f, 8.f, 1.5f, CURVE_EXP, UNIT_SEC },
        { "SPIN UP", 0.2f, 8.f, 1.f, CURVE_EXP, UNIT_SEC },
        { "LOWEST", 0.f, 0.75f, 0.f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .action = "BRAKE", .load = 0.05f,
    .create = br_create, .destroy = br_destroy, .process = br_process, .reset = br_reset,
    .act = br_act, .bypass = br_bypass, .active = br_active,
};

/* ======================= SHADOW ======================= */
/* After the Meris Enzo and EQD Data Corrupter, but gentler: a second synth
 * voice that follows the note you play, gliding between notes, through its
 * own filter. With chords it follows the strongest note. */

static const char *const SH_OCT[] = { "-2 OCT", "-1 OCT", "SAME", "+1 OCT" };
static const char *const SH_WAVE[] = { "SOFT", "SAW", "SQUARE" };

typedef struct {
    float sr;
    Tracker tr;
    float freq, target, ph, amp, env;
    Svf f;
    int have;
} Shadow;

static void *sh_create(float sr)
{
    Shadow *s = calloc(1, sizeof(Shadow));
    if (!s) return NULL;
    s->sr = sr;
    tr_init(&s->tr, sr);
    s->freq = s->target = 110.f;
    return s;
}
static void sh_destroy(void *st) { free(st); }
static void sh_reset(void *st) { Shadow *s = st; float sr = s->sr; memset(s, 0, sizeof(*s)); s->sr = sr; tr_init(&s->tr, sr); s->freq = s->target = 110.f; }

static inline float blep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.f; }
    if (t > 1.f - dt) { t = (t - 1.f) / dt; return t * t + t + t + 1.f; }
    return 0.f;
}

static void sh_process(void *st, float *l, float *r, int n, const float *v)
{
    Shadow *s = st;
    /* v: octave, wave, glide s, filter hz, level */
    float sr = s->sr, mult = exp2f((float)((int)v[0] - 2));
    int wave = (int)v[1];
    float glide = onepole_coef(1.f / fmaxf(v[2], 0.005f), sr);
    float ea = onepole_coef(60.f, sr), er = onepole_coef(4.f, sr), lvl = v[4] * 0.4f;
    svf_set(&s->f, v[3], 0.35f, sr);
    for (int i = 0; i < n; i++) {
        float x = 0.5f * (l[i] + r[i]), hz;
        if (tr_feed(&s->tr, x, &hz) && hz > 30.f && hz < 2000.f) {
            s->target = hz;
            if (!s->have) { s->freq = hz; s->have = 1; }
        }
        float ax = fabsf(x);
        s->env += (ax - s->env) * (ax > s->env ? ea : er);
        s->freq += (s->target - s->freq) * glide;
        float f = s->freq * mult, dt = f / sr;
        s->ph += dt;
        if (s->ph >= 1.f) s->ph -= 1.f;
        float o;
        if (wave == 1) o = 2.f * s->ph - 1.f - blep(s->ph, dt);
        else if (wave == 2) {
            float p2 = s->ph + 0.5f;
            if (p2 >= 1.f) p2 -= 1.f;
            o = (2.f * s->ph - 1.f - blep(s->ph, dt)) - (2.f * p2 - 1.f - blep(p2, dt));
            o *= 0.7f;
        } else o = sinf(TAU * s->ph) + 0.25f * sinf(2.f * TAU * s->ph);
        float amp = s->have ? fminf(1.f, s->env * 6.f) : 0.f;
        float y = svf_tick(&s->f, o, NULL, NULL) * amp * lvl;
        l[i] += y;
        r[i] += y;
    }
}

const FxDef FX_SHADOW = {
    .key = "shadow", .name = "SHADOW", .about = "A synth voice that follows your notes",
    .category = CAT_STRANGE, .nparams = 5,
    .p = {
        { "OCTAVE", 0.f, 3.f, 1.f, CURVE_LIN, UNIT_LABEL, SH_OCT, 4 },
        { "WAVE",   0.f, 2.f, 0.f, CURVE_LIN, UNIT_LABEL, SH_WAVE, 3 },
        { "GLIDE",  0.01f, 2.f, 0.25f, CURVE_EXP, UNIT_SEC },
        { "FILTER", 150.f, 6000.f, 1200.f, CURVE_EXP, UNIT_HZ },
        { "LEVEL",  0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.1f,
    .create = sh_create, .destroy = sh_destroy, .process = sh_process, .reset = sh_reset,
};

/* ======================= SYMPATHY ======================= */
/* Sympathetic strings, like a sitar's or a tanpura's, that tune themselves to
 * the notes you've been playing. Before it has heard anything they sit on A,
 * D and E. */

#define SY_N 6
typedef struct {
    float sr;
    Tracker tr;
    Delay str[SY_N];
    float len[SY_N], len_s[SY_N], lp[SY_N];
    float hist[12];
    int pcs[3], cand[3];
    float cand_t, check_t;
    float hp_x, hp_y;
} Sympathy;

static void sy_tune(Sympathy *s, const int pc[3])
{
    static const int OCT[SY_N] = { 48, 48, 48, 60, 60, 36 };
    static const int WHICH[SY_N] = { 0, 1, 2, 0, 1, 0 };
    for (int k = 0; k < SY_N; k++) {
        float f = 440.f * exp2f((float)(OCT[k] + pc[WHICH[k]] - 69) / 12.f);
        s->len[k] = s->sr / f;
    }
}

static void *sy_create(float sr)
{
    Sympathy *s = calloc(1, sizeof(Sympathy));
    if (!s) return NULL;
    s->sr = sr;
    tr_init(&s->tr, sr);
    int ok = 1;
    for (int k = 0; k < SY_N; k++) ok &= delay_init(&s->str[k], (int)(sr / 30.f) + 8);
    if (!ok) { for (int k = 0; k < SY_N; k++) delay_free(&s->str[k]); free(s); return NULL; }
    s->pcs[0] = 9; s->pcs[1] = 2; s->pcs[2] = 4;   /* A, D, E */
    sy_tune(s, s->pcs);
    for (int k = 0; k < SY_N; k++) s->len_s[k] = s->len[k];
    return s;
}
static void sy_destroy(void *st) { Sympathy *s = st; for (int k = 0; k < SY_N; k++) delay_free(&s->str[k]); free(s); }
static void sy_reset(void *st) { Sympathy *s = st; for (int k = 0; k < SY_N; k++) { delay_clear(&s->str[k]); s->lp[k] = 0; } }

static int int_cmp_desc_w(const float *w, int a, int b) { return w[a] > w[b]; }
static int same_set(const int *a, const int *b)
{
    unsigned ma = 0, mb = 0;
    for (int k = 0; k < 3; k++) { ma |= 1u << a[k]; mb |= 1u << b[k]; }
    return ma == mb;
}

static void sy_process(void *st, float *l, float *r, int n, const float *v)
{
    Sympathy *s = st;
    /* v: ring s, bright hz, learn s, mix */
    float sr = s->sr, a_lp = onepole_coef(v[1], sr), glide = onepole_coef(0.3f, sr);
    float forget = expf(-(float)n / (v[2] * sr));
    for (int k = 0; k < 12; k++) s->hist[k] *= forget;
    float g[SY_N];
    for (int k = 0; k < SY_N; k++) g[k] = t60_gain(s->len_s[k], v[0], sr);
    float a_hp = onepole_coef(200.f, sr);
    float dry, wet;
    mix_gains(v[3], &dry, &wet);
    for (int i = 0; i < n; i++) {
        float x = 0.5f * (l[i] + r[i]), hz;
        if (tr_feed(&s->tr, x, &hz) && hz > 40.f && hz < 2000.f) {
            int pc = ((int)lrintf(12.f * log2f(hz / 440.f)) + 69) % 12;
            if (pc < 0) pc += 12;
            s->hist[pc] += 256.f * TR_DS / sr;
        }
        s->hp_y += a_hp * (x - s->hp_y);
        float exc = (x - s->hp_y) * 0.08f;
        float ol = 0, orr = 0;
        for (int k = 0; k < SY_N; k++) {
            s->len_s[k] += (s->len[k] - s->len_s[k]) * glide * 0.01f;
            float y = delay_read(&s->str[k], s->len_s[k]);
            s->lp[k] += a_lp * (y - s->lp[k]);
            delay_write(&s->str[k], exc + s->lp[k] * g[k]);
            if (k & 1) orr += s->lp[k]; else ol += s->lp[k];
            if (k == 5) { ol += 0.5f * s->lp[k]; orr += 0.5f * s->lp[k]; }
        }
        l[i] = l[i] * dry + soft_clip(ol * 0.5f) * wet;
        r[i] = r[i] * dry + soft_clip(orr * 0.5f) * wet;
    }
    /* now and then: if the strongest three notes have changed and stayed changed, retune */
    s->check_t += (float)n / sr;
    if (s->check_t >= 1.f) {
        s->check_t = 0;
        int top[3] = { -1, -1, -1 };
        for (int k = 0; k < 12; k++) {
            if (top[0] < 0 || int_cmp_desc_w(s->hist, k, top[0])) { top[2] = top[1]; top[1] = top[0]; top[0] = k; }
            else if (top[1] < 0 || int_cmp_desc_w(s->hist, k, top[1])) { top[2] = top[1]; top[1] = k; }
            else if (top[2] < 0 || int_cmp_desc_w(s->hist, k, top[2])) top[2] = k;
        }
        if (s->hist[top[0]] < 0.5f) return;   /* not enough heard yet */
        for (int k = 1; k < 3; k++) if (s->hist[top[k]] < 0.15f * s->hist[top[0]]) top[k] = top[0];
        /* compare as sets: which of the three is loudest shifts all the time as you play */
        if (!same_set(top, s->cand)) {
            memcpy(s->cand, top, sizeof(top));
            s->cand_t = 0;
        } else if ((s->cand_t += 1.f) >= 4.f && !same_set(s->cand, s->pcs)) {
            memcpy(s->pcs, s->cand, sizeof(top));
            sy_tune(s, s->pcs);
        }
    }
}

const FxDef FX_SYMPATHY = {
    .key = "sympathy", .name = "SYMPATHY", .about = "Strings that tune themselves to your notes",
    .category = CAT_STRANGE, .nparams = 4,
    .p = {
        { "RING",   1.f, 20.f, 6.f, CURVE_EXP, UNIT_SEC },
        { "BRIGHT", 800.f, 8000.f, 3000.f, CURVE_EXP, UNIT_HZ },
        { "LEARN",  10.f, 180.f, 60.f, CURVE_EXP, UNIT_SEC },
        { "MIX",    0.f, 1.f, 0.45f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 0.12f,
    .create = sy_create, .destroy = sy_destroy, .process = sy_process, .reset = sy_reset,
};

/* ======================= REPLY ======================= */
/* A duet partner. When you stop playing, it answers with your last phrase,
 * changed: slower, backwards, or an octave up. Start playing again and it
 * politely fades away. */

static const char *const RP_MODES[] = { "SLOWER", "BACKWARD", "SLOW BACK", "OCT UP", "ANY" };
static const float RP_RATE[4] = { 0.5f, -1.f, -0.5f, 2.f };
#define RP_PHRASE 8.f
enum { RP_IDLE, RP_PLAYING, RP_WAITING, RP_REPLY };

typedef struct {
    float sr;
    float *bl, *br;
    unsigned mask;
    unsigned w;               /* total samples written (wraps harmlessly) */
    unsigned start, end;      /* the phrase, as write counts */
    int state;
    float env, quiet, pos, rate, len, g, out_g;
    float lp_l, lp_r;
    Allpass ap_l[2], ap_r[2];
    Rng rng;
} Reply;

static void *rp_create(float sr)
{
    Reply *p = calloc(1, sizeof(Reply));
    if (!p) return NULL;
    p->sr = sr;
    unsigned size = 1;
    while (size < (unsigned)(30.f * sr)) size <<= 1;
    p->mask = size - 1;
    p->bl = calloc(size, sizeof(float));
    p->br = calloc(size, sizeof(float));
    static const float AP[2] = { 13.7f, 31.1f };
    int ok = p->bl && p->br;
    for (int k = 0; k < 2 && ok; k++) {
        int nl = (int)(AP[k] * sr / 1000.f), nr = (int)(AP[k] * 1.13f * sr / 1000.f);
        ok &= delay_init(&p->ap_l[k].d, nl + 4) && delay_init(&p->ap_r[k].d, nr + 4);
        p->ap_l[k].len = nl; p->ap_r[k].len = nr;
    }
    if (!ok) {
        free(p->bl); free(p->br);
        for (int k = 0; k < 2; k++) { delay_free(&p->ap_l[k].d); delay_free(&p->ap_r[k].d); }
        free(p); return NULL;
    }
    rng_seed(&p->rng, 0x2E91);
    return p;
}
static void rp_destroy(void *st)
{
    Reply *p = st;
    free(p->bl); free(p->br);
    for (int k = 0; k < 2; k++) { delay_free(&p->ap_l[k].d); delay_free(&p->ap_r[k].d); }
    free(p);
}
static void rp_reset(void *st) { Reply *p = st; p->state = RP_IDLE; p->env = 0; p->g = 0; p->out_g = 0; }
static void rp_bypass(void *st) { Reply *p = st; if (p->state == RP_REPLY) p->g = 0.f; p->state = RP_IDLE; }

static inline float rp_read(const float *b, unsigned mask, unsigned base, float pos)
{
    int i = (int)floorf(pos);
    float f = pos - (float)i;
    float a = b[(base + (unsigned)i) & mask], c = b[(base + (unsigned)i + 1u) & mask];
    return a + (c - a) * f;
}

static void rp_process(void *st, float *l, float *r, int n, const float *v)
{
    Reply *p = st;
    /* v: mode, wait s, tone hz, level */
    float sr = p->sr, ea = onepole_coef(100.f, sr), er = onepole_coef(10.f, sr);
    float a = onepole_coef(v[2], sr), fade = 1.f / (0.05f * sr), out_fade = 1.f / (0.5f * sr);
    const float thr = 0.008f;
    for (int i = 0; i < n; i++) {
        float ax = fmaxf(fabsf(l[i]), fabsf(r[i]));
        p->env += (ax - p->env) * (ax > p->env ? ea : er);
        p->bl[p->w & p->mask] = l[i];
        p->br[p->w & p->mask] = r[i];
        int loud = p->env > thr;
        switch (p->state) {
        case RP_IDLE:
            if (loud) { p->state = RP_PLAYING; p->start = p->w; }
            break;
        case RP_PLAYING:
            if (!loud) { p->state = RP_WAITING; p->end = p->w; p->quiet = 0; }
            break;
        case RP_WAITING:
            if (loud) { p->state = RP_PLAYING; break; }
            p->quiet += 1.f / sr;
            if (p->quiet >= v[1]) {
                float len = (float)(p->end - p->start);
                if (len > RP_PHRASE * sr) { p->start = p->end - (unsigned)(RP_PHRASE * sr); len = RP_PHRASE * sr; }
                if (len < 0.3f * sr) { p->state = RP_IDLE; break; }
                int m = (int)v[0];
                if (m >= 4) m = (int)(rng_f(&p->rng) * 4.f) & 3;
                p->rate = RP_RATE[m];
                p->len = len;
                p->pos = p->rate > 0 ? 0.f : len - 2.f;
                p->g = 0.f; p->out_g = 1.f;
                p->state = RP_REPLY;
            }
            break;
        case RP_REPLY:
            if (loud) p->out_g -= out_fade;   /* you started again: it steps aside */
            break;
        }
        float ol = 0, orr = 0;
        if (p->state == RP_REPLY) {
            float pos = p->pos;
            float left = p->rate > 0 ? p->len - pos : pos;
            float e = fminf(1.f, fminf(p->g, left / (0.2f * sr * fabsf(p->rate))));
            p->g = fminf(1.f, p->g + fade);
            float k = smooth01(e) * fmaxf(p->out_g, 0.f) * v[3];
            ol = rp_read(p->bl, p->mask, p->start, pos) * k;
            orr = rp_read(p->br, p->mask, p->start, pos) * k;
            p->pos += p->rate;
            if (p->pos < 0.f || p->pos > p->len - 2.f || p->out_g <= 0.f) p->state = loud ? RP_PLAYING : RP_IDLE;
            if (p->state == RP_PLAYING) p->start = p->w;
        }
        /* softened a little, as if from across the room */
        p->lp_l += a * (ol - p->lp_l); p->lp_r += a * (orr - p->lp_r);
        float dl = allpass_tick(&p->ap_l[1], allpass_tick(&p->ap_l[0], p->lp_l, 0.5f), 0.5f);
        float dr = allpass_tick(&p->ap_r[1], allpass_tick(&p->ap_r[0], p->lp_r, 0.5f), 0.5f);
        l[i] += 0.5f * (p->lp_l + dl);
        r[i] += 0.5f * (p->lp_r + dr);
        p->w++;
    }
}

const FxDef FX_REPLY = {
    .key = "reply", .name = "REPLY", .about = "Answers your last phrase when you stop",
    .category = CAT_STRANGE, .nparams = 4,
    .p = {
        { "MODE",  0.f, 4.f, 0.f, CURVE_LIN, UNIT_LABEL, RP_MODES, 5 },
        { "WAIT",  0.3f, 4.f, 1.2f, CURVE_EXP, UNIT_SEC },
        { "TONE",  600.f, 12000.f, 3500.f, CURVE_EXP, UNIT_HZ },
        { "LEVEL", 0.f, 1.2f, 0.8f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 0.06f,
    .create = rp_create, .destroy = rp_destroy, .process = rp_process, .reset = rp_reset, .bypass = rp_bypass,
};

/* ======================= SHEPARD ======================= */
/* The Shepard-tone illusion: three voices an octave apart glide endlessly up
 * (or down), each fading in at the bottom and out at the top, so the sound
 * seems to rise forever without getting any higher. */

static const char *const SP_DIRS[] = { "UP", "DOWN" };

typedef struct {
    float sr;
    PitchShift ps[3];
    Delay loop;
    float ph, lp, hp;
} Shepard;

static void *sp_create(float sr)
{
    Shepard *s = calloc(1, sizeof(Shepard));
    if (!s) return NULL;
    s->sr = sr;
    int ok = delay_init(&s->loop, (int)(0.5f * sr));
    for (int k = 0; k < 3; k++) ok &= pitch_init(&s->ps[k], 0.08f * sr);
    if (!ok) { delay_free(&s->loop); for (int k = 0; k < 3; k++) delay_free(&s->ps[k].d); free(s); return NULL; }
    return s;
}
static void sp_destroy(void *st) { Shepard *s = st; delay_free(&s->loop); for (int k = 0; k < 3; k++) delay_free(&s->ps[k].d); free(s); }
static void sp_reset(void *st)
{
    Shepard *s = st;
    delay_clear(&s->loop);
    for (int k = 0; k < 3; k++) delay_clear(&s->ps[k].d);
    s->lp = s->hp = 0;
}

static void sp_process(void *st, float *l, float *r, int n, const float *v)
{
    Shepard *s = st;
    /* v: seconds per octave, direction, feedback, tone, mix */
    float sr = s->sr, dir = (int)v[1] ? -1.f : 1.f;
    float inc = dir / (3.f * v[0] * sr), fb = v[2];
    float a_lp = onepole_coef(v[3], sr), a_hp = onepole_coef(120.f, sr), dloop = 0.33f * sr;
    float dry, wet;
    mix_gains(v[4], &dry, &wet);
    static const float PL[3] = { 0.8f, 0.4f, 0.6f }, PR[3] = { 0.4f, 0.8f, 0.6f };
    for (int i = 0; i < n; i++) {
        s->ph += inc;
        s->ph -= floorf(s->ph);
        float x = 0.5f * (l[i] + r[i]) + fb * delay_read(&s->loop, dloop);
        float ol = 0, orr = 0, sum = 0;
        for (int k = 0; k < 3; k++) {
            float p = s->ph + (float)k / 3.f;
            p -= floorf(p);
            float ratio = exp2f(-1.5f + 3.f * p), e = sinf(PI_F * p);
            float y = pitch_tick(&s->ps[k], x, ratio) * e * e;
            sum += y; ol += y * PL[k]; orr += y * PR[k];
        }
        s->lp += a_lp * (sum - s->lp);
        s->hp += a_hp * (s->lp - s->hp);
        delay_write(&s->loop, soft_clip((s->lp - s->hp) * 0.8f));
        l[i] = l[i] * dry + ol * wet * 0.8f;
        r[i] = r[i] * dry + orr * wet * 0.8f;
    }
}

const FxDef FX_SHEPARD = {
    .key = "shepard", .name = "SHEPARD", .about = "A sound that rises forever, endlessly",
    .category = CAT_STRANGE, .nparams = 5,
    .p = {
        { "CLIMB",     4.f, 60.f, 16.f, CURVE_EXP, UNIT_SEC },
        { "DIRECTION", 0.f, 1.f, 0.f, CURVE_LIN, UNIT_LABEL, SP_DIRS, 2 },
        { "FEEDBACK",  0.f, 0.85f, 0.55f, CURVE_LIN, UNIT_PCT },
        { "TONE",      1500.f, 10000.f, 5000.f, CURVE_EXP, UNIT_HZ },
        { "MIX",       0.f, 1.f, 0.5f, CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 1, .tap_param = -1, .load = 0.25f,
    .create = sp_create, .destroy = sp_destroy, .process = sp_process, .reset = sp_reset,
};
