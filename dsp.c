/* SKIFF - DSP helpers that need memory or platform code */
#include <stdlib.h>
#include "dsp.h"
#if defined(__SSE__)
#include <xmmintrin.h>
#endif

int delay_init(Delay *d, int min_len)
{
    int n = 1;
    while (n < min_len) n <<= 1;
    d->buf = calloc((size_t)n, sizeof(float));
    d->mask = n - 1;
    d->w = 0;
    return d->buf != NULL;
}

void delay_free(Delay *d)
{
    free(d->buf);
    d->buf = NULL;
}

int pitch_init(PitchShift *p, float win_samples)
{
    p->win = win_samples;
    p->ph = 0;
    p->S = (int)(win_samples * 0.16f);   /* how far to look for a good join */
    p->N = (int)(win_samples * 0.11f);   /* how much waveform to compare */
    p->XF = (int)(win_samples * 0.12f);  /* the crossfade */
    p->W = (int)(win_samples * 1.3f);    /* the head's working range */
    p->D = p->W * 0.5f;
    p->Dold = p->D;
    p->fade = 1.f;
    return delay_init(&p->d, p->W + p->N + 2 * p->S + 64);
}

/* how well the waveform just behind delay a matches the one just behind delay b */
static float match(const Delay *d, int a, int b, int n, int step)
{
    float ab = 0, bb = 1e-9f;
    for (int k = 0; k < n; k += step) {
        float x = delay_tap(d, a + k), y = delay_tap(d, b + k);
        ab += x * y;
        bb += y * y;
    }
    return ab / sqrtf(bb);
}

float pitch_tick(PitchShift *p, float x, float ratio)
{
    delay_write(&p->d, x);
    float drift = 1.f - ratio;   /* how the head's delay changes each sample */
    p->D += drift;
    if (p->fade < 1.f) p->Dold += drift;
    /* out of room? jump, to the best-matching spot near the far end */
    float up = ratio > 1.f ? (ratio - 1.f) * (float)p->XF : 0.f, down = ratio < 1.f ? (1.f - ratio) * (float)p->XF : 0.f;
    float lo = 4.f + up, hi = (float)p->W - down;
    if (p->fade >= 1.f && (p->D < lo || p->D > hi)) {
        int nominal = p->D < lo ? p->W - p->S - 4 : (int)(lo + (float)p->S + 4.f);
        int cur = (int)lrintf(p->D);
        if (cur < 2) cur = 2;
        int best = nominal;
        float bs = -1e30f;
        for (int s = -p->S; s <= p->S; s += 4) {   /* coarse */
            int t = nominal + s;
            if (t < 2) continue;
            float m = match(&p->d, cur, t, p->N, 3);
            if (m > bs) { bs = m; best = t; }
        }
        int c0 = best;
        bs = -1e30f;
        for (int s = -3; s <= 3; s++) {   /* then fine */
            int t = c0 + s;
            if (t < 2) continue;
            float m = match(&p->d, cur, t, p->N, 1);
            if (m > bs) { bs = m; best = t; }
        }
        p->Dold = p->D;
        p->D = (float)best + (p->D - (float)cur);
        p->fade = 0.f;
    }
    float y = delay_read_cubic(&p->d, p->D < 2.f ? 2.f : p->D);
    if (p->fade < 1.f) {
        float o = delay_read_cubic(&p->d, p->Dold < 2.f ? 2.f : p->Dold);
        y = o + (y - o) * p->fade;
        p->fade += 1.f / (float)p->XF;
    }
    return y;
}

void dsp_denormals_off(void)
{
#if defined(__aarch64__)
    uint64_t fpcr;
    __asm__ volatile("mrs %0, fpcr" : "=r"(fpcr));
    fpcr |= (1u << 24);   /* FZ */
    __asm__ volatile("msr fpcr, %0" : : "r"(fpcr));
#elif defined(__SSE__)
    _mm_setcsr(_mm_getcsr() | 0x8040);   /* FTZ + DAZ */
#endif
}
