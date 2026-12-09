/* SKIFF - small DSP building blocks shared by every effect.
 * Everything here is allocation-free except delay_init/delay_free, which are
 * only ever called from the main thread (when an effect is created). */
#ifndef SKIFF_DSP_H
#define SKIFF_DSP_H
#include <math.h>
#include <stdint.h>
#include <string.h>

#define TAU 6.28318530718f
#define PI_F 3.14159265359f

static inline float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }

/* Smooth saturation: ~linear for small signals, never exceeds +-1. */
static inline float soft_clip(float x)
{
    if (x > 3.f) return 1.f;
    if (x < -3.f) return -1.f;
    float x2 = x * x;
    return x * (27.f + x2) / (27.f + 9.f * x2);
}

static inline float db_to_gain(float db) { return powf(10.f, db / 20.f); }

/* One-pole coefficient for a lowpass at fc Hz. */
static inline float onepole_coef(float fc, float sr) { return 1.f - expf(-TAU * fc / sr); }

/* Gain per pass for a feedback loop of `len` samples to fall 60 dB in `t60` seconds. */
static inline float t60_gain(float len, float t60, float sr) { return powf(10.f, -3.f * len / (t60 * sr)); }

/* Dry/wet law used by every effect: at 50% both are at full level,
 * so turning MIX up adds the effect before it starts taking the dry away. */
static inline void mix_gains(float mix, float *dry, float *wet)
{
    *dry = clampf(2.f * (1.f - mix), 0.f, 1.f);
    *wet = clampf(2.f * mix, 0.f, 1.f);
}

/* ---------- random ---------- */

typedef struct { uint32_t s; } Rng;
static inline void rng_seed(Rng *r, uint32_t s) { r->s = s ? s : 0x1234567u; }
static inline uint32_t rng_u32(Rng *r)
{
    uint32_t x = r->s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return r->s = x;
}
static inline float rng_f(Rng *r) { return (float)(rng_u32(r) >> 8) * (1.f / 16777216.f); }   /* 0..1 */
static inline float rng_bi(Rng *r) { return rng_f(r) * 2.f - 1.f; }                            /* -1..1 */

/* Slowly wandering random value in -1..1, eased between random points. */
typedef struct { float a, b, ph; Rng rng; } Wander;
static inline void wander_init(Wander *w, uint32_t seed) { rng_seed(&w->rng, seed); w->a = rng_bi(&w->rng); w->b = rng_bi(&w->rng); w->ph = 0; }
static inline float wander_step(Wander *w, float inc)   /* inc = rate / sr */
{
    w->ph += inc;
    if (w->ph >= 1.f) { w->ph -= floorf(w->ph); w->a = w->b; w->b = rng_bi(&w->rng); }
    float t = w->ph * w->ph * (3.f - 2.f * w->ph);
    return w->a + (w->b - w->a) * t;
}

/* ---------- delay line ---------- */

typedef struct { float *buf; int mask; int w; } Delay;

int  delay_init(Delay *d, int min_len);   /* rounds up to a power of two; 0 on failure */
void delay_free(Delay *d);
static inline void delay_clear(Delay *d) { if (d->buf) memset(d->buf, 0, sizeof(float) * (size_t)(d->mask + 1)); d->w = 0; }
static inline int  delay_size(const Delay *d) { return d->mask + 1; }

/* Read before write: del = 1 is the most recent sample written. */
static inline void  delay_write(Delay *d, float x) { d->buf[d->w] = x; d->w = (d->w + 1) & d->mask; }
static inline float delay_tap(const Delay *d, int del) { return d->buf[(d->w - del) & d->mask]; }
static inline float delay_read(const Delay *d, float del)   /* linear, del >= 1 */
{
    int i = (int)del;
    float f = del - (float)i;
    float a = d->buf[(d->w - i) & d->mask];
    float b = d->buf[(d->w - i - 1) & d->mask];
    return a + (b - a) * f;
}
static inline float delay_read_cubic(const Delay *d, float del)   /* Hermite, del >= 2 */
{
    int i = (int)del;
    float f = del - (float)i;
    float x0 = d->buf[(d->w - i + 1) & d->mask];
    float x1 = d->buf[(d->w - i) & d->mask];
    float x2 = d->buf[(d->w - i - 1) & d->mask];
    float x3 = d->buf[(d->w - i - 2) & d->mask];
    float c1 = 0.5f * (x2 - x0);
    float c2 = x0 - 2.5f * x1 + 2.f * x2 - 0.5f * x3;
    float c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);
    return ((c3 * f + c2) * f + c1) * f + x1;
}

/* ---------- filters ---------- */

/* Topology-preserving state variable filter (Simper). */
typedef struct { float ic1, ic2, a1, a2, a3, k; } Svf;
static inline void svf_set(Svf *s, float fc, float res01, float sr)
{
    fc = clampf(fc, 10.f, sr * 0.45f);
    float g = tanf(PI_F * fc / sr);
    s->k = 2.f - 1.96f * clampf(res01, 0.f, 1.f);
    s->a1 = 1.f / (1.f + g * (g + s->k));
    s->a2 = g * s->a1;
    s->a3 = g * s->a2;
}
/* Returns lowpass; band and high are written if the pointers are given. */
static inline float svf_tick(Svf *s, float x, float *bp, float *hp)
{
    float v3 = x - s->ic2;
    float v1 = s->a1 * s->ic1 + s->a2 * v3;
    float v2 = s->ic2 + s->a2 * s->ic1 + s->a3 * v3;
    s->ic1 = 2.f * v1 - s->ic1;
    s->ic2 = 2.f * v2 - s->ic2;
    if (bp) *bp = v1;
    if (hp) *hp = x - s->k * v1 - v2;
    return v2;
}

/* Schroeder allpass used for diffusion. */
typedef struct { Delay d; int len; } Allpass;
static inline float allpass_tick(Allpass *a, float x, float g)
{
    float dl = delay_tap(&a->d, a->len);
    float w = x + g * dl;
    delay_write(&a->d, w);
    return dl - g * w;
}

/* Pitch shifter: one read head running at the new speed through a short
 * history of the sound. When it runs out of room it jumps, but first it
 * searches nearby for the spot where the waveform matches best, and then
 * crossfades there, so the joins don't flutter or go hollow. Mono. */
typedef struct {
    Delay d;
    float ph, win;                 /* win: the size it was asked for (sets the scale of everything) */
    float D, Dold, fade;           /* the head's delay, the old head while fading, fade 0..1 (1 = done) */
    int S, N, XF, W;               /* search range, compare length, crossfade length, working window */
} PitchShift;
int   pitch_init(PitchShift *p, float win_samples);
float pitch_tick(PitchShift *p, float x, float ratio);

/* Turn on flush-to-zero for the calling thread so decaying tails never hit slow denormals. */
void dsp_denormals_off(void);

#endif
