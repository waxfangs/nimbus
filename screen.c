/* Tacklebox - what's on the screen.
 * A lake through the day: your sound runs down a fishing line from the rod
 * (IN) through six lures (the effects) to a fish (OUT). The settings card is
 * the open tackle box; choosing an effect opens the tackle tray; patches live
 * in the catch log. The sky drifts from dawn through day, golden hour and
 * dusk to a starry night and back, about twenty minutes a turn. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "screen.h"
#include "patch.h"

/* ---------- palette ---------- */

static const Col HUES[CAT_COUNT + 1] = {
    { 120, 176, 255 },   /* reverb: moonlight blue */
    { 92, 222, 204 },    /* delay: sea glass */
    { 196, 148, 255 },   /* modulation: violet */
    { 255, 196, 104 },   /* filter: amber */
    { 255, 140, 170 },   /* texture: rose */
    { 236, 226, 150 },   /* dynamics: pale gold */
    { 170, 246, 136 },   /* strange: phosphor green */
    { 150, 150, 170 },
};
static const char *TAB_NAMES[CAT_COUNT] = { "REVERB", "DELAY", "MOD", "FILTER", "TEXTURE", "DYNAMICS", "STRANGE" };

static const Col CREAM = { 240, 228, 196 }, INKC = { 46, 36, 26 }, BOX = { 34, 62, 52 }, BOX_D = { 22, 42, 34 },
                 BOX_L = { 60, 96, 80 }, LID = { 226, 118, 46 }, MOSS = { 170, 200, 180 }, RED = { 200, 70, 50 },
                 WHITE = { 244, 242, 236 }, PAPER = { 236, 226, 198 }, AMBER = { 255, 186, 92 }, RUST = { 150, 74, 34 };

Col screen_hue(int c) { return HUES[c >= 0 && c <= CAT_COUNT ? c : CAT_COUNT]; }

/* displayed meter levels (with falloff) */
static float show_in, show_out, show_slot[NSLOTS], hold_in, hold_out;
static float clip_in_t, clip_out_t;

static float hash(int x, int y)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xFFFF) / 65535.f;
}

/* ---------- the day cycle ---------- */

#define CYCLE_SECONDS 1200.0
#define HORIZON 150

typedef struct { Col sky_top, sky_low, water_top, water_low, light; float stars, mist, sun_y, moon; } Sky;
static const Sky KEYS[6] = {
    /* dawn */   { { 58, 62, 112 }, { 236, 164, 140 }, { 70, 84, 118 }, { 18, 28, 48 }, { 255, 214, 180 }, 0.15f, 1.0f, 0.82f, 0.0f },
    /* day */    { { 84, 146, 212 }, { 184, 218, 236 }, { 46, 116, 146 }, { 12, 48, 66 }, { 255, 250, 236 }, 0.0f, 0.15f, 0.2f, 0.0f },
    /* golden */ { { 78, 92, 156 }, { 250, 182, 104 }, { 96, 92, 108 }, { 28, 30, 48 }, { 255, 200, 120 }, 0.0f, 0.25f, 0.72f, 0.0f },
    /* dusk */   { { 38, 30, 80 }, { 206, 104, 112 }, { 56, 44, 84 }, { 14, 12, 30 }, { 230, 150, 160 }, 0.4f, 0.4f, 1.1f, 0.3f },
    /* night */  { { 8, 10, 28 }, { 26, 32, 62 }, { 10, 32, 44 }, { 4, 12, 20 }, { 200, 214, 255 }, 1.0f, 0.1f, 1.3f, 1.0f },
    /* dawn */   { { 58, 62, 112 }, { 236, 164, 140 }, { 70, 84, 118 }, { 18, 28, 48 }, { 255, 214, 180 }, 0.15f, 1.0f, 0.82f, 0.0f },
};
static const float KEY_AT[6] = { 0.0f, 0.15f, 0.48f, 0.62f, 0.74f, 1.0f };

static Sky sky_at(float ph)
{
    int k = 0;
    while (k < 4 && ph > KEY_AT[k + 1]) k++;
    float t = (ph - KEY_AT[k]) / (KEY_AT[k + 1] - KEY_AT[k]);
    if (k == 1) t = ph < 0.40f ? 0.f : (ph - 0.40f) / (KEY_AT[2] - 0.40f);   /* the day lingers */
    if (k == 4) t = ph < 0.95f ? 0.f : (ph - 0.95f) / 0.05f;                 /* and so does the night */
    t = t * t * (3 - 2 * t);
    const Sky *a = &KEYS[k], *b = &KEYS[k + 1];
    Sky s;
    s.sky_top = col_mix(a->sky_top, b->sky_top, t);
    s.sky_low = col_mix(a->sky_low, b->sky_low, t);
    s.water_top = col_mix(a->water_top, b->water_top, t);
    s.water_low = col_mix(a->water_low, b->water_low, t);
    s.light = col_mix(a->light, b->light, t);
    s.stars = a->stars + (b->stars - a->stars) * t;
    s.mist = a->mist + (b->mist - a->mist) * t;
    s.sun_y = a->sun_y + (b->sun_y - a->sun_y) * t;
    s.moon = a->moon + (b->moon - a->moon) * t;
    return s;
}

/* The still parts of the lake (sky, stars, sun or moon, far shore) change so
 * slowly that they're drawn into a buffer about once a second and copied each
 * frame; only the moving parts are drawn every frame. */
static uint32_t *lake;
static float lake_ph = -1.f;

static void draw_still_lake(float ph)
{
    Sky s = sky_at(ph);
    for (int y = 0; y < SCR_H; y++) {
        Col c = y < HORIZON ? col_mix(s.sky_top, s.sky_low, powf((float)y / HORIZON, 1.6f))
                            : col_mix(s.water_top, s.water_low, fminf(1.f, (float)(y - HORIZON) / 140.f));
        uint32_t px = 0xFF000000u | ((uint32_t)c.r << 16) | ((uint32_t)c.g << 8) | (uint32_t)c.b;
        uint32_t *row = dr_pixels() + y * SCR_W;
        for (int x = 0; x < SCR_W; x++) row[x] = px;
    }
    if (s.stars > 0.01f)
        for (int i = 0; i < 90; i++)
            dr_px((int)(hash(i, 1) * SCR_W), (int)(hash(i, 2) * (HORIZON - 30)), WHITE, s.stars * (0.25f + 0.55f * hash(i, 4)));
    if (s.sun_y < 1.05f) {   /* the sun crosses from left (dawn) to right (dusk) */
        float sx = 128 + ph / 0.62f * 300, sy = 20 + s.sun_y * 120;
        Col sc = col_mix(col(255, 246, 220), col(255, 160, 90), fminf(1.f, s.sun_y));
        dr_glow(sx, sy, 46, sc, 0.25f);
        dr_disc(sx, sy, 12, sc, 1.f);
        for (int k = 0; k < 12; k++) {
            float w = 26.f - (float)k * 2.f;
            dr_blend((int)(sx - w / 2) + (k % 2 ? 3 : -3), HORIZON + 4 + k * 3, (int)w, 1, sc, 0.35f - (float)k * 0.025f);
        }
    }
    if (s.moon > 0.01f) {
        float mx = 440, my = 46;
        dr_glow(mx, my, 30, col(220, 230, 255), 0.18f * s.moon);
        dr_disc(mx, my, 11, col(232, 236, 250), s.moon);
        dr_disc(mx - 4, my - 3, 3, col(205, 210, 230), 0.6f * s.moon);
        for (int k = 0; k < 9; k++) {
            float w = 16.f - (float)k * 1.4f;
            dr_blend((int)(mx - w / 2) + (k % 2 ? 2 : -2), HORIZON + 6 + k * 3, (int)w, 1, col(230, 236, 255), (0.35f - (float)k * 0.03f) * s.moon);
        }
    }
    Col shore = col_mix(s.sky_low, s.water_low, 0.65f);   /* a low treeline on the far shore */
    for (int x = 0; x < SCR_W; x++) {
        float h = 6.f + 5.f * hash(x / 7, 9) + 3.f * sinf((float)x * 0.05f);
        dr_blend(x, HORIZON - (int)h, 1, (int)h, shore, 1.f);
    }
    dr_hline(0, SCR_W - 1, HORIZON, col_mix(s.light, s.water_top, 0.5f), 0.5f);
}

static void draw_lake(uint32_t *fb, float ph, double t)
{
    if (lake && fabsf(ph - lake_ph) > 0.0008f) {   /* about once a second */
        dr_target(lake);
        draw_still_lake(ph);
        lake_ph = ph;
    }
    dr_target(fb);
    if (lake) memcpy(fb, lake, sizeof(uint32_t) * SCR_W * SCR_H);
    else draw_still_lake(ph);

    Sky s = sky_at(ph);
    float tt = (float)t;
    float cl = 1.f - s.stars;   /* clouds by day */
    if (cl > 0.05f)
        for (int c = 0; c < 4; c++) {
            float cx = fmodf(60.f + (float)c * 150.f + tt * (2.f + (float)c), SCR_W + 120.f) - 60.f, cy = 40.f + (float)(c % 2) * 30.f;
            for (int k = 0; k < 5; k++) dr_ellipse(cx + (float)k * 12.f - 24.f, cy - (float)(k % 2) * 5.f, 16, 7, col_mix(s.light, WHITE, 0.5f), 0.22f * cl);
        }
    for (int k = 0; k < 16; k++) {   /* ripples on the open water */
        int y = HORIZON + 4 + k * 3 + k * k / 3;
        float off = fmodf(tt * (6.f + (float)k) + (float)k * 37.f, 70.f);
        for (float x = off - 70.f; x < SCR_W; x += 70.f) dr_blend((int)x, y, 18 + k, 1, s.light, 0.06f + 0.02f * (k < 4));
    }
    if (s.mist > 0.05f)   /* dawn mist */
        for (int b = 0; b < 4; b++) {
            float y = HORIZON - 8.f + (float)b * 9.f, off = fmodf(tt * (3.f + (float)b), 200.f);
            for (float x = off - 200.f; x < SCR_W; x += 200.f) dr_ellipse(x + 100.f, y, 120, 5, WHITE, 0.10f * s.mist);
        }
}

static void draw_reeds_and_fireflies(float ph, double t)
{
    Sky s = sky_at(ph);
    float tt = (float)t;
    Col c = col_mix(s.water_low, col(0, 0, 0), 0.35f);
    for (int i = 0; i < 9; i++) {
        float x = i < 5 ? 2.f + (float)i * 5.f : 494.f + (float)(i - 5) * 5.f, sway = sinf(tt * 0.8f + (float)i) * 1.5f;
        float top = 118.f + (float)(i * 37 % 20);
        dr_line(x, 184, x + sway, top, c, 1.f, 1.6f);
        if (i % 2 == 0) dr_ellipse(x + sway, top + 6, 2.2f, 6, col_mix(c, col(90, 60, 40), 0.5f), 1.f);
    }
    if (s.stars > 0.5f) {   /* fireflies at night */
        float a = (s.stars - 0.5f) * 2.f;
        for (int i = 0; i < 9; i++) {
            float x = 20.f + hash(i, 7) * 470.f + sinf(tt * 0.7f + (float)i) * 14.f, y = 96.f + hash(i, 8) * 40.f + cosf(tt * 0.9f + (float)i * 2.f) * 8.f;
            float blink = fmaxf(0.f, sinf(tt * 1.3f + (float)i * 1.7f));
            dr_glow(x, y, 7, col(220, 255, 140), 0.5f * blink * a);
            dr_disc(x, y, 1.0f, col(240, 255, 180), blink * a);
        }
    }
}

/* ---------- lures: one style per kind of effect ---------- */

static void hook(float x, float y, float a)
{
    for (int k = 0; k < 120; k++) { float th = (float)k * 0.0314f; dr_px((int)(x + 3 - 3 * cosf(th)), (int)(y + 3 * sinf(th)), col(200, 200, 210), a); }
}
static Col shade(Col c, int on, float k) { return col_scale(c, on ? k : k * 0.42f); }

static void lure_bobber(float cx, float cy, Col h, int on)
{
    dr_line(cx, cy - 13, cx, cy - 24, col(220, 220, 210), on ? 0.9f : 0.5f, 2);
    dr_disc(cx, cy - 25, 2, h, on ? 1.f : 0.5f);
    for (int y = (int)(cy - 12); y <= (int)(cy + 12); y++)
        for (int x = (int)(cx - 12); x <= (int)(cx + 12); x++) {
            float dx = (float)x + .5f - cx, dy = (float)y + .5f - cy, d = sqrtf(dx * dx + dy * dy);
            if (d > 12) continue;
            Col c = dy < -1 ? h : dy < 1.5f ? col(30, 30, 40) : col(236, 230, 214);
            dr_px(x, y, shade(c, on, 1.f - 0.35f * (dx + dy) / 24.f), fminf(1.f, 12 - d + 0.5f));
        }
    dr_disc(cx - 4, cy - 6, 2.2f, WHITE, on ? 0.7f : 0.3f);
}
static void lure_spoon(float cx, float cy, Col h, int on, float t)
{
    float sw = on ? sinf(t * 3 + cx) * 2 : 0;
    dr_line(cx, cy - 24, cx + sw * 0.3f, cy - 13, col(220, 220, 210), 0.7f, 1);
    for (int y = -12; y <= 12; y++)
        for (int x = -8; x <= 8; x++) {
            float k = (float)(y + 12) / 24.f, half = 8.f * sinf(3.14159f * fminf(1.f, k * 1.15f));
            if (fabsf((float)x) > half) continue;
            Col c = abs(x) < 2 ? col(230, 232, 240) : h;
            dr_px((int)(cx + (float)x + sw * k), (int)(cy + (float)y), shade(c, on, 1.f - 0.3f * (float)(x + 8) / 16.f), 1.f);
        }
    hook(cx - 3 + sw, cy + 13, on ? 0.9f : 0.4f);
}
static void lure_fly(float cx, float cy, Col h, int on, float t)
{
    dr_line(cx, cy - 24, cx, cy - 10, col(220, 220, 210), 0.7f, 1);
    for (int k = 0; k < 14; k++) {
        float a = -2.6f + (float)k * 0.4f + (on ? sinf(t * 2 + (float)k) * 0.08f : 0);
        dr_line(cx, cy - 4, cx + cosf(a) * 13, cy - 4 + sinf(a) * 10, shade(h, on, 1.f), 0.8f, 1.4f);
    }
    dr_ellipse(cx, cy, 4, 8, col(50, 40, 40), 1.f);
    for (int k = 0; k < 3; k++) dr_hline((int)cx - 3, (int)cx + 3, (int)cy - 4 + k * 3, shade(h, on, 0.9f), 1.f);
    hook(cx - 3, cy + 7, on ? 0.9f : 0.4f);
}
static void lure_plug(float cx, float cy, Col h, int on, float t)
{
    float wig = on ? sinf(t * 4 + cx) * 1.5f : 0;
    dr_line(cx - 24, cy - 14, cx - 15, cy - 2, col(220, 220, 210), 0.7f, 1);
    dr_ellipse(cx, cy + wig * 0.3f, 15, 6, shade(h, on, 1.f), 1.f);
    dr_ellipse(cx, cy - 2 + wig * 0.3f, 13, 3, shade(h, on, 0.6f), 1.f);
    dr_tri(cx + 13, cy, cx + 22, cy - 5 + wig, cx + 22, cy + 5 + wig, shade(h, on, 0.8f), 1.f);
    dr_tri(cx - 14, cy + 2, cx - 20, cy + 6, cx - 13, cy + 5, col(220, 220, 230), on ? 0.9f : 0.4f);
    dr_disc(cx - 9, cy - 1, 1.8f, WHITE, 1.f);
    dr_disc(cx - 9, cy - 1, 0.8f, col(0, 0, 0), 1.f);
    hook(cx - 4, cy + 6, on ? 0.8f : 0.4f);
    hook(cx + 6, cy + 6, on ? 0.8f : 0.4f);
}
static void lure_worm(float cx, float cy, Col h, int on, float t)
{
    dr_line(cx, cy - 24, cx, cy - 12, col(220, 220, 210), 0.7f, 1);
    for (int k = 0; k < 16; k++) {
        float u = (float)k / 15.f, x = cx - 2 + sinf(u * 6.f + (on ? t * 3 : 0)) * 6 * u, y = cy - 10 + u * 26;
        dr_disc(x, y, 3.2f - u * 1.2f, shade(h, on, 1.f - 0.25f * (k % 3 == 0)), 1.f);
    }
    dr_disc(cx - 2, cy - 10, 3.4f, shade(h, on, 1.1f), 1.f);
    hook(cx - 1, cy - 8, on ? 0.9f : 0.4f);
}
static void lure_popper(float cx, float cy, Col h, int on)
{
    dr_line(cx - 22, cy - 16, cx - 12, cy - 2, col(220, 220, 210), 0.7f, 1);
    for (int y = -7; y <= 7; y++)
        for (int x = -12; x <= 12; x++) {
            float half = 7.f - (float)(x + 12) * 0.2f;
            if (fabsf((float)y) > half) continue;
            dr_px((int)cx + x, (int)cy + y, shade(y < -2 ? col_scale(h, 0.7f) : h, on, 1.f), 1.f);
        }
    dr_ellipse(cx - 12, cy, 2.5f, 6, col(30, 30, 36), 1.f);
    for (int k = 0; k < 5; k++) dr_line(cx + 12, cy, cx + 21, cy - 5 + (float)k * 2.5f, shade(col(240, 240, 240), on, 1.f), 0.8f, 1);
    dr_disc(cx - 7, cy - 2, 1.6f, WHITE, 1.f);
    dr_disc(cx - 7, cy - 2, 0.7f, col(0, 0, 0), 1.f);
    hook(cx - 2, cy + 6, on ? 0.8f : 0.4f);
}
static void lure_angler(float cx, float cy, Col h, int on, float t)
{
    float p = 0.7f + 0.3f * sinf(t * 2.2f + cx);
    dr_line(cx, cy - 24, cx, cy - 14, col(220, 220, 210), 0.7f, 1);
    for (int k = 0; k < 20; k++) { float u = (float)k / 19.f; dr_disc(cx - 8 + u * 8 + sinf(u * 3) * 4, cy - 14 + u * 10, 1.2f, col(80, 70, 90), 1.f); }
    if (on) dr_glow(cx, cy + 2, 20 * p, h, 0.55f);
    dr_disc(cx, cy + 2, 5.5f, shade(col_mix(h, WHITE, 0.5f), on, 1.f), 1.f);
    dr_disc(cx - 1.5f, cy + 0.5f, 1.8f, WHITE, on ? 0.9f : 0.3f);
    for (int k = 0; k < 3; k++) dr_line(cx - 3 + (float)k * 3, cy + 7, cx - 4 + (float)k * 4 + sinf(t * 2 + (float)k) * 2, cy + 15, shade(h, on, 0.8f), 0.7f, 1);
}
static void draw_lure(int cat, float cx, float cy, int on, double t)
{
    Col h = screen_hue(cat);
    float tt = (float)t;
    switch (cat) {
    case CAT_REVERB:   lure_bobber(cx, cy, h, on); break;
    case CAT_DELAY:    lure_spoon(cx, cy, h, on, tt); break;
    case CAT_MOD:      lure_fly(cx, cy, h, on, tt); break;
    case CAT_FILTER:   lure_plug(cx, cy, h, on, tt); break;
    case CAT_TEXTURE:  lure_worm(cx, cy, h, on, tt); break;
    case CAT_DYNAMICS: lure_popper(cx, cy, h, on); break;
    default:           lure_angler(cx, cy, h, on, tt); break;
    }
}

/* ---------- the line: rod, lures, fish ---------- */

#define LINE_Y 138
static float slot_x(int i) { return 96.f + (float)i * 64.f; }

static void tag(float cx, int y, const char *name, int sel, int dim)
{
    int tw = dr_text_w(name, 1);
    tw += tw > 54 ? 3 : 8;   /* the longest names still fit between hooks */
    dr_round((int)cx - tw / 2 + 1, y + 1, tw, 11, 3, col(0, 0, 0), 0.3f);
    dr_round((int)cx - tw / 2, y, tw, 11, 3, sel ? CREAM : col_scale(CREAM, dim ? 0.6f : 0.88f), 1.f);
    dr_text_c((int)cx, y + 2, name, 1, INKC, 1.f);
}

static void line_and_lures(const UiState *u, float ph)
{
    Sky s = sky_at(ph);
    float t = (float)u->t;
    Col line_c = col_mix(s.light, WHITE, 0.4f);
    int focus = u->mode == M_CHAIN || u->mode == M_MENU || u->mode == M_MOVE;
    float mute = u->muted ? 0.25f : 1.f;

    /* the rod, from the bank at the bottom left */
    dr_line(-6, 176, 34, 72, col(96, 60, 34), 1.f, 4.5f);
    dr_line(34, 72, 48, 44, col(140, 96, 58), 1.f, 2.5f);
    for (int k = 0; k < 3; k++) dr_disc(14.f + (float)k * 8.f, 124.f - (float)k * 20.f, 1.5f, col(200, 200, 210), 0.8f);
    dr_disc(18, 140, 6, col(60, 62, 70), 1.f);
    dr_disc(18, 140, 2.5f, col(210, 210, 220), 1.f);
    dr_text(30, 162, "IN", 1, CREAM, 0.95f);

    /* the line: rod tip down to the water, then along the lures to the fish */
    for (int k = 0; k < 40; k++) {
        float a = (float)k / 40.f, b = (float)(k + 1) / 40.f;
        dr_line(48 + (slot_x(0) - 48) * a, 44 + (LINE_Y - 44) * a * a, 48 + (slot_x(0) - 48) * b, 44 + (LINE_Y - 44) * b * b, line_c, 0.55f, 1);
    }
    float lvl = fminf(1.f, sqrtf(show_in) * 1.4f) * mute;
    for (int i = 0; i < NSLOTS; i++) {
        float x0 = slot_x(i), x1 = i < NSLOTS - 1 ? slot_x(i + 1) : 470.f;
        float y1 = i < NSLOTS - 1 ? (float)LINE_Y : 172.f;
        for (int k = 0; k < 16; k++) {
            float a = (float)k / 16.f, b = (float)(k + 1) / 16.f;
            dr_line(x0 + (x1 - x0) * a, LINE_Y + (y1 - LINE_Y) * a + 3 * sinf(3.14f * a),
                    x0 + (x1 - x0) * b, LINE_Y + (y1 - LINE_Y) * b + 3 * sinf(3.14f * b), line_c, 0.45f, 1);
        }
        const FxDef *d = engine_fx(i);
        if (d && (engine_on(i) || engine_ringing(i))) lvl = fmaxf(lvl * 0.85f, fminf(1.f, sqrtf(show_slot[i]) * 1.4f) * mute);
        if (lvl > 0.02f)   /* the sound travelling along the line */
            for (float m = fmodf(t * 22, 12); m < x1 - x0; m += 12) {
                float a = m / (x1 - x0);
                dr_disc(x0 + m, LINE_Y + (y1 - LINE_Y) * a + 3 * sinf(3.14f * a), 1.1f, WHITE, 0.75f * lvl);
            }
    }

    for (int i = 0; i < NSLOTS; i++) {
        const FxDef *d = engine_fx(i);
        int sel = i == u->sel_slot, lifted = sel && u->mode == M_MOVE;
        float cx = slot_x(i), cy = LINE_Y + sinf(t * 2.f + (float)i) * 1.2f;
        if (lifted) cy -= 26;
        if (!d) {   /* a bare hook */
            dr_ellipse_line(cx, HORIZON + 1, 12, 3, s.light, 0.15f);
            dr_line(cx, cy - 16, cx, cy + 2, col(190, 190, 200), 0.7f, 1.2f);
            hook(cx - 2, cy + 2, 0.8f);
            tag(cx, 162, "EMPTY", sel && focus, 1);
            if (sel) dr_text_c((int)cx, 176, G_UP, 1, CREAM, focus ? 0.9f : 0.4f);
            continue;
        }
        Col h = screen_hue(d->category);
        int on = engine_on(i), ringing = engine_ringing(i);
        float act = fminf(1.f, sqrtf(show_slot[i]) * 1.6f);
        if (!lifted)   /* ripples where the lure meets the water */
            for (int k = 0; k < 3; k++) {
                float r = 14.f + (float)k * 8.f + fmodf(t * 8, 8);
                float a = on ? 0.18f + 0.4f * act : ringing ? 0.08f + 0.3f * act : 0.06f;
                dr_ellipse_line(cx, HORIZON + 1, r, r * 0.22f, col_mix(s.light, h, 0.4f), a * (1 - (float)k * 0.3f));
            }
        if (sel && focus) dr_glow(cx, cy, 30, h, 0.28f);
        if (on) dr_glow(cx, cy, 16 + 10 * act, h, 0.15f + 0.35f * act);
        if (engine_action_active(i)) { float p = 0.5f + 0.5f * sinf(t * 2.5f); dr_ring(cx, cy, 19 + 3 * p, h, 0.4f + 0.4f * p); }
        draw_lure(d->category, cx, cy, on, u->t);
        if (lifted) {   /* swinging along the line */
            dr_line(cx, cy - 24, cx, LINE_Y - 4, line_c, 0.5f, 1);
            float p = 0.6f + 0.4f * sinf(t * 5);
            if (i > 0) dr_text((int)cx - 30, (int)cy - 4, G_LEFT, 2, CREAM, p);
            if (i < NSLOTS - 1) dr_text((int)cx + 20, (int)cy - 4, G_RIGHT, 2, CREAM, p);
            tag(cx, 162, "MOVING", 1, 0);
        } else {
            tag(cx, 162, d->name, sel && focus, !on);
            if (sel) dr_text_c((int)cx, 176, G_UP, 1, CREAM, focus ? 0.9f : 0.4f);
        }
    }

    /* the fish at the end: OUT, glowing with what comes out */
    float out = fminf(1.f, sqrtf(show_out) * 1.4f);
    float fx = 474, fy = 172, wig = sinf(t * 3) * 2;
    dr_glow(fx, fy, 24 + 14 * out, col(140, 220, 255), 0.12f + 0.3f * out);
    dr_ellipse(fx, fy, 17, 7, col(70, 150, 190), 0.95f);
    dr_ellipse(fx, fy - 2, 14, 3, col(50, 110, 150), 0.9f);
    dr_tri(fx + 14, fy, fx + 26, fy - 8 + wig, fx + 26, fy + 8 + wig, col(70, 150, 190), 0.95f);
    dr_disc(fx - 10, fy - 2, 1.6f, WHITE, 0.9f);
    dr_text(452, 150, "OUT", 1, CREAM, 0.95f);
}

/* ---------- header ---------- */

static void meter(int x, int y, int w, float lvl, float hold, float clip_t)
{
    dr_blend(x, y, w, 3, col(10, 20, 16), 0.8f);
    float db = lvl > 1e-5f ? 20.f * log10f(lvl) : -100.f;
    float f = fminf(1.f, fmaxf(0.f, (db + 48.f) / 48.f));
    Col c = clip_t > 0 ? RED : db > -6.f ? AMBER : col(140, 220, 190);
    dr_blend(x, y, (int)((float)w * f), 3, c, 0.95f);
    float hd = hold > 1e-5f ? 20.f * log10f(hold) : -100.f;
    float hf = (hd + 48.f) / 48.f;
    if (hf > 0 && hf <= 1) dr_vline(x + (int)((float)w * hf) - 1, y, y + 2, WHITE, 0.6f);
}

static void header(const UiState *u)
{
    for (int y = 0; y < 40; y++) dr_blend(0, y, SCR_W, 1, col(8, 10, 20), 0.7f * (1.f - (float)y / 40.f));   /* keeps text readable over a bright sky */
    dr_text(14, 10, "T A C K L E B O X", 1, LID, 1.f);
    char buf[80];
    if (u->scratch) snprintf(buf, sizeof(buf), "NEW");
    else snprintf(buf, sizeof(buf), "%02d", u->patch + 1);
    dr_text(124, 10, buf, 1, u->scratch ? AMBER : MOSS, 1.f);
    int w = dr_text(124 + dr_text_w(buf, 1) + 8, 10, u->patch_name ? u->patch_name : "", 1, WHITE, 1.f);
    if (u->edited) dr_text(124 + dr_text_w(buf, 1) + 12 + w, 10, "*", 1, AMBER, 1.f);

    dr_text(330, 10, "IN", 1, MOSS, 1.f);
    meter(346, 9, 60, show_in, hold_in, clip_in_t);
    dr_text(414, 10, "OUT", 1, MOSS, 1.f);
    meter(436, 9, 62, show_out, hold_out, clip_out_t);

    if (u->battery >= 0) {
        snprintf(buf, sizeof(buf), "%s%d%%", u->charging ? "+" : "", u->battery);
        Col bc = u->battery <= 15 && !u->charging ? AMBER : MOSS;
        int bw = dr_text_w(buf, 1);
        dr_text_r(SCR_W - 14, 26, buf, 1, bc, 1.f);
        int bx = SCR_W - 14 - bw - 22, by = 25;
        dr_round_line(bx, by, 16, 9, 2, bc, 0.9f);
        dr_blend(bx + 16, by + 3, 2, 3, bc, 0.9f);
        dr_blend(bx + 2, by + 2, (int)(12.f * (float)u->battery / 100.f + 0.5f), 5, bc, 0.9f);
    }
    if (!u->a.out_ok) dr_text(14, 26, "NO SOUND OUTPUT FOUND - CHECK THE ADAPTER", 1, RED, 0.7f + 0.3f * sinf((float)u->t * 3));
    else if (!u->a.in_ok) dr_text(14, 26, "NO INPUT YET - PLUG IN THE ADAPTER", 1, AMBER, 0.65f + 0.3f * sinf((float)u->t * 3));
    else {
        char used[12] = "";
        if (u->input_mode == INPUT_AUTO)
            snprintf(used, sizeof(used), u->m.input_used == INPUT_LEFT ? " L" : u->m.input_used == INPUT_RIGHT ? " R" : " ST");
        snprintf(buf, sizeof(buf), "TRIM %+d  LEVEL %+d  IN %s%s  OUT %s  CPU %d%%  %d MS",
                 (int)lrintf(u->trim_db), (int)lrintf(u->level_db), INPUT_MODE_NAMES[u->input_mode], used,
                 u->line_out ? "LINE" : u->a.out_label, (int)lrintf(u->a.load * 100.f), (int)lrintf(u->a.latency_ms));
        int w2 = dr_text(14, 26, buf, 1, MOSS, 0.85f);
        if (u->line_out) {   /* for setting levels on the iPad or recorder: the recent output peak */
            float pk = hold_out > 1e-4f ? 20.f * log10f(hold_out) : -99.f;
            if (pk > -60.f) snprintf(buf, sizeof(buf), "PEAK %d", (int)lrintf(pk));
            else snprintf(buf, sizeof(buf), "PEAK --");
            dr_text(14 + w2 + 12, 26, buf, 1, pk > -3.f ? AMBER : CREAM, 0.95f);
        }
    }
}

/* ---------- the open tackle box: settings ---------- */

static void param_row(int x, int y, int w, const ParamDef *p, float knob, int sel, Col hue)
{
    if (sel) dr_round(x + 6, y - 3, w - 12, 15, 5, BOX_D, 1.f);
    dr_text(x + 18, y + 1, p->name, 1, sel ? CREAM : MOSS, 1.f);
    int x0 = 120, x1 = 380;
    if (fx_param_is_discrete(p)) {   /* separate compartments */
        int n = p->nlabels, cur = (int)fx_param_value(p, knob), cw = (x1 - x0) / (n > 0 ? n : 1);
        for (int i = 0; i < n; i++) dr_round(x0 + i * cw + 1, y, cw - 2, 8, 2, i == cur ? hue : col_mix(BOX_D, BOX_L, 0.5f), 1.f);
    } else {
        int xk = x0 + (int)((float)(x1 - x0) * knob);
        for (int xx = x0; xx < x1; xx += 3) dr_px(xx, y + 4, MOSS, 0.35f);   /* line left on the spool */
        dr_line((float)x0, (float)y + 4, (float)xk, (float)y + 4, CREAM, 0.95f, 1.2f);
        dr_disc((float)xk, (float)y + 4.5f, sel ? 5.f : 4.f, col(150, 152, 162), 1.f);   /* split-shot sinker */
        dr_disc((float)xk - 1.5f, (float)y + 3, 1.4f, WHITE, 0.7f);
    }
    char v[24];
    fx_param_format(p, knob, v, sizeof(v));
    dr_text_r(482, y + 1, v, 1, sel ? CREAM : MOSS, 1.f);
    if (sel) { dr_text(488, y + 1, G_RIGHT, 1, CREAM, 0.9f); dr_text(472 - dr_text_w(v, 1) - 6, y + 1, G_LEFT, 1, CREAM, 0.9f); }
}

static void card(const UiState *u)
{
    int x = 10, y = 194, w = SCR_W - 20, h = 158;
    int active = u->mode == M_SETTINGS;
    const FxDef *d = engine_fx(u->sel_slot);
    dr_blend(x + w, y + 4, 3, h - 2, col(0, 0, 0), 0.35f);   /* shadow, only where it shows */
    dr_round(x, y - 6, w, 14, 6, LID, 1.f);   /* orange lid lip */
    dr_hline(x + 8, x + w - 9, y - 4, col(255, 170, 110), 0.6f);
    dr_round(x, y, w, h, 10, BOX, 1.f);
    dr_round_line(x, y, w, h, 10, active ? CREAM : BOX_L, active ? 0.9f : 0.7f);
    dr_round(SCR_W / 2 - 24, y - 11, 48, 9, 3, col(196, 98, 36), 1.f);   /* latch */
    dr_blend(SCR_W / 2 - 14, y - 8, 28, 2, col(255, 190, 130), 0.6f);
    char buf[48];
    if (!d) {
        snprintf(buf, sizeof(buf), "HOOK %d IS EMPTY", u->sel_slot + 1);
        dr_round(x + 12, y + 10, dr_text_w(buf, 2) + 24, 28, 5, CREAM, 1.f);
        dr_text(x + 24, y + 17, buf, 2, INKC, 1.f);
        dr_text(x + 18, y + 54, "PRESS A TO CHOOSE A LURE FROM THE TACKLE BOX", 1, MOSS, 1.f);
        return;
    }
    Col hue = screen_hue(d->category);
    int on = engine_on(u->sel_slot);
    /* sticker label */
    int lw = dr_text_w(d->name, 2) + 30;
    if (lw < 140) lw = 140;
    dr_round(x + 12, y + 10, lw, 32, 5, CREAM, 1.f);
    dr_blend(x + 12, y + 10, 6, 32, hue, 1.f);
    dr_text(x + 24, y + 14, d->name, 2, INKC, 1.f);
    dr_text(x + 24, y + 31, CAT_NAMES[d->category], 1, RUST, 1.f);
    dr_text(x + 22 + lw, y + 13, d->about, 1, CREAM, 0.95f);
    /* on / off and the X action */
    const char *st = on ? "ON THE LINE" : engine_ringing(u->sel_slot) ? "RINGING OUT" : "OFF";
    int sw = dr_text_w(st, 1) + 14;
    dr_round(x + w - 12 - sw, y + 28, sw, 13, 6, on ? hue : BOX_D, 1.f);
    dr_text_c(x + w - 12 - sw / 2, y + 31, st, 1, on ? INKC : MOSS, 1.f);
    const char *act = d->action ? d->action : d->tap_param >= 0 ? "TAP" : NULL;
    if (act) {
        int lit = engine_action_active(u->sel_slot);
        snprintf(buf, sizeof(buf), "X %s", act);
        int bw = dr_text_w(buf, 1) + 14;
        dr_round(x + w - 20 - sw - bw, y + 28, bw, 13, 6, lit ? hue : BOX_D, 1.f);
        dr_text_c(x + w - 20 - sw - bw / 2, y + 31, buf, 1, lit ? INKC : CREAM, 1.f);
    }
    if (!active) dr_text(x + 22 + lw, y + 30, G_DOWN " TO ADJUST", 1, MOSS, 0.8f);
    dr_hline(x + 8, x + w - 9, y + 48, BOX_D, 1.f);
    for (int p = 0; p < d->nparams; p++)
        param_row(x, y + 56 + p * 16, w, &d->p[p], engine_knob(u->sel_slot, p), active && p == u->sel_param, hue);
}

/* ---------- footer ---------- */

static void footer(const UiState *u)
{
    dr_blend(0, 358, SCR_W, 26, col(4, 10, 10), 0.5f);
    if (u->muted) {
        const char *m = "MUTED - START TO UNMUTE";
        int w = dr_text_w(m, 1) + 20;
        dr_round(SCR_W / 2 - w / 2, 361, w, 15, 7, AMBER, 0.85f + 0.1f * sinf((float)u->t * 3));
        dr_text_c(SCR_W / 2, 365, m, 1, INKC, 1.f);
        return;
    }
    if (u->toast && u->toast[0] && u->toast_a > 0) { dr_text_c(SCR_W / 2, 366, u->toast, 1, WHITE, u->toast_a); return; }
    const FxDef *d = engine_fx(u->sel_slot);
    char buf[96];
    switch (u->mode) {
    case M_CHAIN:
        if (!d) snprintf(buf, sizeof(buf), G_LEFT G_RIGHT " LURE   A CHOOSE A LURE   HOLD SELECT: GUIDE");
        else {
            const char *act = d->action ? d->action : d->tap_param >= 0 ? "TAP" : NULL;
            char xs[24] = "";
            if (act) snprintf(xs, sizeof(xs), "   X %s", act);
            snprintf(buf, sizeof(buf), G_LEFT G_RIGHT " LURE   A MENU   B ON/OFF   " G_DOWN " ADJUST%s", xs);
        }
        break;
    case M_MENU:     snprintf(buf, sizeof(buf), G_UP G_DOWN " CHOOSE   A OK   B BACK"); break;
    case M_SETTINGS: snprintf(buf, sizeof(buf), G_UP G_DOWN " SETTING   " G_LEFT G_RIGHT " TURN   Y RESET   A ON/OFF   B BACK"); break;
    case M_MOVE:     snprintf(buf, sizeof(buf), G_LEFT G_RIGHT " CARRY IT   A DROP HERE   B PUT IT BACK"); break;
    default:         buf[0] = 0;
    }
    dr_text_c(SCR_W / 2, 366, buf, 1, CREAM, 0.9f);
}

/* ---------- overlays ---------- */

static void dim_all(float a) { dr_blend(0, 0, SCR_W, SCR_H, col(0, 0, 8), a); }

/* the lure menu: a luggage tag tied to the lure */
static void slot_menu(const UiState *u)
{
    if (!engine_fx(u->sel_slot)) return;
    float cx = slot_x(u->sel_slot);
    int w = 132, h = 106, x = (int)cx - w / 2, y = 182;
    if (x < 8) x = 8;
    if (x + w > SCR_W - 8) x = SCR_W - 8 - w;
    dr_line(cx, 152, (float)(x + w / 2), (float)y + 6, col(200, 180, 140), 0.9f, 1.2f);   /* string */
    dr_round(x + 3, y + 4, w, h, 6, col(0, 0, 0), 0.4f);
    dr_round(x, y, w, h, 6, CREAM, 1.f);
    dr_ring((float)(x + w / 2), (float)y + 8, 3, col(150, 120, 80), 1.f);   /* eyelet */
    const char *items[MENU_COUNT] = { "SETTINGS", "CHANGE LURE", "MOVE",
                                      engine_on(u->sel_slot) ? "TAKE OFF" : "PUT ON",
                                      u->remove_confirm ? "A AGAIN: REMOVE" : "REMOVE" };
    for (int i = 0; i < MENU_COUNT; i++) {
        int ry = y + 18 + i * 17, s = i == u->menu_sel, danger = i == MENU_REMOVE;
        if (s) dr_round(x + 5, ry - 3, w - 10, 15, 4, danger ? col(240, 200, 190) : col(214, 200, 166), 1.f);
        dr_text(x + 16, ry + 1, items[i], 1, danger ? RED : INKC, 1.f);
        if (s) dr_text(x + 7, ry + 1, G_RIGHT, 1, danger ? RED : INKC, 1.f);
    }
}

/* the tackle tray: choosing an effect */
static void tray(const UiState *u)
{
    dim_all(0.5f);
    int x = 20, y = 40, w = SCR_W - 40, h = 304;
    dr_round(x + 3, y + 4, w, h, 12, col(0, 0, 0), 0.4f);
    dr_round(x, y - 8, w, 16, 6, LID, 1.f);
    dr_round(x, y, w, h, 12, BOX, 1.f);
    char buf[64];
    snprintf(buf, sizeof(buf), "TACKLE BOX  -  CHOOSE A LURE FOR HOOK %d", u->sel_slot + 1);
    dr_text_c(SCR_W / 2, y + 9, buf, 1, CREAM, 1.f);
    int tw = (w - 20) / CAT_COUNT;
    for (int c = 0; c < CAT_COUNT; c++) {
        int s = c == u->pick_cat;
        dr_round(x + 10 + c * tw + 1, y + 22, tw - 2, 15, 4, s ? CREAM : BOX_D, 1.f);
        dr_text_c(x + 10 + c * tw + tw / 2, y + 26, TAB_NAMES[c], 1, s ? INKC : screen_hue(c), 1.f);
    }
    const FxDef *list[32];
    int n = fx_in_category(u->pick_cat, list, 32);
    /* one compartment per lure, in a column, so Up / Down go straight down the list */
    int rows = 5, rh = 44, first = u->pick_item - (rows - 1);
    if (first < 0) first = 0;
    if (first > 0) dr_text_c(SCR_W / 2, y + 39, G_UP, 1, CREAM, 0.8f);
    if (first + rows < n) dr_text_c(SCR_W / 2, y + 44 + rows * rh, G_DOWN, 1, CREAM, 0.8f);
    for (int i = first; i < n && i < first + rows; i++) {
        int cx = x + 10, cy = y + 46 + (i - first) * rh, cw = w - 20, s = i == u->pick_item;
        dr_round(cx, cy, cw, rh - 4, 6, BOX_D, 1.f);
        dr_round_line(cx, cy, cw, rh - 4, 6, s ? CREAM : BOX_L, s ? 1.f : 0.8f);
        if (s) dr_glow((float)cx + 26, (float)cy + 20, 22, screen_hue(u->pick_cat), 0.35f);
        draw_lure(u->pick_cat, (float)cx + 26, (float)cy + 22, 1, u->t);
        dr_text(cx + 54, cy + 9, list[i]->name, 1, s ? CREAM : col(200, 220, 205), 1.f);
        if (engine_fx(u->sel_slot) == list[i]) dr_text_r(cx + cw - 10, cy + 9, "ON THE LINE", 1, screen_hue(u->pick_cat), 0.9f);
        dr_text(cx + 54, cy + 23, list[i]->about, 1, s ? col(170, 200, 180) : col(130, 160, 140), 1.f);
    }
    if (n == 0) dr_text_c(SCR_W / 2, y + 120, "NOTHING IN THIS TRAY YET", 1, MOSS, 1.f);
    dr_text_c(SCR_W / 2, y + h - 16, G_LEFT G_RIGHT " TRAY   " G_UP G_DOWN " LURE   A TIE IT ON   B CLOSE", 1, CREAM, 0.85f);
}

/* the catch log: patches */
static void catch_log(const UiState *u)
{
    dim_all(0.55f);
    int x = 24, y = 34, w = SCR_W - 48, h = 314, mid = x + w / 2;
    dr_round(x - 4, y - 4, w + 8, h + 8, 6, col(70, 46, 30), 1.f);   /* leather cover */
    dr_round(x, y, w, h, 3, PAPER, 1.f);
    dr_blend(mid - 6, y, 12, h, col(0, 0, 0), 0.10f);                /* the spine */
    dr_vline(mid, y, y + h - 1, col(150, 130, 100), 0.8f);
    dr_text_c(x + w / 4, y + 10, "CATCH LOG", 2, INKC, 1.f);
    int rows = 13, first = u->patch_sel - rows / 2;
    if (first < 0) first = 0;
    if (first > NPATCHES - rows) first = NPATCHES - rows;
    for (int r = 0; r < rows; r++) dr_hline(x + 10, mid - 12, y + 44 + r * 19, col(140, 170, 210), 0.45f);
    dr_vline(x + 34, y + 30, y + h - 8, col(210, 110, 100), 0.6f);   /* red margin */
    for (int r = 0; r < rows; r++) {
        int i = first + r, ry = y + 30 + r * 19;
        const Patch *p = patch_get(i);
        int s = i == u->patch_sel;
        if (s) dr_round(x + 6, ry - 2, mid - x - 16, 17, 3, col(250, 226, 150), 1.f);
        char n[16];
        snprintf(n, sizeof(n), "%02d", i + 1);
        dr_text(x + 12, ry + 3, n, 1, col(120, 100, 80), 1.f);
        dr_text(x + 42, ry + 3, p->used ? p->name : "-", 1, p->used ? INKC : col(160, 140, 120), 1.f);
        if (i == u->patch && !u->scratch) dr_disc((float)(mid - 20), (float)ry + 6.5f, 3, LID, 1.f);
    }
    /* the right page: the chosen catch */
    const Patch *p = patch_get(u->patch_sel);
    char n[16];
    snprintf(n, sizeof(n), "%02d", u->patch_sel + 1);
    dr_text(mid + 16, y + 14, "NO.", 1, col(120, 100, 80), 1.f);
    dr_text(mid + 40, y + 10, n, 2, INKC, 1.f);
    if (p->used) {
        dr_text(mid + 16, y + 34, p->name, 1, INKC, 1.f);
        dr_hline(mid + 16, x + w - 16, y + 46, col(150, 130, 100), 0.6f);
        int k = 0;
        for (int sl = 0; sl < NSLOTS; sl++)
            if (p->slot[sl].def) {
                float lx = (float)(mid + 34 + (k % 3) * 66), ly = (float)(y + 86 + (k / 3) * 70);
                draw_lure(p->slot[sl].def->category, lx, ly, p->slot[sl].on, 1.0);
                dr_text_c((int)lx, (int)ly + 24, p->slot[sl].def->name, 1, INKC, 1.f);
                k++;
            }
    } else {
        dr_text(mid + 16, y + 34, "AN EMPTY PAGE", 1, col(150, 130, 110), 1.f);
        dr_text(mid + 16, y + 52, "SAVE THE LINE HERE WITH Y", 1, col(150, 130, 110), 1.f);
    }
    dr_text(mid + 16, y + h - 54, "LOAD ONTO THE LINE: A", 1, col(110, 90, 70), 1.f);
    dr_text(mid + 16, y + h - 40, "SAVE HERE: Y   SURPRISE: X", 1, col(110, 90, 70), 1.f);
    dr_text(mid + 16, y + h - 26, "RENAME: SEL+Y   JUMP: L1/R1", 1, col(110, 90, 70), 1.f);
    dr_text(mid + 16, y + h - 12, "BACK: B", 1, col(110, 90, 70), 1.f);
}

/* naming: keys as tackle-box compartments, the name written on a label */
static void naming(const UiState *u)
{
    dim_all(0.55f);
    int x = 32, y = 40, w = SCR_W - 64, h = 300;
    dr_round(x + 3, y + 4, w, h, 12, col(0, 0, 0), 0.4f);
    dr_round(x, y - 8, w, 16, 6, LID, 1.f);
    dr_round(x, y, w, h, 12, BOX, 1.f);
    dr_text_c(SCR_W / 2, y + 10, u->name_title ? u->name_title : "", 1, CREAM, 1.f);
    dr_round(x + 24, y + 26, w - 48, 28, 6, CREAM, 1.f);
    const char *t = u->name_text ? u->name_text : "";
    int tw = dr_text(x + 36, y + 33, t, 2, INKC, 1.f);
    if (fmod(u->t, 1.0) < 0.6) dr_blend(x + 38 + (t[0] ? tw : 0), y + 32, 2, 16, INKC, 0.9f);
    int kw = 36, kh = 26, gap = 4, kx0 = (SCR_W - (KB_COLS * kw + (KB_COLS - 1) * gap)) / 2, ky0 = y + 64;
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < KB_COLS; c++) {
            int kx = kx0 + c * (kw + gap), ky = ky0 + r * (kh + gap), s = u->key_row == r && u->key_col == c;
            dr_round(kx, ky, kw, kh, 4, s ? CREAM : BOX_D, 1.f);
            dr_round_line(kx, ky, kw, kh, 4, s ? CREAM : BOX_L, 0.8f);
            char ch[2] = { KB_KEYS[r][c], 0 };
            dr_text_c(kx + kw / 2, ky + 6, ch, 2, s ? INKC : CREAM, 1.f);
        }
    static const char *BIG[3] = { "SPACE", "DELETE", "DONE" };
    static const int SPAN[3][2] = { { 0, 4 }, { 4, 3 }, { 7, 3 } };
    for (int g = 0; g < 3; g++) {
        int kx = kx0 + SPAN[g][0] * (kw + gap), ww = SPAN[g][1] * (kw + gap) - gap, ky = ky0 + 4 * (kh + gap);
        int s = u->key_row == 4 && kb_group(u->key_col) == g;
        dr_round(kx, ky, ww, kh, 4, s ? (g == 2 ? LID : CREAM) : BOX_D, 1.f);
        dr_round_line(kx, ky, ww, kh, 4, g == 2 ? LID : BOX_L, 0.9f);
        dr_text_c(kx + ww / 2, ky + 9, BIG[g], 1, s ? INKC : CREAM, 1.f);
    }
    dr_text_c(SCR_W / 2, y + h - 16, "A TYPE   B DELETE   START DONE   Y CANCEL", 1, CREAM, 0.85f);
}

/* help: the angler's guide */
static void guide(const UiState *u)
{
    dim_all(0.55f);
    int x = 24, y = 14, w = SCR_W - 48, h = 356;
    dr_round(x + 3, y + 4, w, h, 8, col(0, 0, 0), 0.4f);
    dr_round(x, y, w, h, 8, PAPER, 1.f);
    dr_round(x, y, w, 26, 8, BOX, 1.f);
    dr_blend(x, y + 18, w, 8, BOX, 1.f);
    dr_text_c(SCR_W / 2, y + 9, "ANGLER'S GUIDE", 1, CREAM, 1.f);
    static const char *L[][2] = {
        { G_LEFT " " G_RIGHT, "CHOOSE A LURE ON THE LINE" },
        { "A", "LURE MENU: SETTINGS / CHANGE / MOVE / ON-OFF / REMOVE" },
        { "B", "LURE ON / OFF (TAILS RING OUT)" },
        { G_DOWN, "ADJUST ITS SETTINGS" },
        { "X", "TAP TEMPO, OR ITS ACTION (FREEZE, HOLD)" },
        { "IN SETTINGS", G_UP G_DOWN " SETTING  " G_LEFT G_RIGHT " TURN  Y RESET  B BACK" },
        { "MOVING", G_LEFT G_RIGHT " CARRY  A DROP  B PUT BACK" },
        { "L2 / R2", "INPUT TRIM" },
        { "START", "MUTE / UNMUTE" },
        { "SEL + L1/R1", "PREVIOUS / NEXT PATCH" },
        { "SEL + X", "CATCH LOG: LOAD, SAVE + NAME, SURPRISE ME" },
        { "SEL + A", "SAVE OVER THIS PATCH (TWICE)" },
        { "SEL + L2/R2", "OUTPUT LEVEL" },
        { "SEL + B", "INPUT: AUTO/STEREO/LEFT/RIGHT/MONO" },
        { "SEL + Y", "OUTPUT: ADAPTER / LINE OUT / BRICK" },
        { "SEL + " G_UP " " G_DOWN, "SCREEN BRIGHTNESS" },
        { "SEL + START", "QUIT" },
    };
    int n = (int)(sizeof(L) / sizeof(L[0]));
    for (int i = 0; i < n; i++) {
        dr_text(x + 14, y + 34 + i * 15, L[i][0], 1, RUST, 1.f);
        dr_text(x + 120, y + 34 + i * 15, L[i][1], 1, INKC, 1.f);
    }
    int yy = y + 34 + n * 15 + 2;
    dr_hline(x + 10, x + w - 11, yy, col(150, 130, 100), 0.6f);
    char buf[96];
    snprintf(buf, sizeof(buf), "INPUT   %.48s", u->a.in_ok ? u->a.in_name : "NOT FOUND");
    dr_text(x + 14, yy + 8, buf, 1, INKC, 1.f);
    snprintf(buf, sizeof(buf), "OUTPUT  %s  %.40s", u->a.out_ok ? u->a.out_label : "-", u->a.out_ok ? u->a.out_name : "NOT FOUND");
    dr_text(x + 14, yy + 22, buf, 1, INKC, 1.f);
    OutChoice o[MAX_OUTS];
    int no = audio_outputs(o, MAX_OUTS);
    char all[96] = "";
    for (int i = 0; i < no; i++) {
        char one[24];
        snprintf(one, sizeof(one), "%s%s", i ? " / " : "", o[i].label);
        strncat(all, one, sizeof(all) - strlen(all) - 1);
    }
    snprintf(buf, sizeof(buf), "FOUND: %.50s   DRIVER %s", all, u->a.driver);
    dr_text(x + 14, yy + 36, buf, 1, col(120, 100, 80), 1.f);
}

/* ---------- loading screen ---------- */
/* Dawn on the lake: the name over the water, and a bobber dropping onto it. */

void screen_splash(uint32_t *fb, double t, const char *status, int brightness)
{
    float tt = (float)t, ph = (float)fmod(t / CYCLE_SECONDS, 1.0);   /* dawn, as the lake starts */
    draw_lake(fb, ph, t);
    draw_reeds_and_fireflies(ph, t);
    Sky s = sky_at(ph);

    /* the name */
    for (int y = 34; y < 124; y++) dr_blend(0, y, SCR_W, 1, col(8, 10, 24), 0.28f * sinf(3.14159f * (float)(y - 34) / 90.f));
    float tin = fminf(1.f, fmaxf(0.f, (tt - 0.15f) / 0.6f));
    dr_text_c(SCR_W / 2 + 2, 62, "TACKLEBOX", 4, col(20, 14, 30), 0.45f * tin);
    dr_text_c(SCR_W / 2, 60, "TACKLEBOX", 4, CREAM, tin);
    dr_hline(SCR_W / 2 - 60, SCR_W / 2 + 60, 98, LID, 0.8f * tin);
    dr_text_c(SCR_W / 2, 106, "AN EFFECTS BOX FOR SYNTHS", 1, col(250, 220, 190), 0.85f * tin);

    /* the bobber: drops on its line, lands, settles, and the water rings */
    float bx = SCR_W / 2.f, by = 200.f, land = 0.95f;
    float y = by;
    if (tt < land) { float u = fmaxf(0.f, (tt - 0.3f) / (land - 0.3f)); y = -40.f + (by + 40.f) * u * u; }
    else y = by + 5.f * expf(-3.5f * (tt - land)) * sinf(11.f * (tt - land)) + 1.2f * sinf(tt * 1.6f);
    Col line_c = col_mix(s.light, WHITE, 0.4f);
    for (int k = 0; k < 24; k++) {   /* the line hangs from above with a little sag */
        float a = (float)k / 24.f, b = (float)(k + 1) / 24.f;
        dr_line(bx + 30.f * (1 - a) * (1 - a), -6.f + (y - 30.f) * a, bx + 30.f * (1 - b) * (1 - b), -6.f + (y - 30.f) * b, line_c, 0.55f, 1);
    }
    if (tt >= land)
        for (int k = 0; k < 3; k++) {
            float age = fmodf(tt - land + (float)k * 0.55f, 1.65f);
            float r = 10.f + age * 42.f, a = (1.f - age / 1.65f) * 0.55f;
            dr_ellipse_line(bx, by + 12.f, r, r * 0.24f, col_mix(s.light, WHITE, 0.3f), a);
        }
    if (tt >= land) dr_ellipse(bx, by + 12.f, 16, 3.5f, col(0, 0, 0), 0.18f);
    dr_glow(bx, y, 26, HUES[CAT_REVERB], 0.25f);
    lure_bobber(bx, y, HUES[CAT_REVERB], 1);

    /* what it's doing */
    if (status && status[0]) {
        char buf[64];
        int dots = (int)(tt * 3.f) % 4;
        snprintf(buf, sizeof(buf), "%s%.*s", status, dots, "...");
        dr_text(SCR_W / 2 - dr_text_w(status, 1) / 2, 336, buf, 1, CREAM, 0.8f);
    }
    if (tt < 0.5f) dim_all(1.f - tt / 0.5f);   /* fade in from black */
    static const float BRIGHT[5] = { 0.75f, 0.9f, 1.f, 1.2f, 1.4f };
    dr_brightness(BRIGHT[brightness < 0 ? 0 : brightness > 4 ? 4 : brightness]);
}

/* ---------- frame ---------- */

void screen_init(void)
{
    lake = malloc(sizeof(uint32_t) * SCR_W * SCR_H);
    lake_ph = -1.f;
}

static float fall(float shown, float now, float dt, float rate)
{
    if (now > shown) return now;
    float v = shown * expf(-dt * rate);
    return v < now ? now : v;
}

void screen_draw(uint32_t *fb, const UiState *u)
{
    float dt = u->dt;
    show_in = fall(show_in, fmaxf(u->m.in_l, u->m.in_r), dt, 6.f);
    show_out = fall(show_out, fmaxf(u->m.out_l, u->m.out_r), dt, 6.f);
    hold_in = fall(hold_in, show_in, dt, 1.2f);
    hold_out = fall(hold_out, show_out, dt, 1.2f);
    for (int i = 0; i < NSLOTS; i++) show_slot[i] = fall(show_slot[i], u->m.slot[i], dt, 4.f);
    if (u->m.in_clip) clip_in_t = 1.5f;
    if (u->m.out_clip) clip_out_t = 1.5f;
    clip_in_t -= dt;
    clip_out_t -= dt;

    float ph = (float)fmod(u->t / CYCLE_SECONDS, 1.0);
    draw_lake(fb, ph, u->t);
    line_and_lures(u, ph);
    draw_reeds_and_fireflies(ph, u->t);
    header(u);
    card(u);
    footer(u);
    if (u->mode == M_MENU) slot_menu(u);
    if (u->mode == M_PICKER) tray(u);
    else if (u->mode == M_PATCHES) catch_log(u);
    else if (u->mode == M_NAME) naming(u);
    else if (u->help) guide(u);

    static const float BRIGHT[5] = { 0.75f, 0.9f, 1.f, 1.2f, 1.4f };
    dr_brightness(BRIGHT[u->brightness < 0 ? 0 : u->brightness > 4 ? 4 : u->brightness]);
}
