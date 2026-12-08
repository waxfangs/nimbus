/* Nimbus - filters: DRIFT (a resonant filter whose cutoff wanders on its own) */
#include <stdlib.h>
#include "fx.h"
#include "dsp.h"

static const char *const DRIFT_TYPES[] = { "LOW PASS", "BAND PASS", "HIGH PASS" };

typedef struct {
    float sr;
    Svf fl, fr;
    float ph;
    Wander wn;
    float wn_s;
    int count;
} Drift;

static void *drift_create(float sr)
{
    Drift *d = calloc(1, sizeof(Drift));
    if (!d) return NULL;
    d->sr = sr;
    wander_init(&d->wn, 0xD21F7);
    svf_set(&d->fl, 1000.f, 0.f, sr);
    svf_set(&d->fr, 1000.f, 0.f, sr);
    return d;
}
static void drift_destroy(void *st) { free(st); }
static void drift_reset(void *st)
{
    Drift *d = st;
    d->fl.ic1 = d->fl.ic2 = d->fr.ic1 = d->fr.ic2 = 0;
}

static void drift_process(void *st, float *l, float *r, int n, const float *v)
{
    Drift *d = st;
    /* v: type, cutoff, resonance, drift, speed */
    int type = (int)v[0];
    float cutoff = v[1], res = v[2], amount = v[3] * 2.5f, inc = v[4] / d->sr;
    for (int i = 0; i < n; i++) {
        d->ph += inc;
        if (d->ph >= 1.f) d->ph -= 1.f;
        if ((d->count++ & 7) == 0) {   /* move the filter every 8 samples */
            float wn = wander_step(&d->wn, inc * 8.f * 1.7f);
            float wl = 0.6f * sinf(TAU * d->ph) + 0.4f * wn;
            float wr = 0.6f * sinf(TAU * (d->ph + 0.08f)) + 0.4f * wn;
            svf_set(&d->fl, cutoff * exp2f(amount * wl), res, d->sr);
            svf_set(&d->fr, cutoff * exp2f(amount * wr), res, d->sr);
        }
        float bl, hl, br, hr;
        float ll = svf_tick(&d->fl, l[i], &bl, &hl);
        float lr = svf_tick(&d->fr, r[i], &br, &hr);
        float ol, orr;
        if (type == 0)      { ol = ll; orr = lr; }
        else if (type == 1) { ol = bl * d->fl.k; orr = br * d->fr.k; }
        else                { ol = hl; orr = hr; }
        /* resonance can get loud: tame it gently */
        l[i] = soft_clip(ol * 0.8f) * 1.25f;
        r[i] = soft_clip(orr * 0.8f) * 1.25f;
    }
}

const FxDef FX_DRIFT = {
    .key = "drift", .name = "DRIFT", .about = "Resonant filter that wanders by itself",
    .category = CAT_FILTER, .nparams = 5,
    .p = {
        { "TYPE",   0.f, 2.f, 0.f, CURVE_LIN, UNIT_LABEL, DRIFT_TYPES, 3 },
        { "CUTOFF", 40.f, 16000.f, 1200.f, CURVE_EXP, UNIT_HZ },
        { "RESO",   0.f, 1.f, 0.35f, CURVE_LIN, UNIT_PCT },
        { "DRIFT",  0.f, 1.f, 0.4f, CURVE_LIN, UNIT_PCT },
        { "SPEED",  0.01f, 2.f, 0.08f, CURVE_EXP, UNIT_HZ },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.15f,
    .create = drift_create, .destroy = drift_destroy, .process = drift_process, .reset = drift_reset,
};
