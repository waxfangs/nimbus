/* RACK - VIEW: twelve video-synth styles driven by the sound.
 *
 * Safety first. Every frame goes through a limiter that splits the screen
 * into 48 regions and lets no region's brightness change by more than a small
 * step per frame (LIMIT, in linear light). A full swing from dark to bright
 * therefore takes several seconds and even a small flicker needs a quarter of
 * a second each way, which keeps the picture far below the 3-flashes-a-second
 * line that broadcast and web guidelines draw. On top of that the styles are
 * built slow and soft: no strobing, no tight high-contrast stripes or checks,
 * slow motion, gentle palettes without saturated red, and crossfades instead
 * of cuts. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "view.h"
#include "draw.h"

#define PI_ 3.14159265f
#define NB 32                 /* frequency bands, low to high */
#define NB_SHOWN 24           /* the bands MOSAIC and SLIT-SCAN show: up to about 2 kHz, where synths live */
#define HN 48                 /* band history rows (about 12 s) */
#define SLIT 256              /* slit-scan columns (about 50 s) */
#define FFTN 1024
#define LIMIT 0.012f          /* most a region's brightness may change in one frame */
#define RX 8
#define RY 6                  /* limiter regions: 8 x 6 of 64 x 64 pixels */

const char *const VIEW_STYLE_NAMES[VIEW_STYLES] = { "RASTER", "FEEDBACK", "OSCILLATORS", "COLORIZER", "MIRROR", "VECTOR",
                                                    "CHLADNI", "SLIT-SCAN", "LUMA ORB", "SNOW", "MOSAIC", "PHOSPHOR" };
const char *const VIEW_PALETTE_NAMES[VIEW_PALETTES] = { "EMBER", "SEA", "NEON", "PHOSPHOR" };

/* colourizer palettes: six steps from dark to light, each step a modest jump */
/* palettes: six stops from dark to light, blended smoothly. None runs dark to
 * purple to orange to white (the thermal-camera scale), and the lightest stop is
 * a soft glow rather than white, so nothing looks hot */
static const Col PAL[VIEW_PALETTES][6] = {
    { { 14, 10, 24 }, { 40, 22, 52 }, { 80, 42, 78 }, { 132, 76, 92 }, { 184, 124, 96 }, { 220, 172, 124 } },    /* ember - plum to amber */
    { { 4, 14, 20 }, { 8, 40, 56 }, { 20, 80, 94 }, { 50, 128, 128 }, { 108, 176, 160 }, { 176, 218, 198 } },    /* sea - deep teal to seafoam */
    { { 10, 8, 30 }, { 28, 26, 86 }, { 58, 58, 146 }, { 104, 82, 176 }, { 164, 122, 198 }, { 212, 180, 224 } },  /* neon - indigo to violet-pink */
    { { 4, 12, 8 }, { 10, 36, 22 }, { 22, 74, 44 }, { 48, 118, 72 }, { 98, 168, 110 }, { 168, 212, 168 } },     /* phosphor - soft greens */
};

/* ---------- what the sound is doing ---------- */

static float band[NB], level, hist[HN][NB], slit[SLIT][NB];
static float sc_l[FFTN], sc_r[FFTN];
static float hist_t, slit_t;
static int slit_n;   /* columns of slit history filled so far */

/* how many bands, from the bottom, actually have sound in them (at least 8) */
static int bands_in_use(const float *mx)
{
    int hi = 8;
    for (int b = 0; b < NB_SHOWN; b++) if (mx[b] > 0.3f) hi = b + 2 > hi ? b + 2 : hi;
    return hi > NB_SHOWN ? NB_SHOWN : hi;
}
static float note1 = 57.f, note2 = 64.f;      /* strongest two notes (MIDI) */
static float ch_n = 3, ch_m = 5, ch_n0 = 3, ch_m0 = 5, ch_mix = 1.f;   /* Chladni mode and its morph */
static float ra = 3.f, rb = 2.f, ra_t = 3.f, rb_t = 2.f;               /* Vector ratio */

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

/* the nearest simple interval to two notes, for the Vector figure */
static void pick_ratio(float f1, float f2)
{
    static const float R[6][2] = { { 2, 1 }, { 3, 2 }, { 4, 3 }, { 5, 4 }, { 5, 3 }, { 6, 5 } };
    float hi = fmaxf(f1, f2), lo = fminf(f1, f2);
    if (lo < 20.f) return;
    float r = hi / lo;
    while (r >= 2.05f) r *= 0.5f;
    for (int k = 0; k < 6; k++) if (fabsf(r / (R[k][0] / R[k][1]) - 1.f) < 0.03f) { ra_t = R[k][0]; rb_t = R[k][1]; return; }
}

void view_feed(const float *l, const float *r, int n, float dt)
{
    static float re[FFTN], im[FFTN];
    if (n > FFTN) n = FFTN;
    memset(sc_l, 0, sizeof(sc_l));
    memset(sc_r, 0, sizeof(sc_r));
    memcpy(sc_l + FFTN - n, l, sizeof(float) * (size_t)n);
    memcpy(sc_r + FFTN - n, r, sizeof(float) * (size_t)n);
    float ms = 0;
    for (int i = 0; i < FFTN; i++) {
        float m = 0.5f * (sc_l[i] + sc_r[i]);
        ms += m * m;
        re[i] = m * hann[i];
        im[i] = 0;
    }
    fft(re, im);
    /* bands from 50 Hz to 12 kHz, in dB, eased (fast-ish up, slow down) */
    const float binhz = rate_hz / FFTN, norm = 1.f / ((FFTN / 4.f) * (FFTN / 4.f));
    for (int b = 0; b < NB; b++) {
        float f0 = 50.f * powf(240.f, (float)b / NB), f1 = 50.f * powf(240.f, (float)(b + 1) / NB);
        int k0 = (int)(f0 / binhz), k1 = (int)(f1 / binhz);
        if (k1 <= k0) k1 = k0 + 1;
        float p = 0;
        for (int k = k0; k < k1 && k < FFTN / 2; k++) p += (re[k] * re[k] + im[k] * im[k]) * norm;
        p /= (float)(k1 - k0);
        float v = clamp01((10.f * log10f(p + 1e-12f) + 66.f) / 54.f);
        band[b] += (v - band[b]) * (v > band[b] ? 0.25f : 0.05f);
    }
    float lv = clamp01((10.f * log10f(ms / FFTN + 1e-12f) + 54.f) / 46.f);
    level += (lv - level) * (lv > level ? 0.12f : 0.03f);
    /* the strongest two notes between about 90 Hz and 1.2 kHz */
    if (lv > 0.15f) {
        int k1 = -1, k2 = -1;
        float p1 = 0, p2 = 0;
        for (int k = 2; k < 27; k++) {
            float p = re[k] * re[k] + im[k] * im[k];
            if (p > p1) { if (k1 >= 0 && abs(k1 - k) > 2) { p2 = p1; k2 = k1; } p1 = p; k1 = k; }
            else if (p > p2 && abs(k - k1) > 2) { p2 = p; k2 = k; }
        }
        if (k1 > 0) {
            float f1 = (float)k1 * binhz, nn = 69.f + 12.f * log2f(f1 / 440.f);
            if (fabsf(nn - note1) > 0.8f) {
                note1 = nn;
                int ni = (int)lrintf(nn);
                float tn = (float)(2 + ((ni % 12) % 4)), tm = tn + 1.f + (float)((ni / 3) % 3);
                if (tn != ch_n || tm != ch_m) { ch_n0 = ch_n; ch_m0 = ch_m; ch_n = tn; ch_m = tm; ch_mix = 0.f; }
            }
            if (k2 > 0) { note2 = 69.f + 12.f * log2f((float)k2 * binhz / 440.f); pick_ratio(f1, (float)k2 * binhz); }
        }
    }
    ch_mix = fminf(1.f, ch_mix + dt / 2.5f);
    ra += (ra_t - ra) * 0.01f;
    rb += (rb_t - rb) * 0.01f;
    /* history for the scrolling styles */
    hist_t += dt;
    if (hist_t >= 0.25f) {
        hist_t = 0;
        memmove(hist[1], hist[0], sizeof(float) * NB * (HN - 1));
        memcpy(hist[0], band, sizeof(band));
    }
    slit_t += dt;
    if (slit_t >= 0.2f) {
        slit_t = 0;
        memmove(slit[1], slit[0], sizeof(float) * NB * (SLIT - 1));
        memcpy(slit[0], band, sizeof(band));
        if (slit_n < SLIT) slit_n++;
    }
}

/* ---------- drawing helpers ---------- */

static uint32_t *px;                                  /* the frame being drawn */
static uint32_t *fbk, *phos, *snap, *prev_out;       /* feedback, phosphor trails, crossfade snapshot, limiter memory */
static float plum[RX * RY], last_change;
static int have_prev;
static float lin[256];                                /* sRGB to linear light */
static float noise[192][256];
static float orb_r[192][256], orb_c[192][256], mir_x[192][256], mir_y[192][256];
static float mos[24][32];

static inline uint32_t pack(Col c)
{
    int r = (int)c.r, g = (int)c.g, b = (int)c.b;
    r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b;
    return 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}
static inline void block2(int x, int y, uint32_t c)   /* one 2 x 2 block */
{
    uint32_t *p = px + y * SCR_W + x;
    p[0] = c; p[1] = c; p[SCR_W] = c; p[SCR_W + 1] = c;
}
/* one 2 x 2 block with a touch of ordered dither, so smooth gradients don't show contour lines */
static inline void block2d(int x, int y, Col c)
{
    static const float B[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    float d = B[(y >> 1) & 3][(x >> 1) & 3] / 16.f - 0.47f;
    block2(x, y, pack(col(c.r + d, c.g + d, c.b + d)));
}
static Col pal(int p, float v)   /* smooth, no steps */
{
    float x = (v < 0 ? 0 : v > 1 ? 1 : v) * 4.999f;
    int i = (int)x;
    return col_mix(PAL[p][i], PAL[p][i + 1], x - (float)i);
}
static void fill(Col c)
{
    uint32_t v = pack(c);
    for (int i = 0; i < SCR_W * SCR_H; i++) px[i] = v;
}
static float hsh(int x, int y)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xFFFF) / 65535.f;
}

void view_init(void)
{
    fft_init();
    fbk = calloc(SCR_W * SCR_H, sizeof(uint32_t));
    phos = calloc(SCR_W * SCR_H, sizeof(uint32_t));
    snap = calloc(SCR_W * SCR_H, sizeof(uint32_t));
    prev_out = calloc(SCR_W * SCR_H, sizeof(uint32_t));
    for (int i = 0; i < 256; i++) { float c = (float)i / 255.f; lin[i] = c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f); }
    for (int y = 0; y < 192; y++)
        for (int x = 0; x < 256; x++) {
            noise[y][x] = hsh(x, y);
            float dx = (float)(x * 2) - SCR_W / 2.f, dy = (float)(y * 2) - SCR_H / 2.f;
            float r = sqrtf(dx * dx + dy * dy), a = atan2f(dy, dx);
            orb_r[y][x] = r;
            orb_c[y][x] = 0.5f + 0.5f * cosf(a * 3.f);
            /* the mirror: fold the angle into one twelfth of the circle */
            float seg = 2.f * PI_ / 6.f, fa = fmodf(a + PI_, seg);
            if (fa > seg / 2.f) fa = seg - fa;
            mir_x[y][x] = r * cosf(fa);
            mir_y[y][x] = r * sinf(fa);
        }
}

/* ---------- the twelve styles ---------- */

/* RASTER: scanlines lifted by the sound into slowly rolling wireframe terrain */
static void s_raster(int p, float t)
{
    fill(col_scale(PAL[p][0], 0.5f));
    Col c1 = PAL[p][4], c2 = PAL[p][3];
    for (int r = 0; r < 44; r++) {
        float y0 = 70.f + (float)r * 6.6f, depth = (float)r / 44.f, lx = 0, ly = 0;
        int age = (43 - r) * HN / 44;
        for (int x = 0; x <= SCR_W; x += 6) {
            float u = (float)x / SCR_W, fb_ = fabsf(u - 0.5f) * 2.f * (NB - 1);
            int bi = (int)fb_;
            float fr = fb_ - (float)bi, v = (hist[age][bi] * (1.f - fr) + hist[age][bi < NB - 1 ? bi + 1 : bi] * fr) * (1.f - 0.8f * fabsf(u - 0.5f));
            float y = y0 - v * (30.f + 40.f * depth) - 3.f * sinf(u * 12.f + t * 0.4f + (float)r * 0.3f);
            if (x) {
                if (r & 1) dr_line(lx, ly, (float)x, y, c2, 0.15f + 0.4f * depth, 2.5f);   /* a soft glow on every other line is plenty */
                dr_line(lx, ly, (float)x, y, c1, 0.2f + 0.6f * depth, 1.f);
            }
            lx = (float)x; ly = y;
        }
    }
}

/* FEEDBACK: the screen filmed by its own camera; each frame is the last one
 * turned a little and grown a little, so trails flow outward into a slow tunnel */
static void s_feedback(int p, float t)
{
    float a = 0.006f + 0.006f * level, sc = 0.975f, ca = cosf(a) * sc, sa = sinf(a) * sc;
    float cx = SCR_W / 2.f, cy = SCR_H / 2.f;
    for (int y = 0; y < SCR_H; y++)
        for (int x = 0; x < SCR_W; x++) {
            float dx = (float)x - cx, dy = (float)y - cy;
            int sx = (int)(cx + dx * ca + dy * sa + 0.5f), sy = (int)(cy - dx * sa + dy * ca + 0.5f);
            sx = sx < 0 ? 0 : sx > SCR_W - 1 ? SCR_W - 1 : sx;
            sy = sy < 0 ? 0 : sy > SCR_H - 1 ? SCR_H - 1 : sy;
            uint32_t s = fbk[sy * SCR_W + sx];
            /* fade softly; blue lasts a touch longer so trails cool as they go */
            int r = (int)(((s >> 16) & 255) * 0.96f), g = (int)(((s >> 8) & 255) * 0.965f), b = (int)((s & 255) * 0.97f);
            px[y * SCR_W + x] = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
        }
    /* the source: a soft glowing shape breathing with the sound, brightest at its
     * rim, its outline and colour wandering slowly */
    Col c = pal(p, 0.62f + 0.3f * sinf(t * 0.05f));
    float rr = 30.f + 44.f * level, ph1 = t * 0.2f, ph2 = -t * 0.15f, m1 = 0.08f + 0.14f * band[4], m2 = 0.05f + 0.1f * band[12];
    int R = (int)(rr * 1.3f) + 2;
    for (int y = (int)cy - R; y <= (int)cy + R; y++)
        for (int x = (int)cx - R; x <= (int)cx + R; x++) {
            if (y < 0 || y >= SCR_H || x < 0 || x >= SCR_W) continue;
            float dx = (float)x - cx, dy = ((float)y - cy) / 0.8f, d = sqrtf(dx * dx + dy * dy), an = atan2f(dy, dx);
            float edge = rr * (1.f + m1 * sinf(3.f * an + ph1) + m2 * sinf(5.f * an + ph2)), u = d / edge;
            if (u >= 1.f) continue;
            float a = (0.12f + 0.4f * u * u) * fminf(1.f, (1.f - u) * 6.f);   /* dim middle, glowing rim, soft edge */
            uint32_t o = px[y * SCR_W + x];
            float r = (float)((o >> 16) & 255), g = (float)((o >> 8) & 255), b = (float)(o & 255);
            px[y * SCR_W + x] = pack(col(r + (c.r - r) * a, g + (c.g - g) * a, b + (c.b - b) * a));
        }
    memcpy(fbk, px, sizeof(uint32_t) * SCR_W * SCR_H);
}

/* OSCILLATORS: three slow video oscillators drifting through each other; soft, wide waves */
static void s_osc(int p, float t)
{
    float k1 = 0.012f + 0.004f * band[3], k2 = 0.009f + 0.003f * band[10];
    for (int y = 0; y < SCR_H; y += 2)
        for (int x = 0; x < SCR_W; x += 2) {
            float r = orb_r[y >> 1][x >> 1];
            float v = 0.5f + 0.17f * sinf((float)x * k1 + (float)y * 0.004f + t * 0.16f)
                           + 0.17f * sinf(((float)x * 0.5f + (float)y) * k2 - t * 0.11f)
                           + 0.12f * sinf(r * 0.016f - t * 0.2f + 2.f * level);
            block2d(x, y, (pal(p, v)));
        }
}

/* COLORIZER: soft shapes, one per part of the sound, keyed into flat bands of colour */
static void s_colorizer(int p, float t)
{
    float bx[6], by[6], bw[6];
    for (int k = 0; k < 6; k++) {
        bx[k] = 256.f + 150.f * sinf(t * 0.05f * (float)(k + 1) + (float)k);
        by[k] = 192.f + 110.f * cosf(t * 0.06f * (float)(k + 2) + (float)k * 2.f);
        bw[k] = (0.5f + band[k * 5]) * 2600.f;
    }
    for (int y = 0; y < SCR_H; y += 2)
        for (int x = 0; x < SCR_W; x += 2) {
            float v = 0;
            for (int k = 0; k < 6; k++) { float dx = (float)x - bx[k], dy = (float)y - by[k]; v += bw[k] / (dx * dx + dy * dy + 900.f); }
            block2d(x, y, (pal(p, fminf(0.99f, v * 0.28f))));
        }
}

/* MIRROR: one slice of pattern folded six ways; the sound pushes it outward */
static void s_mirror(int p, float t)
{
    float k1 = 0.035f, ph = t * 0.3f + band[3] * 2.f;
    for (int y = 0; y < SCR_H; y += 2)
        for (int x = 0; x < SCR_W; x += 2) {
            float mx = mir_x[y >> 1][x >> 1], my = mir_y[y >> 1][x >> 1], r = orb_r[y >> 1][x >> 1];
            float v = 0.5f + 0.3f * sinf(mx * k1 - ph) * cosf(my * 0.06f + t * 0.12f) + 0.2f * sinf(r * 0.02f - t * 0.3f);
            block2d(x, y, (pal(p, v)));
        }
}

/* VECTOR: a pendulum figure on a vector screen; the interval you play sets its shape */
static void s_vector(int p, float t)
{
    fill(col_scale(PAL[p][0], 0.4f));
    float cx = SCR_W / 2.f, cy = SCR_H / 2.f + 6.f, amp = 0.55f + 0.45f * level, lx = 0, ly = 0;
    Col c1 = PAL[p][5], c2 = PAL[p][3];
    for (int i = 0; i <= 1500; i++) {
        float s = (float)i / 1500.f * 90.f, d = expf(-s * 0.016f), ph = t * 0.15f;
        float x = cx + amp * d * (140.f * sinf(ra * s + ph + 1.5708f) + 30.f * sinf(1.001f * s));
        float y = cy + amp * d * (120.f * sinf(rb * s + ph * 0.7f) + 30.f * sinf(1.0015f * s + 1.5708f));
        if (i) { if (i & 1) dr_line(lx, ly, x, y, c2, 0.1f, 3.f); dr_line(lx, ly, x, y, c1, 0.2f + 0.45f * (float)i / 1500.f, 1.f); }
        lx = x; ly = y;
    }
    char rt[16];
    snprintf(rt, sizeof(rt), "%d : %d", (int)lrintf(ra_t), (int)lrintf(rb_t));
    dr_text_c(SCR_W / 2, SCR_H - 44, rt, 1, c1, 0.35f);
}

/* CHLADNI: the still lines of a vibrating plate for your strongest note, glowing */
static void s_chladni(int p, float t)
{
    static float cu[2][256], cv[2][256], cu2[2][256], cv2[2][256];
    float N[2] = { ch_n0, ch_n }, M[2] = { ch_m0, ch_m };
    for (int k = 0; k < 2; k++)
        for (int i = 0; i < 256; i++) {
            float u = (float)(i * 2 - 64) / 384.f, w = (float)(i * 2) / 384.f;
            cu[k][i] = cosf(N[k] * PI_ * u); cu2[k][i] = cosf(M[k] * PI_ * u);
            cv[k][i] = cosf(M[k] * PI_ * w); cv2[k][i] = cosf(N[k] * PI_ * w);
        }
    float mix = ch_mix * ch_mix * (3.f - 2.f * ch_mix), sharp = 3.f + 2.f * level + 0.5f * sinf(t * 0.2f);
    for (int y = 0; y < SCR_H; y += 2)
        for (int x = 0; x < SCR_W; x += 2) {
            int i = x >> 1, j = y >> 1;
            float f0 = cu[0][i] * cv[0][j] - cu2[0][i] * cv2[0][j], f1 = cu[1][i] * cv[1][j] - cu2[1][i] * cv2[1][j];
            float f = f0 + (f1 - f0) * mix, v = 1.f - fminf(1.f, fabsf(f) * sharp);
            block2d(x, y, (pal(p, v * v * 0.99f)));
        }
}

/* SLIT-SCAN: the last minute of sound smeared sideways through time; each pitch
 * range is scaled to its own loudest moment so the whole height has texture */
static void s_slit(int p, float t)
{
    (void)t;
    float mx[NB];
    int n = slit_n < 2 ? 2 : slit_n;
    for (int b = 0; b < NB; b++) {
        mx[b] = 0.25f;
        for (int a = 0; a < n; a++) mx[b] = fmaxf(mx[b], slit[a][b]);
    }
    static float nbs = 12.f;
    nbs += ((float)bands_in_use(mx) - nbs) * 0.01f;
    for (int x = 0; x < SCR_W; x += 2) {
        int age = ((SCR_W - 2 - x) >> 1) * n / 256;   /* until a minute has gone by, what there is is stretched across */
        for (int y = 0; y < SCR_H; y += 2) {
            float fb_ = (1.f - (float)y / SCR_H) * (nbs - 1.f);
            int bi = (int)fb_, bj = bi + 1;
            float fr = fb_ - (float)bi, v = slit[age][bi] / mx[bi] * (1.f - fr) + slit[age][bj] / mx[bj] * fr;
            block2d(x, y, (pal(p, 0.08f + 0.8f * v * v)));
        }
    }
}

/* LUMA ORB: a breathing orb, its brightness keyed into rings of colour */
static void s_orb(int p, float t)
{
    float r0 = 70.f + 40.f * level;
    float b[8];
    for (int k = 0; k < 8; k++) b[k] = band[k * 4];
    for (int y = 0; y < SCR_H; y += 2)
        for (int x = 0; x < SCR_W; x += 2) {
            float r = orb_r[y >> 1][x >> 1], c = orb_c[y >> 1][x >> 1];
            float fb_ = c * 6.99f;
            int bi = (int)fb_;
            float fr = fb_ - (float)bi;
            fr = fr * fr * (3.f - 2.f * fr);   /* eased, so the rays stay soft */
            float bv = b[bi] * (1.f - fr) + b[bi + 1] * fr;
            float v = expf(-r / (r0 + 30.f * bv)) * 1.2f + 0.03f * sinf(r * 0.12f - t * 0.6f);
            block2d(x, y, (pal(p, fminf(0.99f, v))));
        }
}

/* SNOW: slow, faint grain (never flickering static), with motes rising where the sound is */
static void s_snow(int p, float t)
{
    fill(col_scale(PAL[p][0], 0.6f));
    int ox = (int)(t * 3.f) % 256, oy = (int)(t * 5.f) % 192;
    Col g = PAL[p][2];
    for (int y = 0; y < SCR_H; y += 2)
        for (int x = 0; x < SCR_W; x += 2) {
            float n = noise[((y >> 1) + oy) % 192][((x >> 1) + ox) % 256];
            if (n > 0.6f) dr_blend(x, y, 2, 2, g, (n - 0.6f) * 0.35f);
        }
    for (int k = 0; k < 140; k++) {
        float sp = 4.f + hsh(k, 5) * 10.f, x = hsh(k, 1) * SCR_W + 14.f * sinf(t * 0.2f + (float)k), y = fmodf(hsh(k, 2) * SCR_H - t * sp, (float)SCR_H);
        if (y < 0) y += SCR_H;
        float b = band[k % NB];
        Col c = PAL[p][3 + k % 3];
        dr_glow(x, y, 4.f + 8.f * b, c, 0.15f + 0.35f * b);
        dr_disc(x, y, 1.f + b, c, 0.8f);
    }
}

/* MOSAIC: the sound's recent past as big, slowly changing video pixels:
 * low notes on the left, high on the right, newest at the top */
static void s_mosaic(int p, float t)
{
    (void)t;
    const int cw = 16, cols = SCR_W / cw, rows = SCR_H / cw;
    float mx[NB];
    for (int b = 0; b < NB; b++) { mx[b] = 0.25f; for (int a = 0; a < HN; a++) mx[b] = fmaxf(mx[b], hist[a][b]); }
    static float nbs = 12.f;   /* the band range eases, so the picture never jumps */
    nbs += ((float)bands_in_use(mx) - nbs) * 0.01f;
    int nb = (int)(nbs + 0.5f);
    for (int row = 0; row < rows; row++)
        for (int c = 0; c < cols; c++) {
            int bi = c * nb / cols;
            float v = hist[row * HN / rows][bi] / mx[bi];
            mos[row][c] += (v - mos[row][c]) * 0.04f;   /* cells ease, they never flicker */
            uint32_t col_ = pack(pal(p, 0.06f + 0.8f * mos[row][c] * mos[row][c]));
            for (int yy = row * cw; yy < row * cw + cw; yy++)
                for (int xx = c * cw; xx < c * cw + cw; xx++) px[yy * SCR_W + xx] = col_;
            dr_blend(c * cw, row * cw, cw, 1, col(0, 0, 0), 0.15f);
            dr_blend(c * cw, row * cw, 1, cw, col(0, 0, 0), 0.15f);
        }
}

/* PHOSPHOR: left against right on a slow-fading scope */
static void s_phosphor(int p, float t)
{
    (void)t;
    for (int i = 0; i < SCR_W * SCR_H; i++) {
        uint32_t s = phos[i];
        int r = (int)(((s >> 16) & 255) * 0.86f), g = (int)(((s >> 8) & 255) * 0.86f), b = (int)((s & 255) * 0.86f);
        px[i] = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
    }
    float cx = SCR_W / 2.f, cy = SCR_H / 2.f;
    Col grid = PAL[p][2];
    for (int k = -4; k <= 4; k++) {
        dr_hline(56, SCR_W - 57, (int)(cy + (float)k * 36.f), grid, k ? 0.05f : 0.1f);
        dr_vline((int)(cx + (float)k * 36.f), 40, SCR_H - 41, grid, k ? 0.05f : 0.1f);
    }
    float pk = 1e-4f;
    for (int i = 0; i < FFTN; i++) pk = fmaxf(pk, fmaxf(fabsf(sc_l[i]), fabsf(sc_r[i])));
    float gain = fminf(150.f / pk, 2000.f) * (0.4f + 0.6f * level);
    Col c1 = PAL[p][5], c2 = PAL[p][3];
    float lx = 0, ly = 0;
    for (int i = 0; i < FFTN; i += 2) {
        float x = cx + (sc_l[i] - sc_r[i]) * gain, y = cy - (sc_l[i] + sc_r[i]) * gain * 0.5f;
        x = fminf(fmaxf(x, 40.f), SCR_W - 40.f); y = fminf(fmaxf(y, 30.f), SCR_H - 30.f);
        if (i) { dr_line(lx, ly, x, y, c2, 0.15f, 3.f); dr_line(lx, ly, x, y, c1, 0.5f, 1.f); }
        lx = x; ly = y;
    }
    memcpy(phos, px, sizeof(uint32_t) * SCR_W * SCR_H);
}

/* ---------- the finish, the crossfade and the safety limit ---------- */

/* the shared analog finish: a gentle wobble per line, a little colour bleed, scanlines, a soft vignette */
static void crt(float t)
{
    static uint32_t src[SCR_W * SCR_H];
    static float vig[SCR_H / 2 + 1][SCR_W / 2 + 1];
    static int vig_done;
    if (!vig_done) {
        for (int y = 0; y <= SCR_H / 2; y++)
            for (int x = 0; x <= SCR_W / 2; x++) {
                float vx = (float)x / (SCR_W / 2), vy = (float)y / (SCR_H / 2);
                vig[y][x] = 1.f - 0.32f * (vx * vx + vy * vy);
            }
        vig_done = 1;
    }
    memcpy(src, px, sizeof(src));
    for (int y = 0; y < SCR_H; y++) {
        int sh = (int)lrintf(1.0f * sinf((float)y * 0.045f + t * 0.8f) + 0.5f * sinf((float)y * 0.3f + t * 2.f));
        float scan = (y & 1) ? 0.8f : 1.f;
        const uint32_t *row = src + y * SCR_W;
        int vy = abs(y - SCR_H / 2);
        for (int x = 0; x < SCR_W; x++) {
            int xr = x - 1 - sh, xg = x - sh, xb = x + 1 - sh;
            xr = xr < 0 ? 0 : xr > SCR_W - 1 ? SCR_W - 1 : xr;
            xg = xg < 0 ? 0 : xg > SCR_W - 1 ? SCR_W - 1 : xg;
            xb = xb < 0 ? 0 : xb > SCR_W - 1 ? SCR_W - 1 : xb;
            float k = scan * vig[vy][abs(x - SCR_W / 2)];
            int r = (int)((float)((row[xr] >> 16) & 255) * k), g = (int)((float)((row[xg] >> 8) & 255) * k), b = (int)((float)(row[xb] & 255) * k);
            px[y * SCR_W + x] = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
        }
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
        for (int k = 0; k < VIEW_STYLES; k++) dr_disc((float)(SCR_W / 2 - 44 + k * 8), 19, 1.6f, col(255, 255, 255), (k == u->style ? 0.9f : 0.3f) * a);
        if (u->patch) dr_text_r(SCR_W - 12, 8, u->patch, 1, col(232, 232, 236), 0.7f * a);
        snprintf(b, sizeof(b), "%s%s", VIEW_PALETTE_NAMES[u->palette], u->drift ? "   DRIFT" : "");
        dr_text(12, 20, b, 1, col(232, 232, 236), 0.5f * a);
        for (int y = SCR_H - 26; y < SCR_H; y++) dr_blend(0, y, SCR_W, 1, col(0, 0, 0), 0.5f * a * (float)(y - (SCR_H - 26)) / 26.f);
        dr_text_c(SCR_W / 2, SCR_H - 13, G_LEFT G_RIGHT " STYLE   " G_UP G_DOWN " COLOUR   Y DRIFT   A HIDE   L1 RACK", 1, col(232, 232, 236), 0.75f * a);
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
    if (u->t - last_t > 0.5 || u->t < last_t) {   /* no leftovers from last time */
        memset(fbk, 0, sizeof(uint32_t) * SCR_W * SCR_H);
        memset(phos, 0, sizeof(uint32_t) * SCR_W * SCR_H);
        have_prev = 0; last_style = u->style; last_pal = u->palette; xf = 0; }   /* coming in: rise from dark */
    if ((u->style != last_style || u->palette != last_pal) && have_prev) {
        memcpy(snap, prev_out, sizeof(uint32_t) * SCR_W * SCR_H);   /* crossfade from the old picture */
        xf = 1.f;
        if (u->style == 1 && last_style != 1) memset(fbk, 0, sizeof(uint32_t) * SCR_W * SCR_H);
    }
    last_style = u->style;
    last_pal = u->palette;
    float dt = last_t < 0 ? 0.033f : fmaxf(0.f, fminf(0.1f, (float)(u->t - last_t)));
    last_t = u->t;

    px = fb;
    dr_target(fb);
    int p = u->palette % VIEW_PALETTES;
    switch (u->style) {
    case 0: s_raster(p, t); break;
    case 1: s_feedback(p, t); break;
    case 2: s_osc(p, t); break;
    case 3: s_colorizer(p, t); break;
    case 4: s_mirror(p, t); break;
    case 5: s_vector(p, t); break;
    case 6: s_chladni(p, t); break;
    case 7: s_slit(p, t); break;
    case 8: s_orb(p, t); break;
    case 9: s_snow(p, t); break;
    case 10: s_mosaic(p, t); break;
    default: s_phosphor(p, t); break;
    }
    crt(t);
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
    limit();
    bar(u);
    static const float BRIGHT[5] = { 0.75f, 0.9f, 1.f, 1.2f, 1.4f };
    dr_brightness(BRIGHT[u->brightness < 0 ? 0 : u->brightness > 4 ? 4 : u->brightness]);
}
