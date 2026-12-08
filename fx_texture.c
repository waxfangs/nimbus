/* Nimbus - texture: TAPE AGE (a worn cassette: wow, flutter, saturation, hiss, dropouts) */
#include <stdlib.h>
#include "fx.h"
#include "dsp.h"

typedef struct {
    float sr;
    Delay dl, dr;
    Wander wow, flut, drop;
    float fph;
    float lp1_l, lp2_l, hp_l, lp1_r, lp2_r, hp_r;
    float hiss_l, hiss_r;
    float drop_s;
    Rng rng;
} TapeAge;

static void *age_create(float sr)
{
    TapeAge *t = calloc(1, sizeof(TapeAge));
    if (!t) return NULL;
    if (!delay_init(&t->dl, (int)(0.03f * sr)) || !delay_init(&t->dr, (int)(0.03f * sr))) {
        delay_free(&t->dl); delay_free(&t->dr); free(t); return NULL;
    }
    t->sr = sr;
    wander_init(&t->wow, 0x3A9E);
    wander_init(&t->flut, 0xF1A7);
    wander_init(&t->drop, 0xD80);
    rng_seed(&t->rng, 0x415E);
    t->drop_s = 1.f;
    return t;
}
static void age_destroy(void *st) { TapeAge *t = st; delay_free(&t->dl); delay_free(&t->dr); free(t); }
static void age_reset(void *st)
{
    TapeAge *t = st;
    delay_clear(&t->dl); delay_clear(&t->dr);
    t->lp1_l = t->lp2_l = t->hp_l = t->lp1_r = t->lp2_r = t->hp_r = 0;
}

static void age_process(void *st, float *l, float *r, int n, const float *v)
{
    TapeAge *t = st;
    /* v: wow, flutter, drive, age, hiss */
    float sr = t->sr;
    float base = 0.010f * sr;
    float wow_d = v[0] * 0.0035f * sr, flut_d = v[1] * 0.0003f * sr;
    float drive = 1.f + v[2] * 7.f, comp = 1.f / sqrtf(drive);
    float age = v[3];
    float a_lp = onepole_coef(18000.f * powf(2600.f / 18000.f, age), sr);
    float a_hp = onepole_coef(20.f + 230.f * age * age, sr);
    float hiss = v[4] * v[4] * 0.03f;
    float a_hiss = onepole_coef(7000.f, sr);
    float drop_amt = age > 0.45f ? (age - 0.45f) / 0.55f : 0.f;
    float s_drop = onepole_coef(30.f, sr);
    for (int i = 0; i < n; i++) {
        delay_write(&t->dl, l[i]);
        delay_write(&t->dr, r[i]);
        t->fph += 6.7f / sr;
        if (t->fph >= 1.f) t->fph -= 1.f;
        float m = base + wander_step(&t->wow, 0.55f / sr) * wow_d
                + (0.7f * sinf(TAU * t->fph) + 0.3f * wander_step(&t->flut, 9.f / sr)) * flut_d;
        float xl = delay_read_cubic(&t->dl, m), xr = delay_read_cubic(&t->dr, m);
        xl = soft_clip(xl * drive) * comp;
        xr = soft_clip(xr * drive) * comp;
        /* two lowpasses for a softer roll-off, then the low cut */
        t->lp1_l += a_lp * (xl - t->lp1_l); t->lp2_l += a_lp * (t->lp1_l - t->lp2_l);
        t->lp1_r += a_lp * (xr - t->lp1_r); t->lp2_r += a_lp * (t->lp1_r - t->lp2_r);
        t->hp_l += a_hp * (t->lp2_l - t->hp_l);
        t->hp_r += a_hp * (t->lp2_r - t->hp_r);
        float ol = t->lp2_l - t->hp_l, orr = t->lp2_r - t->hp_r;
        /* worn tape: the level sometimes sags */
        float dw = wander_step(&t->drop, 1.3f / sr);
        float target = 1.f - drop_amt * 0.6f * clampf((dw - 0.35f) / 0.65f, 0.f, 1.f);
        t->drop_s += (target - t->drop_s) * s_drop;
        t->hiss_l += a_hiss * (rng_bi(&t->rng) - t->hiss_l);
        t->hiss_r += a_hiss * (rng_bi(&t->rng) - t->hiss_r);
        l[i] = ol * t->drop_s + t->hiss_l * hiss;
        r[i] = orr * t->drop_s + t->hiss_r * hiss;
    }
}

const FxDef FX_TAPE_AGE = {
    .key = "tape_age", .name = "TAPE AGE", .about = "A worn cassette: wobble, warmth and hiss",
    .category = CAT_TEXTURE, .nparams = 5,
    .p = {
        { "WOW",     0.f, 1.f, 0.35f, CURVE_LIN, UNIT_PCT },
        { "FLUTTER", 0.f, 1.f, 0.25f, CURVE_LIN, UNIT_PCT },
        { "DRIVE",   0.f, 1.f, 0.3f,  CURVE_LIN, UNIT_PCT },
        { "AGE",     0.f, 1.f, 0.4f,  CURVE_LIN, UNIT_PCT },
        { "HISS",    0.f, 1.f, 0.2f,  CURVE_LIN, UNIT_PCT },
    },
    .has_tail = 0, .tap_param = -1, .load = 0.15f,
    .create = age_create, .destroy = age_destroy, .process = age_process, .reset = age_reset,
};
