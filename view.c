/* SKIFF - VIEW: thirteen geometric pictures drawn from the sound.
 *
 * Every style reads the sound as 32 pitch ranges, each scaled to its own recent
 * loudest, so a quiet pad moves the picture as clearly as a loud one, and
 * silence leaves it sparse and still.
 *
 * Safety first. Lines are crisp, but nothing may change fast:
 *  - every pixel can only brighten or darken by a small step each frame, so a
 *    sharp line can't jump or shimmer, and anything new fades in;
 *  - on top of that the screen is split into 48 regions and none may change its
 *    overall brightness by more than LIMIT per frame;
 *  - motion is slow, shapes that depend on notes change gradually, styles and
 *    colours crossfade, and the palettes have no large areas of strong red.
 * That keeps the picture far below the 3-flashes-a-second line that broadcast
 * and web guidelines draw. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "view.h"
#include "draw.h"

#define PI_ 3.14159265f
#define NB 32                 /* pitch ranges, low to high */
#define HN 48                 /* history rows for RASTER (about 12 s) */
#define FFTN 1024
#define LIMIT 0.012f          /* most a region's brightness may change in one frame */
#define RX 8
#define RY 6                  /* limiter regions: 8 x 6 of 64 x 64 pixels */
#define STEP_UP 64            /* most a pixel may brighten in one frame (of 255) */
#define STEP_DOWN 24          /* ... or darken: on and off again takes half a second */

const char *const VIEW_STYLE_NAMES[VIEW_STYLES] = { "RASTER", "MANDALA", "SPIROGRAPH", "TUNNEL", "LATTICE", "FLOWER", "POLYGONS",
                                                    "LISSAJOUS", "HALO", "HEX FIELD", "STRINGS", "CUBES", "WEAVE" };
const char *const VIEW_PALETTE_NAMES[VIEW_PALETTES] = { "PRISM", "EMBER", "SEA", "MOSS" };

/* six colours per set, used in turn around each picture, on a dark ground */
static const Col PAL[VIEW_PALETTES][6] = {
    { { 70, 190, 185 }, { 235, 175, 90 }, { 150, 125, 230 }, { 225, 115, 150 }, { 235, 225, 205 }, { 90, 140, 230 } },
    { { 235, 175, 90 }, { 222, 132, 100 }, { 200, 112, 142 }, { 245, 205, 150 }, { 176, 122, 172 }, { 240, 225, 200 } },
    { { 70, 190, 185 }, { 90, 140, 230 }, { 120, 210, 170 }, { 60, 160, 210 }, { 190, 230, 220 }, { 110, 120, 220 } },
    { { 120, 190, 110 }, { 190, 200, 110 }, { 80, 170, 140 }, { 220, 210, 160 }, { 150, 200, 90 }, { 100, 150, 110 } },
};
static const Col GROUND[VIEW_PALETTES] = { { 8, 9, 20 }, { 14, 9, 14 }, { 5, 12, 18 }, { 8, 13, 9 } };

/* ---------- what the sound is doing ---------- */

static float band[NB], peak[NB], bn[NB], level, lpeak = 0.2f, lv, hist[HN][NB];
static float hist_t;
static float note = 57.f, note_cand = 57.f, note_held, note_since = 99.f;   /* the strongest note, once it has settled */
static float rate_hz = 48000.f;
void view_set_rate(float hz) { if (hz > 8000.f) rate_hz = hz; }

static float tw_re[FFTN / 2], tw_im[FFTN / 2], hann[FFTN];
static int brv[FFTN];

static void fft_init(void)
{
    for (int i = 0; i < FFTN / 2; i++) { tw_re[i] = cosf(2.f * PI_ * i / FFTN); tw_im[i] = -sinf(2.f * PI_ * i / FFTN); }
    for (int i = 0; i < FFTN; i++) hann[i] = 0.5f - 0.5f * cosf(2.f * PI_ * i / FFTN);
    int bits = 0;
    while ((1 << bits) < FFTN) bits++;
    for (int i = 0; i < FFTN; i++) { int r = 0; for (int b = 0; b < bits; b++) if (i & (1 << b)) r |= 1 << (bits - 1 - b); brv[i] = r; }
}
static void fft(float *re, float *im)
{
    for (int i = 0; i < FFTN; i++) { int j = brv[i]; if (j > i) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; } }
    for (int len = 2; len <= FFTN; len <<= 1) {
        int half = len >> 1, step = FFTN / len;
        for (int i = 0; i < FFTN; i += len)
            for (int k = 0; k < half; k++) {
                float wr = tw_re[k * step], wi = tw_im[k * step];
                int a = i + k, b = a + half;
                float xr = re[b] * wr - im[b] * wi, xi = re[b] * wi + im[b] * wr;
                re[b] = re[a] - xr; im[b] = im[a] - xi; re[a] += xr; im[a] += xi;
            }
    }
}

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

void view_feed(const float *l, const float *r, int n, float dt)
{
    static float re[FFTN], im[FFTN], m[FFTN];
    if (n > FFTN) n = FFTN;
    memset(m, 0, sizeof(m));
    for (int i = 0; i < n; i++) m[FFTN - n + i] = 0.5f * (l[i] + r[i]);
    float ms = 0;
    for (int i = 0; i < FFTN; i++) { ms += m[i] * m[i]; re[i] = m[i] * hann[i]; im[i] = 0; }
    fft(re, im);
    const float binhz = rate_hz / FFTN, norm = 1.f / ((FFTN / 4.f) * (FFTN / 4.f));
    for (int b = 0; b < NB; b++) {
        float f0 = 50.f * powf(240.f, (float)b / NB), f1 = 50.f * powf(240.f, (float)(b + 1) / NB);
        int k0 = (int)(f0 / binhz), k1 = (int)(f1 / binhz);
        if (k1 <= k0) k1 = k0 + 1;
        float p = 0;
        for (int k = k0; k < k1 && k < FFTN / 2; k++) p += (re[k] * re[k] + im[k] * im[k]) * norm;
        p /= (float)(k1 - k0);
        float v = clamp01((10.f * log10f(p + 1e-12f) + 66.f) / 54.f);
        band[b] += (v - band[b]) * (v > band[b] ? 0.25f : 0.06f);
        /* each range against its own recent loudest (forgets over about half a minute) */
        peak[b] = fmaxf(fmaxf(band[b], 0.2f), peak[b] * (1.f - 0.03f * dt));
        bn[b] = clamp01(band[b] / peak[b]);
        bn[b] *= bn[b];   /* a gentle curve, so changes read clearly */
    }
    float l0 = clamp01((10.f * log10f(ms / FFTN + 1e-12f) + 54.f) / 46.f);
    level += (l0 - level) * (l0 > level ? 0.12f : 0.03f);
    lpeak = fmaxf(fmaxf(level, 0.2f), lpeak * (1.f - 0.03f * dt));
    lv = clamp01(level / lpeak);
    /* the strongest note between about 90 Hz and 1.2 kHz; it has to hold for a
     * moment before the pictures follow it, so jittery detection can't flick them */
    if (l0 > 0.15f) {
        int kb = -1;
        float pb = 0;
        int ka = (int)(90.f / binhz), kz = (int)(1200.f / binhz);
        for (int k = ka < 2 ? 2 : ka; k <= kz && k < FFTN / 2; k++) { float p = re[k] * re[k] + im[k] * im[k]; if (p > pb) { pb = p; kb = k; } }
        if (kb > 0) {
            float nn = 69.f + 12.f * log2f((float)kb * binhz / 440.f);
            if (fabsf(nn - note_cand) > 0.8f) { note_cand = nn; note_held = 0; }
            else note_held += dt;
        }
    }
    note_since += dt;
    if (note_held > 1.5f && note_since > 6.f && fabsf(note_cand - note) > 0.8f) { note = note_cand; note_since = 0; }
    hist_t += dt;
    if (hist_t >= 0.25f) {
        hist_t = 0;
        memmove(hist[1], hist[0], sizeof(float) * NB * (HN - 1));
        memcpy(hist[0], bn, sizeof(bn));
    }
}

/* ---------- drawing helpers ---------- */

static uint32_t *px;                          /* the frame being drawn */
static uint32_t *snap, *prev_out;            /* crossfade snapshot, last frame shown */
static float plum[RX * RY], last_change;
static int have_prev;
static float lin[256];                        /* sRGB to linear light */
static int pal_i;                             /* the palette being drawn */

static inline uint32_t pack(Col c)
{
    int r = (int)c.r, g = (int)c.g, b = (int)c.b;
    r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b;
    return 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}
static Col pc(float i)   /* colour i of the set, blending between neighbours */
{
    float f = floorf(i);
    int a = ((int)f % 6 + 6) % 6, b = (a + 1) % 6;
    return col_mix(PAL[pal_i][a], PAL[pal_i][b], i - f);
}
static float B(int i) { return bn[i < 0 ? 0 : i > NB - 1 ? NB - 1 : i]; }
static void clear(void)
{
    uint32_t v = pack(GROUND[pal_i]);
    for (int i = 0; i < SCR_W * SCR_H; i++) px[i] = v;
}
static void poly(float cx, float cy, float r, int n, float rot, Col c, float a, float w)
{
    for (int k = 0; k < n; k++) {
        float a0 = rot + 2.f * PI_ * (float)k / (float)n, a1 = rot + 2.f * PI_ * (float)(k + 1) / (float)n;
        dr_line(cx + r * cosf(a0), cy + r * sinf(a0), cx + r * cosf(a1), cy + r * sinf(a1), c, a, w);
    }
}
static void fpoly(float cx, float cy, float r, int n, float rot, Col c, float a)
{
    for (int k = 0; k < n; k++) {
        float a0 = rot + 2.f * PI_ * (float)k / (float)n, a1 = rot + 2.f * PI_ * (float)(k + 1) / (float)n;
        dr_tri(cx, cy, cx + r * cosf(a0), cy + r * sinf(a0), cx + r * cosf(a1), cy + r * sinf(a1), c, a);
    }
}
static void circ(float cx, float cy, float r, Col c, float a, float w) { poly(cx, cy, r, (int)(r * 0.4f) + 20, 0, c, a, w); }
static void arc(float cx, float cy, float r, float a0, float a1, Col c, float a, float w)
{
    for (int k = 0; k < 6; k++) {
        float u0 = a0 + (a1 - a0) * (float)k / 6.f, u1 = a0 + (a1 - a0) * (float)(k + 1) / 6.f;
        dr_line(cx + r * cosf(u0), cy + r * sinf(u0), cx + r * cosf(u1), cy + r * sinf(u1), c, a, w);
    }
}
static unsigned hsh(int x, int y)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

void view_init(void)
{
    fft_init();
    snap = calloc(SCR_W * SCR_H, sizeof(uint32_t));
    prev_out = calloc(SCR_W * SCR_H, sizeof(uint32_t));
    for (int i = 0; i < 256; i++) { float c = (float)i / 255.f; lin[i] = c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f); }
    for (int b = 0; b < NB; b++) peak[b] = 0.2f;
}

#define CX (SCR_W / 2.f)
#define CY (SCR_H / 2.f)

/* ---------- the thirteen styles ---------- */

/* RASTER: scanlines lifted by the sound into slowly rolling terrain */
static void s_raster(float t)
{
    clear();
    for (int r = 0; r < 44; r++) {
        float y0 = 70.f + (float)r * 6.6f, depth = (float)r / 44.f, lx = 0, ly = 0;
        int age = (43 - r) * HN / 44;
        Col c = pc(depth * 3.f);
        for (int x = 0; x <= SCR_W; x += 6) {
            float u = (float)x / SCR_W, fb_ = fabsf(u - 0.5f) * 2.f * (NB - 1);
            int bi = (int)fb_;
            float fr = fb_ - (float)bi, v = (hist[age][bi] * (1.f - fr) + hist[age][bi < NB - 1 ? bi + 1 : bi] * fr) * (1.f - 0.7f * fabsf(u - 0.5f));
            float y = y0 - v * (30.f + 44.f * depth) - 3.f * sinf(u * 12.f + t * 0.4f + (float)r * 0.3f);
            if (x) dr_line(lx, ly, (float)x, y, c, 0.25f + 0.7f * depth, 1.2f);
            lx = (float)x; ly = y;
        }
    }
}

/* MANDALA: rings of stars turning in opposite directions; each ring's points sharpen with its own range */
static void s_mandala(float t)
{
    clear();
    for (int i = 0; i < 9; i++) {
        float b = B(i * 3 + 1), r0 = 18.f + (float)i * 19.f, amp = 3.f + 20.f * b;
        int n = 8 + 4 * (i % 3);
        float rot = t * 0.04f * (i % 2 ? 1.f : -1.f) + (float)i * 0.2f, lx = 0, ly = 0;
        Col c = pc((float)i * 0.5f);
        for (int k = 0; k <= n * 2; k++) {
            float a = rot + PI_ * (float)k / (float)n, r = r0 + ((k & 1) ? amp : -amp * 0.3f);
            float x = CX + r * cosf(a), y = CY + r * sinf(a);
            if (k) dr_line(lx, ly, x, y, c, 0.5f + 0.45f * b, 1.5f);
            lx = x; ly = y;
        }
        for (int k = 0; k < n; k++) {
            float a = rot + 2.f * PI_ * (float)k / (float)n;
            dr_disc(CX + (r0 + amp) * cosf(a), CY + (r0 + amp) * sinf(a), 1.2f + 2.f * b, c, 0.9f);
        }
    }
}

/* SPIROGRAPH: layered spirograph flowers; the note you hold sets the petals, loudness opens them */
static void spiro_figure(int fig, float t, float alpha)
{
    static const float RR[8][2] = { { 7, 3 }, { 7, 2 }, { 5, 2 }, { 8, 3 }, { 9, 4 }, { 10, 3 }, { 11, 4 }, { 6, 1 } };
    float R = RR[fig][0], r = RR[fig][1], d = 1.2f + 2.6f * lv, sc = 118.f / (R - r + d);
    for (int layer = 0; layer < 3; layer++) {
        float rot = t * 0.03f + (float)layer * 0.35f, shrink = 1.f - (float)layer * 0.14f * (0.6f + 0.4f * B(layer * 8 + 4));
        float ca = cosf(rot), sa = sinf(rot), lx = 0, ly = 0;
        Col c = pc((float)layer * 1.5f);
        const int N = 900;
        for (int i = 0; i <= N; i++) {
            float s = (float)i / N * 2.f * PI_ * r;
            float x = (R - r) * cosf(s) + d * cosf((R - r) / r * s), y = (R - r) * sinf(s) - d * sinf((R - r) / r * s);
            float X = CX + sc * shrink * (x * ca - y * sa), Y = CY + sc * shrink * (x * sa + y * ca);
            if (i) dr_line(lx, ly, X, Y, c, 0.8f * alpha, 1.2f);
            lx = X; ly = Y;
        }
    }
}
static void s_spiro(float t)
{
    static int fig = 0, from = 0;
    static float mix = 1.f, last_t = 0;
    int want = ((int)lrintf(note) % 12 + 12) % 8;
    float dt = fminf(0.1f, fmaxf(0.f, t - last_t));
    last_t = t;
    if (want != fig && mix >= 1.f) { from = fig; fig = want; mix = 0.f; }
    mix = fminf(1.f, mix + dt / 4.f);   /* four seconds from one flower to the next */
    clear();
    if (mix < 1.f) spiro_figure(from, t, 1.f - mix);
    spiro_figure(fig, t, mix);
}

/* TUNNEL: nested hexagons flowing slowly toward you, twisting more as it gets louder */
static void s_tunnel(float t)
{
    clear();
    float f = fmodf(t * 0.15f, 1.f);
    for (int i = 16; i >= 0; i--) {
        float z = (float)(i + 1) - f, r = 6.f * powf(1.28f, z);
        if (r > 330.f) continue;
        float tw = z * (0.04f + 0.12f * lv) + t * 0.02f, b = B(i * 2);
        float fade = fminf(1.f, z * 0.5f);   /* new rings appear gently at the centre */
        poly(CX, CY, r, 6, tw, pc((float)i * 0.4f), (0.2f + 0.75f * b) * fade, 1.f + r * 0.012f);
    }
}

/* LATTICE: a triangle grid rippling out from the centre as the sound swells */
static void s_lattice(float t)
{
    clear();
    const float s = 34;
    enum { NX = 18, NY = 14 };
    static float gx[NY][NX], gy[NY][NX];
    for (int j = 0; j < NY; j++)
        for (int i = 0; i < NX; i++) {
            float x = (float)(i - 1) * s + ((j & 1) ? s * 0.5f : 0) - 10.f, y = (float)(j - 1) * s * 0.866f;
            float dx = x - CX, dy = y - CY, d = sqrtf(dx * dx + dy * dy) + 1.f;
            float w = sinf(d * 0.035f - t * 0.8f) * (3.f + 15.f * B((int)fminf(d / 12.f, 23.f)));
            w = fmaxf(-0.4f * d, fminf(0.4f * d, w));   /* points near the middle never fold over */
            gx[j][i] = x + dx / d * w; gy[j][i] = y + dy / d * w;
        }
    for (int j = 0; j < NY; j++)
        for (int i = 0; i < NX; i++) {
            Col c = pc((float)(i + j) * 0.15f);
            float x = gx[j][i], y = gy[j][i];
            if (i < NX - 1) dr_line(x, y, gx[j][i + 1], gy[j][i + 1], c, 0.7f, 1.f);
            if (j < NY - 1) {
                int k = (j & 1) ? i : i - 1;
                if (k >= 0) dr_line(x, y, gx[j + 1][k], gy[j + 1][k], c, 0.7f, 1.f);
                if (k + 1 < NX) dr_line(x, y, gx[j + 1][k + 1], gy[j + 1][k + 1], c, 0.7f, 1.f);
            }
        }
}

/* FLOWER: the flower of life; every circle breathes and brightens with its own range */
static void s_flower(float t)
{
    clear();
    float R = 44.f + 16.f * lv, cxs[19], cys[19];
    int n = 0;
    cxs[n] = CX; cys[n++] = CY;
    for (int k = 0; k < 6; k++) { float a = (float)k * PI_ / 3.f + t * 0.02f; cxs[n] = CX + R * cosf(a); cys[n++] = CY + R * sinf(a); }
    for (int k = 0; k < 12; k++) {
        float a = (float)k * PI_ / 6.f + t * 0.02f, rr = (k & 1) ? R * 1.732f : R * 2.f;
        cxs[n] = CX + rr * cosf(a); cys[n++] = CY + rr * sinf(a);
    }
    for (int i = 0; i < 19; i++) { float b = B(i + 3); circ(cxs[i], cys[i], R * (0.9f + 0.25f * b), pc((float)i * 0.3f), 0.35f + 0.6f * b, 1.2f); }
    circ(CX, CY, R * 3.05f, pc(4), 0.6f, 1.5f);
    circ(CX, CY, R * 3.2f + 20.f * B(1), pc(2), 0.4f, 1.f);
}

/* POLYGONS: triangle to ten sides, nested, each growing with its own range */
static void s_polygons(float t)
{
    clear();
    for (int n = 10; n >= 3; n--) {
        float b = B((n - 3) * 4), r = 30.f + (float)(n - 3) * 18.f + 40.f * b, rot = t * 0.05f * ((n & 1) ? 1.f : -1.f) + (float)n;
        Col c = pc((float)n * 0.7f);
        fpoly(CX, CY, r, n, rot, c, 0.06f + 0.12f * b);
        poly(CX, CY, r, n, rot, c, 0.5f + 0.4f * b, 1.5f);
        for (int k = 0; k < n; k++) {
            float a = rot + 2.f * PI_ * (float)k / (float)n;
            dr_disc(CX + r * cosf(a), CY + r * sinf(a), 1.5f + b, c, 0.9f);
        }
    }
}

/* LISSAJOUS: a grid of looping figures, one per range, blooming when it plays */
static void s_lissajous(float t)
{
    clear();
    const int gx = 6, gy = 4;
    float cw = SCR_W / (float)gx, ch = SCR_H / (float)gy;
    for (int j = 0; j < gy; j++)
        for (int i = 0; i < gx; i++) {
            int bi = (j * gx + i) * (NB - 1) / (gx * gy - 1);
            float b = B(bi), amp = (0.15f + 0.85f * b) * cw * 0.36f, fa = (float)(1 + i % 4), fb = (float)(1 + j % 3 + (i == j));
            float cx = cw * ((float)i + 0.5f), cy = ch * ((float)j + 0.5f), lx = 0, ly = 0;
            Col c = pc((float)bi * 0.2f);
            for (int k = 0; k <= 120; k++) {
                float s = (float)k / 120.f * 2.f * PI_;
                float x = cx + amp * sinf(fa * s + t * 0.2f + (float)i), y = cy + amp * 0.85f * sinf(fb * s);
                if (k) dr_line(lx, ly, x, y, c, 0.45f + 0.45f * b, 1.2f);
                lx = x; ly = y;
            }
        }
}

/* HALO: a ring of spokes for the whole range of sound, around a turning core */
static void s_halo(float t)
{
    clear();
    const int n = 72;
    float r0 = 66.f + 12.f * lv;
    for (int k = 0; k < n; k++) {
        float a = t * 0.03f + 2.f * PI_ * (float)k / (float)n;
        int bi = abs((k % 36) - 18) * (NB - 1) / 18;
        float L = 6.f + 130.f * B(bi);
        Col c = pc((float)bi * 0.15f);
        dr_line(CX + r0 * cosf(a), CY + r0 * sinf(a), CX + (r0 + L) * cosf(a), CY + (r0 + L) * sinf(a), c, 0.9f, 3.f);
        dr_disc(CX + (r0 + L + 6.f) * cosf(a), CY + (r0 + L + 6.f) * sinf(a), 1.5f, c, 0.8f);
    }
    poly(CX, CY, r0 - 12.f, 12, -t * 0.05f, pc(4), 0.7f, 1.5f);
    float rc = (r0 - 12.f) * (0.5f + 0.15f * lv);
    fpoly(CX, CY, rc, 6, t * 0.07f, pc(2), 0.15f);
    poly(CX, CY, rc, 6, t * 0.07f, pc(2), 0.7f, 1.5f);
}

/* HEX FIELD: a honeycomb whose tiles swell and light from the centre out, low notes in the middle */
static void s_hexfield(float t)
{
    clear();
    const float s = 20, w = s * 1.732f;
    for (int j = -1; j < 14; j++)
        for (int i = -1; i < 16; i++) {
            float x = (float)i * w + ((j & 1) ? w / 2 : 0), y = (float)j * s * 1.5f;
            float dx = x - CX, dy = y - CY, d = sqrtf(dx * dx + dy * dy);
            float b = B((int)fminf(d / 9.f, NB - 1.f)), k = 0.2f + 0.72f * b;
            Col c = pc(d * 0.008f + t * 0.01f);
            fpoly(x, y, s * k, 6, PI_ / 6, c, 0.2f + 0.65f * b);
            poly(x, y, s * 0.95f, 6, PI_ / 6, c, 0.16f, 1.f);
        }
}

/* STRINGS: eleven strings, each swinging in its own shape with its own range */
static void s_strings(float t)
{
    clear();
    const int n = 11;
    for (int i = 0; i < n; i++) {
        float y0 = 40.f + (float)i * (304.f / (n - 1)), amp = 2.f + 28.f * B(i * 3), lx = 0, ly = 0;
        int mode = 1 + i % 5;
        Col c = pc((float)i * 0.35f);
        for (int x = 20; x <= 492; x += 3) {
            float u = (float)(x - 20) / 472.f, y = y0 + amp * sinf((float)mode * PI_ * u) * cosf(t * (0.25f + 0.06f * (float)mode) + (float)i);
            if (x > 20) dr_line(lx, ly, (float)x, y, c, 0.9f, 1.4f);
            lx = (float)x; ly = y;
        }
        for (int k = 0; k <= mode; k++) dr_disc(20.f + 472.f * (float)k / (float)mode, y0, 2.f, pc(4), 0.8f);
    }
}

/* CUBES: a little city of blocks rising with the sound, low notes at the back */
static void s_cubes(float t)
{
    clear();
    const int N = 11;
    const float s = 15;
    for (int j = N - 1; j >= 0; j--)
        for (int i = N - 1; i >= 0; i--) {
            float b = B((i + j) * (NB - 1) / (2 * N - 2));
            float h = 4.f + 50.f * b * (0.6f + 0.4f * sinf((float)i * 0.7f + (float)j * 0.5f + t * 0.3f));
            float x = CX + (float)(i - j) * s, y = 110.f + (float)(i + j) * s * 0.5f;
            Col top = pc((float)(i + j) * 0.12f), l = col_scale(top, 0.55f), r = col_scale(top, 0.75f);
            dr_tri(x, y - h, x + s, y - h + s * 0.5f, x, y - h + s, top, 1);
            dr_tri(x, y - h, x - s, y - h + s * 0.5f, x, y - h + s, top, 1);
            dr_tri(x - s, y - h + s * 0.5f, x, y - h + s, x, y + s, l, 1);
            dr_tri(x - s, y - h + s * 0.5f, x - s, y + s * 0.5f, x, y + s, l, 1);
            dr_tri(x + s, y - h + s * 0.5f, x, y - h + s, x, y + s, r, 1);
            dr_tri(x + s, y - h + s * 0.5f, x + s, y + s * 0.5f, x, y + s, r, 1);
        }
}

/* WEAVE: an endless maze of arcs that calmly loosens into curls as the sound grows */
static void s_weave(float t)
{
    clear();
    const float s = 32;
    for (int j = 0; j < 12; j++)
        for (int i = 0; i < 16; i++) {
            int bi = (i + j * 3) % NB;
            float b = B(bi), base = (float)((hsh(i, j) >> 4) & 1) * PI_ / 2.f;
            float rot = base + b * PI_ / 2.f * (0.5f + 0.5f * sinf(t * 0.2f + (float)i * 0.3f + (float)j * 0.2f));
            float cx = (float)i * s + s / 2, cy = (float)j * s + s / 2, w = 1.5f + 2.5f * b;
            Col c = pc((float)(i + j) * 0.2f);
            for (int q = 0; q < 2; q++) {
                float a = rot + (float)q * PI_;
                float kx = cx + (s / 2) * cosf(a + PI_ / 4) * 1.4142f, ky = cy + (s / 2) * sinf(a + PI_ / 4) * 1.4142f;
                arc(kx, ky, s / 2, a + PI_, a + 1.5f * PI_, c, 0.85f, w);
            }
        }
}

/* ---------- smoothing, the crossfade and the safety limit ---------- */

/* no pixel may brighten or darken faster than a small step per frame; the whole
 * colour moves together, so fading lines keep their colour */
static void steady(void)
{
    if (!have_prev) return;
    for (int i = 0; i < SCR_W * SCR_H; i++) {
        uint32_t c = px[i], o = prev_out[i];
        if (c == o) continue;
        int dr = (int)((c >> 16) & 255) - (int)((o >> 16) & 255), dg = (int)((c >> 8) & 255) - (int)((o >> 8) & 255), db = (int)(c & 255) - (int)(o & 255);
        int up = dr > dg ? dr : dg;
        up = up > db ? up : db;
        int down = dr < dg ? dr : dg;
        down = down < db ? down : db;
        int q = 256;   /* how much of the change to allow, of 256 */
        if (up > STEP_UP) q = STEP_UP * 256 / up;
        if (down < -STEP_DOWN) { int q2 = STEP_DOWN * 256 / -down; q = q2 < q ? q2 : q; }
        if (q >= 256) continue;
        int r = (int)((o >> 16) & 255) + dr * q / 256, g = (int)((o >> 8) & 255) + dg * q / 256, b = (int)(o & 255) + db * q / 256;
        px[i] = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
    }
}

static inline float lum(uint32_t c) { return 0.2126f * lin[(c >> 16) & 255] + 0.7152f * lin[(c >> 8) & 255] + 0.0722f * lin[c & 255]; }

/* no region of the screen may get brighter or darker faster than LIMIT per frame.
 * Where a region would, the picture there is held back toward the last frame. The
 * hold is spread smoothly between regions so no block edges show, and each region
 * is held at least as much as it needs. */
static void region_means(float *m)
{
    const int rw = SCR_W / RX, rh = SCR_H / RY;
    for (int ry = 0; ry < RY; ry++)
        for (int rx = 0; rx < RX; rx++) {
            float s = 0;
            for (int y = ry * rh; y < ry * rh + rh; y += 2)
                for (int x = rx * rw; x < rx * rw + rw; x += 2) s += lum(px[y * SCR_W + x]);
            m[ry * RX + rx] = s / (float)(rw * rh / 4);
        }
}

static void limit(void)
{
    const int rw = SCR_W / RX, rh = SCR_H / RY;
    float m[RX * RY], k[RX * RY], kk[RX * RY];
    if (!have_prev) { memset(plum, 0, sizeof(plum)); memset(prev_out, 0, sizeof(uint32_t) * SCR_W * SCR_H); }
    region_means(m);
    int any = 0;
    for (int i = 0; i < RX * RY; i++) {
        float d = fabsf(m[i] - plum[i]);
        k[i] = d > LIMIT ? LIMIT / d : 1.f;
        if (k[i] < 1.f) any = 1;
    }
    if (any) {
        /* each region takes the strongest hold among itself and its neighbours,
         * so smoothing between regions can only hold more, never less */
        for (int ry = 0; ry < RY; ry++)
            for (int rx = 0; rx < RX; rx++) {
                float v = 1.f;
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        int yy = ry + dy, xx = rx + dx;
                        if (yy >= 0 && yy < RY && xx >= 0 && xx < RX) v = fminf(v, k[yy * RX + xx]);
                    }
                kk[ry * RX + rx] = v;
            }
        static int x0[SCR_W], x1[SCR_W];
        static float wx[SCR_W];
        static int ready;
        if (!ready) {
            for (int x = 0; x < SCR_W; x++) {
                float f = ((float)x + 0.5f) / (float)rw - 0.5f;
                if (f < 0) f = 0;
                if (f > RX - 1) f = RX - 1;
                x0[x] = (int)f; x1[x] = x0[x] < RX - 1 ? x0[x] + 1 : x0[x]; wx[x] = f - (float)x0[x];
            }
            ready = 1;
        }
        for (int y = 0; y < SCR_H; y++) {
            float f = ((float)y + 0.5f) / (float)rh - 0.5f;
            if (f < 0) f = 0;
            if (f > RY - 1) f = RY - 1;
            int y0 = (int)f, y1 = y0 < RY - 1 ? y0 + 1 : y0;
            float wy = f - (float)y0;
            const float *r0 = kk + y0 * RX, *r1 = kk + y1 * RX;
            for (int x = 0; x < SCR_W; x++) {
                float a = r0[x0[x]] + (r0[x1[x]] - r0[x0[x]]) * wx[x], b = r1[x0[x]] + (r1[x1[x]] - r1[x0[x]]) * wx[x];
                float kv = a + (b - a) * wy;
                if (kv >= 0.999f) continue;
                int q = (int)(kv * 256.f);
                uint32_t c = px[y * SCR_W + x], o = prev_out[y * SCR_W + x];
                int rr = (int)((o >> 16) & 255) + ((((int)((c >> 16) & 255) - (int)((o >> 16) & 255)) * q) / 256);
                int gg = (int)((o >> 8) & 255) + ((((int)((c >> 8) & 255) - (int)((o >> 8) & 255)) * q) / 256);
                int bb = (int)(o & 255) + ((((int)(c & 255) - (int)(o & 255)) * q) / 256);
                px[y * SCR_W + x] = 0xFF000000u | ((uint32_t)rr << 16) | ((uint32_t)gg << 8) | (uint32_t)bb;
            }
        }
        region_means(m);   /* measure again, so the memory is exact */
    }
    last_change = 0;
    for (int i = 0; i < RX * RY; i++) { last_change = fmaxf(last_change, fabsf(m[i] - plum[i])); plum[i] = m[i]; }
    memcpy(prev_out, px, sizeof(uint32_t) * SCR_W * SCR_H);
    have_prev = 1;
}

float view_last_max_change(void) { return last_change; }

/* ---------- the info bar ---------- */

static void bar(const ViewUi *u)
{
    float a = u->bar;
    if (a > 0.01f) {
        for (int y = 0; y < 30; y++) dr_blend(0, y, SCR_W, 1, col(0, 0, 0), 0.5f * a * (1.f - (float)y / 30.f));
        dr_text(12, 8, "R A C K", 1, col(255, 170, 70), 0.9f * a);
        dr_text(70, 8, "VIEW", 1, col(232, 232, 236), 0.6f * a);
        char b[64];
        snprintf(b, sizeof(b), G_LEFT "  %s  " G_RIGHT, VIEW_STYLE_NAMES[u->style]);
        dr_text_c(SCR_W / 2, 6, b, 1, col(255, 255, 255), 0.9f * a);
        for (int k = 0; k < VIEW_STYLES; k++) dr_disc((float)(SCR_W / 2 - (VIEW_STYLES - 1) * 4 + k * 8), 19, 1.6f, col(255, 255, 255), (k == u->style ? 0.9f : 0.3f) * a);
        if (u->patch) dr_text_r(SCR_W - 12, 8, u->patch, 1, col(232, 232, 236), 0.7f * a);
        snprintf(b, sizeof(b), "%s%s", VIEW_PALETTE_NAMES[u->palette], u->drift ? "   DRIFT" : "");
        dr_text(12, 20, b, 1, col(232, 232, 236), 0.5f * a);
        for (int y = SCR_H - 26; y < SCR_H; y++) dr_blend(0, y, SCR_W, 1, col(0, 0, 0), 0.5f * a * (float)(y - (SCR_H - 26)) / 26.f);
        dr_text_c(SCR_W / 2, SCR_H - 13, G_LEFT G_RIGHT " STYLE   " G_UP G_DOWN " COLOUR   Y DRIFT   A HIDE   L1 SKIFF", 1, col(232, 232, 236), 0.75f * a);
    }
    if (u->toast && u->toast[0] && u->toast_a > 0) dr_text_c(SCR_W / 2, SCR_H - 30, u->toast, 1, col(255, 220, 150), u->toast_a);
    if (u->muted) {
        const char *m = "MUTED";
        int w = dr_text_w(m, 1) + 16;
        dr_round(SCR_W - 12 - w, SCR_H - 46, w, 13, 6, col(255, 190, 60), 0.8f);
        dr_text_c(SCR_W - 12 - w / 2, SCR_H - 43, m, 1, col(30, 20, 10), 1.f);
    }
}

/* ---------- frame ---------- */

void view_draw(uint32_t *fb, const ViewUi *u)
{
    static int last_style = -1, last_pal = -1;
    static double last_t = -1;
    static float xf;
    float t = (float)u->t;
    if (u->t - last_t > 0.5 || u->t < last_t) {   /* coming in: rise from dark */
        have_prev = 0; last_style = u->style; last_pal = u->palette; xf = 0;
    }
    if ((u->style != last_style || u->palette != last_pal) && have_prev) {
        memcpy(snap, prev_out, sizeof(uint32_t) * SCR_W * SCR_H);   /* crossfade from the old picture */
        xf = 1.f;
    }
    last_style = u->style;
    last_pal = u->palette;
    float dt = last_t < 0 ? 0.033f : fmaxf(0.f, fminf(0.1f, (float)(u->t - last_t)));
    last_t = u->t;

    px = fb;
    dr_target(fb);
    pal_i = (u->palette % VIEW_PALETTES + VIEW_PALETTES) % VIEW_PALETTES;
    switch (u->style) {
    case 0: s_raster(t); break;
    case 1: s_mandala(t); break;
    case 2: s_spiro(t); break;
    case 3: s_tunnel(t); break;
    case 4: s_lattice(t); break;
    case 5: s_flower(t); break;
    case 6: s_polygons(t); break;
    case 7: s_lissajous(t); break;
    case 8: s_halo(t); break;
    case 9: s_hexfield(t); break;
    case 10: s_strings(t); break;
    case 11: s_cubes(t); break;
    default: s_weave(t); break;
    }
    if (xf > 0) {   /* 2.5 seconds from the old picture to the new */
        int k = (int)(fminf(xf, 1.f) * 256.f);
        for (int i = 0; i < SCR_W * SCR_H; i++) {
            uint32_t a = px[i], b = snap[i];
            int r = (int)((a >> 16) & 255) + ((((int)((b >> 16) & 255) - (int)((a >> 16) & 255)) * k) >> 8);
            int g = (int)((a >> 8) & 255) + ((((int)((b >> 8) & 255) - (int)((a >> 8) & 255)) * k) >> 8);
            int bl = (int)(a & 255) + ((((int)(b & 255) - (int)(a & 255)) * k) >> 8);
            px[i] = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
        }
        xf -= dt / 2.5f;
    }
    steady();
    limit();
    bar(u);
    static const float BRIGHT[5] = { 0.75f, 0.9f, 1.f, 1.2f, 1.4f };
    dr_brightness(BRIGHT[u->brightness < 0 ? 0 : u->brightness > 4 ? 4 : u->brightness]);
}
