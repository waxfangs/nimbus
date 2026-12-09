/* SKIFF - the effect chain */
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "engine.h"
#include "dsp.h"
#include "warp.h"

#define BLK 256

const char *INPUT_MODE_NAMES[INPUT_MODES] = { "AUTO", "STEREO", "LEFT", "RIGHT", "MONO" };

typedef struct {
    const FxDef *def;
    void *st;
    volatile int on;
    volatile float knob[FX_MAXP];
    float sm[FX_MAXP];          /* smoothed knobs (audio thread) */
    float gi;                   /* input gate: 1 = on, 0 = off (tail keeps ringing) */
    float w;                    /* presence: fades to 0 before the effect is replaced */
    volatile int kill;
    int was_on;
    int dormant;                /* off and silent: skipped entirely */
    int quiet;                  /* silent blocks counted while off */
    volatile int act_req;
    int act_seen;
    volatile float level;
} Slot;

static Slot slot[NSLOTS];
static float sr = 48000.f;

static volatile float trim_g = 1.f, level_g = 1.f, patch_g_target = 1.f;
static float patch_g = 1.f;
static volatile int muted, input_mode = INPUT_AUTO;
static volatile float gate_target = 1.f;
static float gate = 1.f, mute_g = 1.f;
static float dc_xl, dc_yl, dc_xr, dc_yr;
static float env_l, env_r;
static int auto_used = INPUT_STEREO;

static volatile float pk_in_l, pk_in_r, pk_out_l, pk_out_r;
#define SCOPE_N 2048
static float scope_l[SCOPE_N], scope_r[SCOPE_N];
static volatile int scope_w;
static volatile int clip_in, clip_out;

static void no_lock(void) {}
static void (*lock_fn)(void) = no_lock, (*unlock_fn)(void) = no_lock;

static void sleep_ms(int ms)
{
    struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&t, NULL);
}

void engine_set_lock(void (*lock)(void), void (*unlock)(void))
{
    lock_fn = lock ? lock : no_lock;
    unlock_fn = unlock ? unlock : no_lock;
}

void engine_init(float sample_rate)
{
    sr = sample_rate;
    memset(slot, 0, sizeof(slot));
    for (int i = 0; i < NSLOTS; i++) slot[i].w = 1.f;
    warp_init(sample_rate);
}

void engine_shutdown(void)
{
    lock_fn();
    for (int i = 0; i < NSLOTS; i++) {
        if (slot[i].def && slot[i].st) slot[i].def->destroy(slot[i].st);
        slot[i].def = NULL; slot[i].st = NULL;
    }
    unlock_fn();
}

/* ---------- audio thread ---------- */

static void ramp(float *x, float target, float step)
{
    if (*x < target) { *x += step; if (*x > target) *x = target; }
    else if (*x > target) { *x -= step; if (*x < target) *x = target; }
}

static void run_slot(Slot *s, float *l, float *r, int n)
{
    const FxDef *d = s->def;
    int on = s->on;
    if (on && !s->was_on) { s->dormant = 0; s->quiet = 0; }
    if (!on && s->was_on && d->bypass) d->bypass(s->st);
    s->was_on = on;
    if (s->act_req != s->act_seen) {
        s->act_seen = s->act_req;
        if (on && d->act) d->act(s->st);
    }
    if (s->dormant && !on && !s->kill) { s->level = 0; return; }

    float v[FX_MAXP];
    for (int p = 0; p < d->nparams; p++) {
        float k = s->knob[p];
        if (fx_param_is_discrete(&d->p[p])) s->sm[p] = k;
        else s->sm[p] += (k - s->sm[p]) * 0.25f;
        v[p] = fx_param_value(&d->p[p], s->sm[p]);
    }

    float dl[BLK], dr[BLK], g[BLK], w[BLK];
    float gstep = 1.f / (0.02f * sr), wstep = 1.f / (0.012f * sr);
    for (int i = 0; i < n; i++) {
        ramp(&s->gi, on ? 1.f : 0.f, gstep);
        ramp(&s->w, s->kill ? 0.f : 1.f, wstep);
        g[i] = s->gi; w[i] = s->w;
        dl[i] = l[i]; dr[i] = r[i];
        l[i] *= g[i]; r[i] *= g[i];
    }
    d->process(s->st, l, r, n, v);
    float pk = 0, tail = 0;
    for (int i = 0; i < n; i++) {
        float el = l[i] - g[i] * dl[i], er = r[i] - g[i] * dr[i];   /* what the effect adds */
        tail = fmaxf(tail, fmaxf(fabsf(l[i]), fabsf(r[i])));
        l[i] = dl[i] + w[i] * el;
        r[i] = dr[i] + w[i] * er;
        pk = fmaxf(pk, fmaxf(fabsf(el), fabsf(er)));
    }
    s->level = fmaxf(s->level * 0.9f, pk);

    if (!on && s->gi <= 0.f) {   /* fully off: once silent, stop running it */
        if (!d->has_tail || tail < 1e-4f) s->quiet++;
        else s->quiet = 0;
        if (!d->has_tail || s->quiet * BLK > (int)sr) {
            s->dormant = 1;
            if (d->reset) d->reset(s->st);
        }
    }
}

static void process_block(float *l, float *r, int n)
{
    /* input: remove DC (mic inputs often carry some), pick channels, trim */
    float tg = trim_g, pl = 0, pr = 0;
    for (int i = 0; i < n; i++) {
        dc_yl = l[i] - dc_xl + 0.9995f * dc_yl; dc_xl = l[i]; l[i] = dc_yl;
        dc_yr = r[i] - dc_xr + 0.9995f * dc_yr; dc_xr = r[i]; r[i] = dc_yr;
        pl = fmaxf(pl, fabsf(l[i]));
        pr = fmaxf(pr, fabsf(r[i]));
    }
    int mode = input_mode;
    if (mode == INPUT_AUTO) {
        /* a mono source on one side of a stereo input: use that side for both */
        float k = (float)n / (0.8f * sr);
        env_l = fmaxf(pl, env_l * (1.f - k));
        env_r = fmaxf(pr, env_r * (1.f - k));
        if (env_l > 0.003f || env_r > 0.003f) {
            if (env_r < env_l * 0.08f) auto_used = INPUT_LEFT;
            else if (env_l < env_r * 0.08f) auto_used = INPUT_RIGHT;
            else if (env_r > env_l * 0.2f && env_l > env_r * 0.2f) auto_used = INPUT_STEREO;
        }
        mode = auto_used;
    }
    float il = 0, ir = 0;
    for (int i = 0; i < n; i++) {
        float a = l[i], b = r[i];
        if (mode == INPUT_LEFT) b = a;
        else if (mode == INPUT_RIGHT) a = b;
        else if (mode == INPUT_MONO) a = b = 0.5f * (a + b);
        l[i] = a * tg; r[i] = b * tg;
        il = fmaxf(il, fabsf(l[i])); ir = fmaxf(ir, fabsf(r[i]));
    }
    if (il > pk_in_l) pk_in_l = il;
    if (ir > pk_in_r) pk_in_r = ir;
    if (il >= 0.99f || ir >= 0.99f) clip_in = 1;

    for (int k = 0; k < NSLOTS; k++)
        if (slot[k].def && slot[k].st) run_slot(&slot[k], l, r, n);

    /* WARP: the right stick, over the whole chain */
    warp_process(l, r, n);

    /* output: swap gate, mute, level, then a soft limiter that only acts above -2 dB */
    float lg = level_g, ol = 0, orr = 0;
    float gstep = 1.f / (0.008f * sr), mstep = 1.f / (0.25f * sr);
    for (int i = 0; i < n; i++) {
        ramp(&gate, gate_target, gstep);
        ramp(&mute_g, muted ? 0.f : 1.f, mstep);
        patch_g += (patch_g_target - patch_g) * 0.0005f;
        float gg = gate * mute_g * mute_g * lg * patch_g;
        float a = l[i] * gg, b = r[i] * gg;
        float aa = fabsf(a), bb = fabsf(b);
        if (aa > 0.8f) a = copysignf(0.8f + 0.2f * soft_clip((aa - 0.8f) * 5.f), a);
        if (bb > 0.8f) b = copysignf(0.8f + 0.2f * soft_clip((bb - 0.8f) * 5.f), b);
        if (aa > 1.05f || bb > 1.05f) clip_out = 1;
        l[i] = a; r[i] = b;
        ol = fmaxf(ol, fabsf(a)); orr = fmaxf(orr, fabsf(b));
        scope_l[scope_w] = a; scope_r[scope_w] = b;   /* a copy of what comes out, for VIEW */
        scope_w = (scope_w + 1) & (SCOPE_N - 1);
    }
    if (ol > pk_out_l) pk_out_l = ol;
    if (orr > pk_out_r) pk_out_r = orr;
}

void engine_scope(float *l, float *r, int n)
{
    if (n > SCOPE_N) n = SCOPE_N;
    int w = scope_w;   /* read without locking: an odd torn sample only nudges a picture */
    for (int i = 0; i < n; i++) {
        int j = (w - n + i) & (SCOPE_N - 1);
        l[i] = scope_l[j]; r[i] = scope_r[j];
    }
}

void engine_process(float *l, float *r, int n)
{
    static int ftz_done;
    if (!ftz_done) { dsp_denormals_off(); ftz_done = 1; }
    while (n > 0) {
        int m = n > BLK ? BLK : n;
        process_block(l, r, m);
        l += m; r += m; n -= m;
    }
}

/* ---------- main thread ---------- */

static int ok_slot(int i) { return i >= 0 && i < NSLOTS; }

const FxDef *engine_fx(int i) { return ok_slot(i) ? slot[i].def : NULL; }
int engine_on(int i) { return ok_slot(i) && slot[i].def && slot[i].on; }
void engine_set_on(int i, int on) { if (ok_slot(i) && slot[i].def) slot[i].on = on ? 1 : 0; }
float engine_knob(int i, int p) { return ok_slot(i) && p >= 0 && p < FX_MAXP ? slot[i].knob[p] : 0.f; }

void engine_set_knob(int i, int p, float k)
{
    if (!ok_slot(i) || p < 0 || p >= FX_MAXP) return;
    slot[i].knob[p] = clampf(k, 0.f, 1.f);
}

void engine_action(int i) { if (ok_slot(i) && slot[i].def && slot[i].def->act) slot[i].act_req++; }

int engine_action_active(int i)
{
    return ok_slot(i) && slot[i].def && slot[i].def->active && slot[i].st && slot[i].def->active(slot[i].st);
}

int engine_ringing(int i) { return ok_slot(i) && slot[i].def && !slot[i].on && !slot[i].dormant; }

/* Fill a slot from a spec. Caller holds the lock. Returns the old state for freeing. */
static void install(Slot *s, const FxDef *def, void *st, int on, const float *knob, int fade_in,
                    const FxDef **old_def, void **old_st)
{
    *old_def = s->def; *old_st = s->st;
    s->def = def; s->st = st;
    s->on = s->was_on = on;
    for (int p = 0; p < FX_MAXP; p++) s->knob[p] = s->sm[p] = knob ? knob[p] : 0.f;
    s->gi = fade_in ? 0.f : (on ? 1.f : 0.f);
    s->w = 1.f;
    s->kill = 0;
    s->dormant = !on;
    s->quiet = 0;
    s->act_req = s->act_seen = 0;
    s->level = 0;
}

int engine_set_fx(int i, const FxDef *def)
{
    if (!ok_slot(i)) return 0;
    void *st = NULL;
    float knob[FX_MAXP] = { 0 };
    if (def) {
        st = def->create(sr);
        if (!st) return 0;
        for (int p = 0; p < def->nparams; p++) knob[p] = fx_param_default_knob(&def->p[p]);
    }
    if (slot[i].def) { slot[i].kill = 1; sleep_ms(25); }   /* fade the old one out first */
    const FxDef *od; void *ost;
    lock_fn();
    install(&slot[i], def, st, def != NULL, knob, 1, &od, &ost);
    unlock_fn();
    if (od && ost) od->destroy(ost);
    return 1;
}

void engine_swap(int a, int b)
{
    if (!ok_slot(a) || !ok_slot(b) || a == b) return;
    gate_target = 0.f;
    sleep_ms(15);
    lock_fn();
    Slot t = slot[a]; slot[a] = slot[b]; slot[b] = t;
    unlock_fn();
    gate_target = 1.f;
}

void engine_load(const SlotSpec spec[NSLOTS])
{
    void *st[NSLOTS] = { 0 };
    for (int i = 0; i < NSLOTS; i++) if (spec[i].def) st[i] = spec[i].def->create(sr);
    gate_target = 0.f;
    sleep_ms(15);
    const FxDef *od[NSLOTS]; void *ost[NSLOTS];
    lock_fn();
    for (int i = 0; i < NSLOTS; i++) {
        const FxDef *d = st[i] ? spec[i].def : NULL;
        install(&slot[i], d, st[i], d && spec[i].on, spec[i].knob, 0, &od[i], &ost[i]);
    }
    unlock_fn();
    gate_target = 1.f;
    for (int i = 0; i < NSLOTS; i++) if (od[i] && ost[i]) od[i]->destroy(ost[i]);
}

void engine_get(SlotSpec spec[NSLOTS])
{
    for (int i = 0; i < NSLOTS; i++) {
        spec[i].def = slot[i].def;
        spec[i].on = slot[i].def ? slot[i].on : 0;
        for (int p = 0; p < FX_MAXP; p++) spec[i].knob[p] = slot[i].knob[p];
    }
}

void engine_set_trim(float db) { trim_g = db_to_gain(clampf(db, -24.f, 36.f)); }
void engine_set_level(float db) { level_g = db_to_gain(clampf(db, -30.f, 6.f)); }
void engine_set_patch_level(float db) { patch_g_target = db_to_gain(clampf(db, -24.f, 12.f)); }
void engine_set_mute(int m) { muted = m ? 1 : 0; }
void engine_duck(int down) { gate_target = down ? 0.f : 1.f; }
int  engine_muted(void) { return muted; }
void engine_set_input_mode(int m) { if (m >= 0 && m < INPUT_MODES) input_mode = m; }

void engine_meters(Meters *m)
{
    m->in_l = pk_in_l; m->in_r = pk_in_r; m->out_l = pk_out_l; m->out_r = pk_out_r;
    pk_in_l = pk_in_r = pk_out_l = pk_out_r = 0;
    m->in_clip = clip_in; m->out_clip = clip_out;
    clip_in = clip_out = 0;
    for (int i = 0; i < NSLOTS; i++) m->slot[i] = slot[i].level;
    m->input_used = input_mode == INPUT_AUTO ? auto_used : input_mode;
}

float engine_weight(void)
{
    float w = 0;
    for (int i = 0; i < NSLOTS; i++) if (slot[i].def && (slot[i].on || !slot[i].dormant)) w += slot[i].def->load;
    return w;
}
