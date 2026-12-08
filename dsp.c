/* Tacklebox - DSP helpers that need memory or platform code */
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
    return delay_init(&p->d, (int)win_samples + 8);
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
