/* Tacklebox - offline chain test: every factory patch, switching, trails, freeze, reorder.
 * Build and run on a PC:  make test */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include <unistd.h>
#include "../engine.h"
#include "../patch.h"
#include "../dsp.h"

#define SR 48000
#define BLK 256

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static long sample;
static int bad;
static float peak;

static float jump;   /* biggest sample-to-sample step, to catch clicks */
static float last_l;

static void run(float seconds, int with_input)
{
    float l[BLK], r[BLK];
    int blocks = (int)(seconds * SR / BLK);
    for (int b = 0; b < blocks; b++) {
        for (int i = 0; i < BLK; i++, sample++) {
            float t = (float)sample / SR;
            float x = with_input ? (sinf(TAU * 196.f * t) + 0.5f * sinf(TAU * 293.7f * t)) * 0.2f : 0.f;
            l[i] = r[i] = x;
        }
        engine_process(l, r, BLK);
        for (int i = 0; i < BLK; i++) {
            if (!isfinite(l[i]) || !isfinite(r[i])) bad = 1;
            peak = fmaxf(peak, fmaxf(fabsf(l[i]), fabsf(r[i])));
            jump = fmaxf(jump, fabsf(l[i] - last_l));
            last_l = l[i];
        }
    }
}

int main(void)
{
    unlink("/tmp/tacklebox-test-patches.txt");
    engine_init(SR);
    patch_init("/tmp/tacklebox-test-patches.txt");
    int fails = 0;

    for (int i = 0; i < NPATCHES; i++) {
        const Patch *p = patch_get(i);
        if (!p->used) continue;
        engine_load(p->slot);
        bad = 0; peak = 0;
        double t0 = now_s();
        run(4.f, 1);
        run(4.f, 0);
        double cpu = (now_s() - t0) / 8.0 * 100.0;
        printf("  %2d %-18s peak %.2f  weight %.2f  cpu %.2f%%%s\n", i + 1, p->name, peak, engine_weight(), cpu, bad ? "  NaN!" : "");
        fails += bad || peak > 1.01f;
    }

    /* trails: switch the hall off while it rings and make sure it fades then sleeps */
    SlotSpec s[NSLOTS] = { 0 };
    s[0].def = fx_find("hall"); s[0].on = 1;
    for (int k = 0; k < FX_MAXP; k++) s[0].knob[k] = k < s[0].def->nparams ? fx_param_default_knob(&s[0].def->p[k]) : 0;
    engine_load(s);
    run(2.f, 1);
    engine_set_on(0, 0);
    run(0.2f, 1);
    int ringing_early = engine_ringing(0);
    run(20.f, 1);
    int ringing_late = engine_ringing(0);
    printf("  trails: ringing after 0.2 s %s, asleep after 20 s %s\n", ringing_early ? "yes" : "NO", !ringing_late ? "yes" : "NO");
    fails += !ringing_early || ringing_late;

    /* freeze: catch, hold, release */
    engine_set_fx(1, fx_find("freeze"));
    engine_set_on(0, 1);
    run(2.f, 1);
    engine_action(1);
    run(0.1f, 1);
    int held = engine_action_active(1);
    peak = 0;
    run(4.f, 0);
    float held_peak = peak;
    engine_action(1);
    run(12.f, 0);
    printf("  freeze: held %s, sound while held %.2f, released %s\n", held ? "yes" : "NO", held_peak, !engine_action_active(1) ? "yes" : "NO");
    fails += !held || held_peak < 0.02f || engine_action_active(1);

    /* reorder and replace while running: look for clicks */
    jump = 0;
    run(1.f, 1);
    float smooth = jump;
    engine_swap(0, 1);
    engine_set_fx(2, fx_find("chorus"));
    engine_set_fx(0, NULL);
    run(1.f, 1);
    printf("  biggest step: steady %.3f, around changes %.3f\n", smooth, jump);

    /* patch round trip */
    SlotSpec cur[NSLOTS];
    engine_get(cur);
    patch_store(40, cur, NULL, 0.f);
    patch_init("/tmp/tacklebox-test-patches.txt");
    printf("  saved as '%s', reloads identical: %s\n", patch_get(40)->name, patch_same(patch_get(40), cur) ? "yes" : "NO");
    fails += !patch_same(patch_get(40), cur);

    engine_shutdown();
    printf(fails ? "%d FAILURES\n" : "all good\n", fails);
    return fails != 0;
}
