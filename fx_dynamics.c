/* Nimbus - dynamics: SWELL */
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
