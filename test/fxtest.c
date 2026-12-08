/* Tacklebox - offline effect test: runs every effect at default, minimum, maximum and
 * random settings, checking for NaN/Inf, runaway levels and CPU cost.
 * Build and run on a PC:  make test */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include "../fx.h"
#include "../dsp.h"

#define SR 48000.f
#define BLK 256

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }

/* test signal: a soft synth chord for 3 s, a noise burst, then silence */
static void signal_at(long i, float *l, float *r)
{
    float t = (float)i / SR, x = 0;
    if (t < 3.f) {
        static const float hz[] = { 110.f, 164.8f, 220.f, 277.2f };
        for (int k = 0; k < 4; k++) x += sinf(TAU * hz[k] * t) * 0.12f;
        x *= fminf(t * 4.f, 1.f) * fminf((3.f - t) * 4.f, 1.f);
    } else if (t < 3.2f) {
        x = ((float)rand() / RAND_MAX * 2.f - 1.f) * 0.25f;
    }
    *l = x; *r = x * 0.9f;
}

static int run(const FxDef *d, const float *knob, const char *label, int act_at_blk, int verbose)
{
    void *st = d->create(SR);
    if (!st) { printf("  %-10s %-8s CREATE FAILED\n", d->name, label); return 1; }
    float v[FX_MAXP];
    for (int p = 0; p < d->nparams; p++) v[p] = fx_param_value(&d->p[p], knob[p]);
    float l[BLK], r[BLK];
    long total = (long)(12.f * SR) / BLK;
    double peak_in = 0, peak_out = 0, rms_in = 0, rms_out = 0, tail = 0;
    int bad = 0;
    double t0 = now_s();
    for (long b = 0; b < total; b++) {
        for (int i = 0; i < BLK; i++) {
            signal_at(b * BLK + i, &l[i], &r[i]);
            peak_in = fmax(peak_in, fabsf(l[i]));
            rms_in += l[i] * l[i];
        }
        if (b == act_at_blk && d->act) d->act(st);
        d->process(st, l, r, BLK, v);
        for (int i = 0; i < BLK; i++) {
            if (!isfinite(l[i]) || !isfinite(r[i])) bad = 1;
            double a = fmax(fabsf(l[i]), fabsf(r[i]));
            peak_out = fmax(peak_out, a);
            rms_out += l[i] * l[i];
            if (b * BLK + i > (long)(11.f * SR)) tail = fmax(tail, a);
        }
    }
    double secs = now_s() - t0;
    if (d->reset) d->reset(st);
    d->destroy(st);
    double load = secs / 12.0 * 100.0;
    int fail = bad || peak_out > 4.0;
    if (verbose || fail)
        printf("  %-10s %-8s peak in %.2f out %.2f  rms ratio %5.2f  tail@11s %.4f  cpu %.2f%%%s\n",
               d->name, label, peak_in, peak_out, sqrt(rms_out / (rms_in + 1e-12)), tail, load,
               bad ? "  NaN/Inf!" : peak_out > 4.0 ? "  TOO LOUD!" : "");
    return fail;
}

int main(void)
{
    dsp_denormals_off();
    int fails = 0;
    float knob[FX_MAXP];
    printf("Tacklebox effect test (%d effects)\n", fx_count());
    for (int i = 0; i < fx_count(); i++) {
        const FxDef *d = fx_get(i);
        for (int p = 0; p < d->nparams; p++) knob[p] = fx_param_default_knob(&d->p[p]);
        fails += run(d, knob, "default", 200, 1);
        for (int p = 0; p < d->nparams; p++) knob[p] = 0.f;
        fails += run(d, knob, "min", 200, 1);
        for (int p = 0; p < d->nparams; p++) knob[p] = 1.f;
        fails += run(d, knob, "max", 200, 1);
        srand(1234 + i);
        for (int k = 0; k < 20; k++) {
            for (int p = 0; p < d->nparams; p++) knob[p] = (float)rand() / RAND_MAX;
            fails += run(d, knob, "random", 100 + k * 10, 0);
        }
    }
    printf(fails ? "%d FAILURES\n" : "all good\n", fails);
    return fails != 0;
}
