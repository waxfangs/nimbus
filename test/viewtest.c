/* VIEW checks on the PC: renders every style, times it, and runs a flash test
 * with harsh audio (bursts, sudden silence, chord jumps, noise). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../view.h"
#include "../draw.h"

#define FPS 30
#define SR 48000
static uint32_t fb[SCR_W * SCR_H];
static float L[1024], R[1024];
static double ph[4];

static float lin(int c) { float v = c / 255.f; return v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f); }
static float LIN[256];

/* the hardest sound to look at: loud bursts at 5 a second, silence, jumping chords, noise */
static void sound(int frame, int harsh)
{
    double t = (double)frame / FPS;
    static const float chords[4][3] = { { 110, 165, 220 }, { 146.8f, 220, 293.7f }, { 98, 147, 196 }, { 196, 247, 294 } };
    int ci = harsh ? (frame / 6) % 4 : (frame / 120) % 4;
    float gate = harsh ? (((frame / 3) & 1) ? 1.f : 0.f) : 0.5f + 0.3f * (float)sin(t * 0.4);
    if (harsh && (frame / 45) % 3 == 2) gate = 0;   /* stretches of silence */
    for (int i = 0; i < 1024; i++) {
        float s = 0;
        for (int k = 0; k < 3; k++) { ph[k] += 2 * M_PI * chords[ci][k] / SR; s += 0.25f * (float)sin(ph[k] + k * 0.3 * sin(ph[k] * 0.5)); }
        if (harsh) s += 0.2f * ((float)rand() / RAND_MAX - 0.5f);
        ph[3] += 2 * M_PI * 0.3 / SR;
        L[i] = s * gate * (0.9f + 0.1f * (float)sin(ph[3]));
        R[i] = s * gate * (0.9f - 0.1f * (float)sin(ph[3] + 1));
    }
}

static void save(const char *name)
{
    FILE *f = fopen(name, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCR_W, SCR_H);
    for (int i = 0; i < SCR_W * SCR_H; i++) { unsigned char c[3] = { fb[i] >> 16, fb[i] >> 8, fb[i] }; fwrite(c, 1, 3, f); }
    fclose(f);
}

#define RX 16
#define RY 12   /* the test watches finer regions (32 x 32) than the limiter uses */
int main(int argc, char **argv)
{
    int shots = argc > 1 && !strcmp(argv[1], "shots"), quick = argc > 1 && !strcmp(argv[1], "quick");
    for (int i = 0; i < 256; i++) LIN[i] = lin(i);
    view_init();
    int worst_all = 0, fail = 0;
    float worst_red = 0;
    int only = getenv("STYLE") ? atoi(getenv("STYLE")) : -1;
    for (int st = 0; st < VIEW_STYLES; st++)
        if (only < 0 || only == st)
        for (int pal = quick && argc > 2 ? atoi(argv[2]) : 0; pal < (quick ? (argc > 2 ? atoi(argv[2]) + 1 : 1) : VIEW_PALETTES); pal++) {
            float red_here = 0;
            ViewUi u = { 0 };
            u.style = st; u.palette = pal; u.brightness = 4; u.patch = "01 DEEP SPACE";
            static float series[RX * RY][FPS * 120];
            int frames = quick ? FPS * (argc > 3 ? atoi(argv[3]) : 40) : FPS * 120;   /* two minutes: one calm, one harsh */
            double ms = 0;
            u.t = 1000.0 * (st * 4 + pal);   /* a gap since the last style: the view rises from dark */
            for (int f = 0; f < frames; f++) {
                sound(f, f >= frames / 2);
                view_feed(L, R, 1024, 1.f / FPS);
                u.t += 1.0 / FPS;
                clock_t c0 = clock();
                view_draw(fb, &u);
                ms += (double)(clock() - c0) * 1000.0 / CLOCKS_PER_SEC;
                for (int ry = 0; ry < RY; ry++)
                    for (int rx = 0; rx < RX; rx++) {
                        float m = 0;
                        for (int y = ry * 32; y < ry * 32 + 32; y++)
                            for (int x = rx * 32; x < rx * 32 + 32; x++) {
                                uint32_t c = fb[y * SCR_W + x];
                                m += 0.2126f * LIN[(c >> 16) & 255] + 0.7152f * LIN[(c >> 8) & 255] + 0.0722f * LIN[c & 255];
                            }
                        series[ry * RX + rx][f] = m / 1024.f;
                    }
                if (f % 30 == 0) {   /* saturated red: share of the screen that is strongly red */
                    int n = 0;
                    for (int i = 0; i < SCR_W * SCR_H; i += 4) {
                        int r = (fb[i] >> 16) & 255, g = (fb[i] >> 8) & 255, b = fb[i] & 255;
                        if (r > 160 && LIN[r] / (LIN[r] + LIN[g] + LIN[b] + 1e-6f) >= 0.8f) n++;
                    }
                    float share = (float)n / (SCR_W * SCR_H / 4);
                    if (share > worst_red) worst_red = share;
                    if (share > red_here) red_here = share;
                    if (share > 0.3f && getenv("DUMP")) { save("/tmp/red.ppm"); printf("red at frame %d pal %d\n", f, pal); exit(0); }
                }
                if (shots && pal == 0 && f == FPS * 50) { char nm[64]; snprintf(nm, sizeof nm, "shots/view-%02d.ppm", st); save(nm); }
                if (shots && st == 3 && f == FPS * 50) { char nm[64]; snprintf(nm, sizeof nm, "shots/view-pal-%d.ppm", pal); save(nm); }
            }
            /* flashes: opposing swings of 10% or more (WCAG); count the most in any one second */
            int worst = 0;
            for (int r = 0; r < RX * RY; r++) {
                int ev[FPS * 120], ne = 0, dir = 0;
                float ref = series[r][0];
                for (int f = 1; f < frames; f++) {
                    float v = series[r][f];
                    if (dir >= 0 && v > ref) ref = v;
                    if (dir <= 0 && v < ref) ref = v;
                    if (dir >= 0 && ref - v >= 0.1f && fminf(v, ref) < 0.8f) { ev[ne++] = f; dir = -1; ref = v; }
                    else if (dir <= 0 && v - ref >= 0.1f && fminf(v, ref) < 0.8f) { ev[ne++] = f; dir = 1; ref = v; }
                }
                /* a flash is a pair of opposing transitions */
                for (int i = 0; i < ne; i++) {
                    int n = 0;
                    for (int j = i; j < ne && ev[j] - ev[i] < FPS; j++) n++;
                    if (n / 2 > worst) worst = n / 2;
                }
            }
            if (worst > worst_all) worst_all = worst;
            if (worst > 3) fail = 1;
            if (pal == 0 || quick) printf("%-12s %5.2f ms/frame   most flashes in a second: %d   red %.1f%%\n", VIEW_STYLE_NAMES[st], ms / frames, worst, red_here * 100);
            else if (worst || red_here > 0.05f) printf("%-12s palette %d: flashes %d  red %.1f%%\n", VIEW_STYLE_NAMES[st], pal, worst, red_here * 100);
        }
    printf("worst flashes/second anywhere: %d (limit 3)\nmost saturated-red screen share: %.1f%% (WCAG red-flash concern starts at 25%% of view)\n", worst_all, worst_red * 100);
    puts(fail ? "FLASH TEST FAILED" : "flash test passed");
    return fail;
}
