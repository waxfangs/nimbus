/* SKIFF - what's on the screen.
 * A small modular case: your sound comes in through the IN module, runs down
 * patch cables through six effect modules and leaves through OUT. Adjusting an
 * effect pulls its module out of the case; new modules come from the catalogue;
 * patches live on the MEMORY module. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "screen.h"
#include "catch.h"
#include "patch.h"

#define PI_ 3.14159265f

/* ---------- the case ---------- */

#define CASE_TOP 34          /* top rail */
#define MOD_Y 46             /* modules hang between the rails */
#define MOD_H 272
#define RAIL_B (MOD_Y + MOD_H)
#define IN_W 36
#define SLOT_W 68
#define X0 15

typedef struct { Col face, ink, cap, accent; int brushed; } Style;
static const Style RS[CAT_COUNT + 1] = {
    { { 26, 27, 31 }, { 232, 232, 236 }, { 170, 190, 220 }, { 90, 150, 255 }, 0 },    /* reverb: black, blue caps */
    { { 196, 198, 202 }, { 24, 24, 28 }, { 30, 30, 34 }, { 30, 170, 160 }, 1 },       /* delay: brushed aluminium */
    { { 62, 44, 84 }, { 236, 226, 246 }, { 230, 226, 236 }, { 200, 140, 255 }, 0 },   /* modulation: deep purple */
    { { 188, 190, 194 }, { 24, 24, 28 }, { 236, 126, 40 }, { 236, 126, 40 }, 1 },     /* filter: aluminium, orange caps */
    { { 228, 218, 194 }, { 60, 40, 40 }, { 200, 90, 110 }, { 200, 90, 110 }, 0 },     /* texture: cream */
    { { 22, 22, 24 }, { 240, 226, 120 }, { 60, 60, 64 }, { 240, 210, 80 }, 0 },       /* dynamics: black, yellow */
    { { 28, 46, 34 }, { 170, 240, 160 }, { 30, 30, 32 }, { 130, 255, 130 }, 0 },      /* strange: dark green */
    { { 40, 41, 46 }, { 220, 220, 226 }, { 200, 200, 206 }, { 255, 90, 60 }, 0 },     /* utility: IN, OUT, MEMORY */
};
#define UTIL CAT_COUNT

static const Col ORANGE = { 255, 170, 70 }, WARM = { 255, 200, 110 }, SILK = { 232, 232, 236 }, GREY = { 140, 140, 146 },
                 RED = { 255, 70, 50 }, AMBER = { 255, 190, 60 }, GREEN = { 90, 230, 120 }, OLED = { 150, 210, 255 },
                 OLED_BG = { 4, 6, 10 }, BLANK = { 50, 51, 56 };
static const Col CABLE[8] = { { 240, 200, 60 }, { 230, 80, 70 }, { 70, 160, 240 }, { 120, 220, 110 },
                              { 240, 140, 40 }, { 200, 110, 230 }, { 230, 230, 230 }, { 60, 200, 200 } };
static const char *TAB_NAMES[CAT_COUNT] = { "REVERB", "DELAY", "MOD", "FILTER", "TEXTURE", "DYNAMICS", "STRANGE" };

Col screen_hue(int c) { return RS[c >= 0 && c <= CAT_COUNT ? c : UTIL].accent; }

/* displayed meter levels (with falloff) */
static float show_in, show_out, show_slot[NSLOTS], hold_in, hold_out, clip_in_t, clip_out_t;
static uint32_t *bg;      /* the empty case, drawn once */
static uint32_t *under;   /* the dimmed case behind a module that's come forward */

static float hsh(int x, int y)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xFFFF) / 65535.f;
}
static const char *cut(const char *s, int n)   /* the first n letters, for small labels */
{
    static char buf[4][24];
    static int k;
    k = (k + 1) & 3;
    snprintf(buf[k], sizeof(buf[k]), "%.*s", n < 23 ? n : 23, s ? s : "");
    return buf[k];
}

static void draw_case(void)
{
    dr_blend(0, 0, SCR_W, SCR_H, col(12, 12, 14), 1.f);
    for (int side = 0; side < 2; side++) {   /* walnut cheeks */
        int x0 = side ? SCR_W - 14 : 0;
        for (int x = 0; x < 14; x++)
            for (int y = CASE_TOP; y < RAIL_B + 12; y++) {
                float g = 0.85f + 0.15f * sinf((float)y * 0.09f + 3.f * sinf((float)(x + side * 7) * 0.6f)) + 0.05f * hsh(x + side * 30, y / 3);
                dr_px(x0 + x, y, col(96 * g, 58 * g, 34 * g), 1.f);
            }
        dr_vline(side ? x0 : x0 + 13, CASE_TOP, RAIL_B + 11, col(0, 0, 0), 0.5f);
    }
    for (int r = 0; r < 2; r++) {   /* rails */
        int y = r ? RAIL_B : CASE_TOP;
        dr_blend(14, y, SCR_W - 28, 12, col(160, 162, 168), 1.f);
        dr_blend(14, y, SCR_W - 28, 2, col(214, 216, 222), 1.f);
        dr_blend(14, y + 10, SCR_W - 28, 2, col(96, 98, 104), 1.f);
        dr_blend(14, y + 5, SCR_W - 28, 2, col(70, 72, 78), 1.f);
        /* the threaded strip, with a mounting hole every few HP and small HP ticks */
        dr_blend(14, y + 4, SCR_W - 28, 4, col(52, 54, 58), 1.f);
        for (int x = 22; x < SCR_W - 20; x += 10) {
            dr_round(x - 2, y + 4, 5, 4, 2, col(20, 20, 22), 1.f);
            dr_vline(x, y + 1, y + 2, col(60, 62, 66), 0.6f);
        }
    }
    /* depth: the back of the case falls into shadow toward the bottom */
    for (int y = MOD_Y; y < RAIL_B; y++) dr_blend(14, y, SCR_W - 28, 1, col(0, 0, 0), 0.25f * (float)(y - MOD_Y) / MOD_H);
    dr_blend(14, MOD_Y, SCR_W - 28, 3, col(0, 0, 0), 0.5f);
}

/* ---------- panel parts ---------- */

static void screw(float x, float y)
{
    dr_disc(x, y, 3.2f, col(150, 150, 156), 1.f);
    dr_disc(x - 0.6f, y - 0.6f, 2.2f, col(190, 190, 196), 1.f);
    dr_line(x - 2, y + 1.5f, x + 2, y - 1.5f, col(70, 70, 76), 1.f, 1.f);
}
static void jack(float x, float y)
{
    for (int k = 0; k < 6; k++) {
        float a0 = (float)k * PI_ / 3.f, a1 = a0 + PI_ / 3.f;
        dr_tri(x, y, x + cosf(a0) * 5.2f, y + sinf(a0) * 5.2f, x + cosf(a1) * 5.2f, y + sinf(a1) * 5.2f, col(178, 180, 186), 1.f);
    }
    dr_disc(x - 0.5f, y - 0.5f, 3.4f, col(210, 212, 218), 1.f);
    dr_disc(x, y, 2.3f, col(8, 8, 10), 1.f);
}
static void knob(float cx, float cy, float r, float v, Col cap, Col ink, int sel, int skirt)
{
    if (sel) dr_glow(cx, cy, r * 2.3f, WARM, 0.45f);
    for (int k = 0; k < 11; k++) {
        float a = (-225.f + 270.f * (float)k / 10.f) * PI_ / 180.f, l = k % 5 == 0 ? 4.f : 2.5f;
        dr_line(cx + cosf(a) * (r + 2.5f), cy - sinf(a) * (r + 2.5f), cx + cosf(a) * (r + 2.5f + l), cy - sinf(a) * (r + 2.5f + l), ink, 0.7f, 1);
    }
    dr_disc(cx + 1, cy + 2, r, col(0, 0, 0), 0.45f);
    if (skirt == 3) { dr_disc(cx, cy, r, col(24, 24, 26), 1.f); dr_disc(cx, cy, r * 0.5f, cap, 1.f); }
    else if (skirt) { dr_disc(cx, cy, r, col(20, 20, 22), 1.f); dr_disc(cx, cy, r * 0.72f, cap, 1.f); }
    else dr_disc(cx, cy, r, cap, 1.f);
    for (int k = 0; k < 16; k++) {
        float a = (float)k * PI_ / 8.f;
        dr_px((int)(cx + cosf(a) * r * 0.62f), (int)(cy + sinf(a) * r * 0.62f), col(0, 0, 0), 0.25f);
    }
    dr_disc(cx - r * 0.25f, cy - r * 0.3f, r * 0.32f, col(255, 255, 255), 0.13f);
    float a = (225.f - 270.f * v) * PI_ / 180.f;
    Col ln = skirt == 3 ? col(250, 250, 250) : cap.r + cap.g + cap.b > 380 ? col(20, 20, 22) : col(250, 250, 250);
    dr_line(cx + cosf(a) * r * 0.15f, cy - sinf(a) * r * 0.15f, cx + cosf(a) * r * 0.92f, cy - sinf(a) * r * 0.92f, ln, 1.f, r > 12 ? 2.2f : 1.4f);
}
static void led(float x, float y, Col c, float on)
{
    if (on > 0.05f) dr_glow(x, y, 8, c, 0.7f * on);
    dr_disc(x, y, 2.4f, col_mix(col_scale(c, 0.22f), c, on), 1.f);
    dr_disc(x - 0.6f, y - 0.7f, 0.8f, col(255, 255, 255), 0.5f * on + 0.1f);
}
static void toggle(float x, float y, int up)
{
    dr_round((int)x - 4, (int)y - 7, 8, 14, 2, col(30, 30, 32), 1.f);
    dr_disc(x, y, 2.6f, col(190, 192, 198), 1.f);
    dr_line(x, y, x, y + (up ? -8.f : 8.f), col(200, 202, 208), 1.f, 2.4f);
}
static void button(float x, float y, Col c, int lit)
{
    if (lit) dr_glow(x, y, 12, c, 0.6f);
    dr_disc(x, y + 1, 6.5f, col(0, 0, 0), 0.4f);
    dr_disc(x, y, 6.5f, col(20, 20, 22), 1.f);
    dr_disc(x, y, 5.f, lit ? col_mix(c, col(255, 255, 255), 0.3f) : col_scale(c, 0.55f), 1.f);
    dr_disc(x - 1.5f, y - 1.5f, 1.6f, col(255, 255, 255), 0.35f);
}
static void oled(int x, int y, int w, int h)
{
    dr_round(x - 2, y - 2, w + 4, h + 4, 2, col(70, 72, 78), 1.f);
    dr_blend(x, y, w, h, OLED_BG, 1.f);
}
/* the jack panel: a little darker on light faces, lighter on dark ones */
static Col panel_tone(const Style *st)
{
    float lum = st->face.r * 0.3f + st->face.g * 0.59f + st->face.b * 0.11f;
    return col_scale(st->face, lum > 140.f ? 0.84f : 1.35f);
}
static void faceplate(int x, int y, int w, int h, const Style *st)
{
    dr_blend(x, y, w, h, st->face, 1.f);
    if (st->brushed) for (int yy = y; yy < y + h; yy++) dr_blend(x, yy, w, 1, col(255, 255, 255), 0.06f * hsh(yy, x));
    dr_vline(x, y, y + h - 1, col(255, 255, 255), 0.15f);
    dr_vline(x + w - 1, y, y + h - 1, col(0, 0, 0), 0.4f);
}


/* ---------- makers: every module comes from one of eight (made-up) makers ----------
 * Each maker has its own house style, after the way real makers' panels look:
 * SILVERLINE  calm brushed aluminium, grey printing, outlined sections
 * WESTWIND    cream panels split into dark sections, a different coloured knob each
 * IRONWORKS   black panels, fine pinstripes and a red mark, vintage-utilitarian
 * CLEARFIELD  black, crisp white type, a coloured title band, very clear
 * LANTERN     black with white line drawings and a lit ring round the main knob
 * MAGNETIC    brushed steel with a black head band and a VU meter, like a tape deck
 * STANDARD    plain light grey, black knobs with coloured caps, a model number
 * NEBULA      bold coloured panels with a big printed shape
 * Jacks are coloured by job: audio in yellow, audio out green, CV blue. */

enum { H_SILVER, H_WEST, H_IRON, H_CLEAR, H_LANTERN, H_MAGNETIC, H_STANDARD, H_NEBULA, H_COUNT };
static const char *MAKER[H_COUNT] = { "SILVERLINE", "WESTWIND", "IRONWORKS", "CLEARFIELD", "LANTERN", "MAGNETIC", "STANDARD", "NEBULA" };
static const struct { const char *name; int house; } HOUSE_OF[] = {
    { "HALL", H_SILVER }, { "SHIMMER", H_LANTERN }, { "PLATE", H_STANDARD }, { "BLOOM", H_SILVER }, { "SPRING", H_MAGNETIC },
    { "INFINITE", H_LANTERN }, { "CATHEDRAL", H_IRON }, { "CLOUD", H_SILVER }, { "GHOST", H_LANTERN },
    { "TAPE ECHO", H_MAGNETIC }, { "REVERSE", H_NEBULA }, { "PING-PONG", H_CLEAR }, { "BLUR ECHO", H_SILVER }, { "MULTI-TAP", H_IRON },
    { "PITCH ECHO", H_WEST }, { "DUB ECHO", H_IRON }, { "DUCK ECHO", H_CLEAR },
    { "CHORUS", H_STANDARD }, { "TIDE", H_SILVER }, { "PHASER", H_NEBULA }, { "TREMOLO", H_STANDARD }, { "FLANGER", H_CLEAR },
    { "VIBRATO", H_WEST }, { "ROTARY", H_MAGNETIC }, { "ORBIT", H_WEST }, { "ENSEMBLE", H_MAGNETIC }, { "FREQ SHIFT", H_WEST }, { "THROB", H_NEBULA },
    { "DRIFT", H_SILVER }, { "VOWEL", H_WEST }, { "ENVELOPE", H_NEBULA }, { "TILT EQ", H_CLEAR }, { "CUT", H_STANDARD },
    { "VACTROL", H_WEST }, { "COMB", H_IRON }, { "S&H FILTER", H_STANDARD },
    { "TAPE AGE", H_MAGNETIC }, { "BITCRUSH", H_NEBULA }, { "VINYL DUST", H_MAGNETIC }, { "RADIO", H_IRON }, { "WARMTH", H_MAGNETIC },
    { "FUZZ", H_NEBULA }, { "OCEAN", H_LANTERN },
    { "SWELL", H_SILVER }, { "COMPRESSOR", H_CLEAR }, { "GATE", H_STANDARD }, { "BREATH", H_LANTERN }, { "SOFTEN", H_SILVER }, { "LIMITER", H_CLEAR },
    { "FREEZE", H_LANTERN }, { "RESONATOR", H_WEST }, { "GRAINS", H_LANTERN }, { "RING MOD", H_WEST }, { "SMEAR", H_SILVER },
    { "DOPPLER", H_NEBULA }, { "STUTTER", H_IRON }, { "HARMONY", H_WEST }, { "SUB OCTAVE", H_IRON }, { "CHOIR", H_LANTERN },
    { "STRETCH", H_SILVER }, { "MEMORY", H_MAGNETIC }, { "WHALE", H_NEBULA }, { "PRISM", H_WEST }, { "DRONE BED", H_IRON },
    /* batch 5 */
    { "DARK", H_IRON }, { "CRYSTALS", H_LANTERN }, { "CASCADE", H_WEST }, { "LAYERS", H_MAGNETIC },
    { "SPLIT TREM", H_STANDARD }, { "SLICER", H_CLEAR }, { "PENDULUM", H_SILVER }, { "UNDERWATER", H_CLEAR },
    { "HORIZON", H_SILVER }, { "SEASONS", H_NEBULA }, { "MICRO LOOP", H_NEBULA }, { "ARPEGGIO", H_WEST },
    { "BRAKE", H_MAGNETIC }, { "SHADOW", H_IRON }, { "SYMPATHY", H_LANTERN }, { "REPLY", H_SILVER }, { "SHEPARD", H_NEBULA },
};

typedef struct { Style s; int house, skirt, num; float seed; Col caps[6]; } Theme;

static Col hsv(float h, float sa, float v)
{
    h = fmodf(h, 360.f); if (h < 0) h += 360.f;
    float c = v * sa, x = c * (1.f - fabsf(fmodf(h / 60.f, 2.f) - 1.f)), m = v - c, r, g, b;
    if (h < 60) { r = c; g = x; b = 0; } else if (h < 120) { r = x; g = c; b = 0; } else if (h < 180) { r = 0; g = c; b = x; }
    else if (h < 240) { r = 0; g = x; b = c; } else if (h < 300) { r = x; g = 0; b = c; } else { r = c; g = 0; b = x; }
    return col((r + m) * 255.f, (g + m) * 255.f, (b + m) * 255.f);
}

static Theme theme_for(const FxDef *d)
{
    Theme t;
    memset(&t, 0, sizeof(t));
    t.house = H_STANDARD;
    for (unsigned i = 0; i < sizeof(HOUSE_OF) / sizeof(HOUSE_OF[0]); i++) if (!strcmp(HOUSE_OF[i].name, d->name)) t.house = HOUSE_OF[i].house;
    int idx = fx_index(d);
    t.seed = (float)(idx * 7 + 3);
    t.num = 100 + idx * 3;
    t.s.accent = RS[d->category].accent;
    t.skirt = 1;
    static const Col WEST_CAPS[6] = { { 210, 60, 50 }, { 50, 110, 210 }, { 235, 190, 40 }, { 60, 160, 90 }, { 230, 120, 40 }, { 140, 80, 180 } };
    switch (t.house) {
    case H_SILVER: t.s.face = col(204, 206, 208); t.s.ink = col(64, 66, 70); t.s.cap = col(236, 236, 232); t.skirt = 0; t.s.brushed = 1; break;
    case H_WEST:   t.s.face = col(222, 214, 196); t.s.ink = col(236, 230, 214); t.skirt = 0;
                   for (int k = 0; k < 6; k++) t.caps[k] = WEST_CAPS[(k + idx) % 6];
                   break;
    case H_IRON:   t.s.face = col(26, 26, 28); t.s.ink = col(236, 232, 224); t.s.cap = col(34, 34, 36); break;
    case H_CLEAR:  t.s.face = col(18, 20, 24); t.s.ink = col(244, 246, 250); t.s.cap = col(52, 54, 58); break;
    case H_LANTERN: t.s.face = col(10, 10, 12); t.s.ink = col(240, 240, 240); t.s.cap = col(22, 22, 24); t.skirt = 0; break;
    case H_STANDARD: t.s.face = col(178, 180, 184); t.s.ink = col(16, 16, 18); t.skirt = 3;
                   for (int k = 0; k < 6; k++) t.caps[k] = k % 3 == 0 ? col(210, 50, 40) : k % 3 == 1 ? col(40, 90, 200) : col(230, 190, 40);
                   break;
    case H_MAGNETIC: t.s.face = col(196, 198, 200); t.s.ink = col(20, 20, 22); t.s.cap = col(210, 212, 216); t.s.brushed = 1; break;
    default:       t.s.face = hsv((float)(idx * 47 % 360), 0.62f, 0.78f); t.s.cap = col(26, 26, 28); t.skirt = 0;
                   t.s.ink = t.s.face.r * 0.3f + t.s.face.g * 0.59f + t.s.face.b * 0.11f > 140.f ? col(18, 16, 20) : col(250, 248, 244);
                   break;
    }
    if (t.house != H_WEST && t.house != H_STANDARD) for (int k = 0; k < 6; k++) t.caps[k] = t.s.cap;
    if (t.house == H_STANDARD) t.s.cap = col(24, 24, 26);
    return t;
}

static void label_c(const Theme *t, int cx, int y, const char *s, int scale, float a) { dr_text_c(cx, y, s, scale, t->s.ink, a); }

/* a disc kept inside a module's edges */
static void disc_in(float cx, float cy, float r, Col c, float a, int x, int y, int w, int h)
{
    for (int yy = (int)(cy - r); yy <= (int)(cy + r); yy++) {
        if (yy < y || yy >= y + h) continue;
        float dy = (float)yy + 0.5f - cy, hw = r * r - dy * dy;
        if (hw <= 0) continue;
        hw = sqrtf(hw);
        int x0 = (int)(cx - hw), x1 = (int)(cx + hw);
        if (x0 < x) x0 = x;
        if (x1 > x + w - 1) x1 = x + w - 1;
        if (x1 >= x0) dr_blend(x0, yy, x1 - x0 + 1, 1, c, a);
    }
}
static void house_face(int x, int y, int w, int h, const Theme *t, int big)
{
    Col f = t->s.face, ink = t->s.ink;
    float sd = t->seed;
    {
        dr_blend(x, y, w, h, f, 1.f);
        if (t->s.brushed) for (int yy = y; yy < y + h; yy++) dr_blend(x, yy, w, 1, col(255, 255, 255), 0.07f * hsh(yy, x));
    }
    float cx = (float)x + (float)w / 2.f, sc = big ? (float)w / 68.f : 1.f;
    int top = big ? y + 30 : y + 20;   /* below the title */
    switch (t->house) {
    case H_SILVER:   /* outlined sections */
        dr_round_line(x + 4, top + 2, w - 8, big ? 86 : 58, 4, ink, 0.35f);
        break;
    case H_WEST:     /* dark sections, like a sectioned control panel */
        dr_round(x + 3, top, w - 6, big ? 98 : 96, 5, col(30, 28, 30), 0.92f);
        dr_round(x + 3, y + (big ? 132 : 120), w - 6, big ? 106 : 80, 5, col(30, 28, 30), 0.92f);
        break;
    case H_IRON:     /* pinstripes and a red mark */
        for (int k = 0; k < 4; k++) dr_hline(x + 4, x + w - 5, top + k * 3, ink, 0.25f);
        dr_tri((float)(x + w - 14), (float)top, (float)(x + w - 6), (float)top, (float)(x + w - 6), (float)top + 8, col(220, 50, 40), 1.f);
        for (int yy = y + 30; yy < y + h - 70; yy += 6) for (int xx = x + 3 + ((yy / 6) & 1) * 3; xx < x + w - 3; xx += 6) dr_px(xx, yy, ink, 0.07f);
        break;
    case H_CLEAR:    /* a coloured title band */
        dr_blend(x + 1, y + 3, w - 2, big ? 26 : 14, t->s.accent, 0.95f);
        break;
    case H_LANTERN: { /* white line drawing */
        float px = 0, py = 0;
        for (int k = 0; k <= 40; k++) {
            float u = (float)k / 40.f, xx = (float)x + 4.f + u * (float)(w - 8), yy = (float)y + (float)h * 0.62f + 10.f * sc * sinf(u * 6.f + sd) * sinf(u * 2.3f + sd * 0.5f);
            if (k) dr_line(px, py, xx, yy, ink, 0.25f, 1.f);
            px = xx; py = yy;
        }
        for (int k = 0; k < 3; k++) dr_ellipse_line(cx + 14.f * sc * sinf(sd + (float)k), (float)y + (float)h * 0.5f, 6.f * sc + (float)k * 5.f, 6.f * sc + (float)k * 5.f, ink, 0.12f);
        break; }
    case H_STANDARD:
        dr_hline(x + 6, x + w - 7, y + 19, ink, 0.6f);
        break;
    case H_MAGNETIC:   /* a black head band like a tape machine */
        dr_blend(x + 1, y + 3, w - 2, big ? 26 : 14, col(22, 22, 24), 1.f);
        break;
    case H_NEBULA:   /* a big printed shape */
        disc_in(cx + (float)(w) * 0.25f * sinf(sd), (float)y + (float)h * 0.42f, (float)w * 0.55f, col_scale(f, 1.18f), 0.55f, x, y, w, h);
        disc_in(cx - (float)(w) * 0.3f, (float)y + (float)h * 0.75f, (float)w * 0.3f, col_scale(f, 0.8f), 0.55f, x, y, w, h);
        break;
    }
    dr_blend(x + 1, y, w - 2, big ? 4 : 3, t->s.accent, 0.9f);
    dr_vline(x, y, y + h - 1, col(255, 255, 255), 0.15f);
    dr_vline(x + w - 1, y, y + h - 1, col(0, 0, 0), 0.4f);
}
static Col title_ink(const Theme *t) { return t->house == H_CLEAR || t->house == H_WEST ? col(12, 12, 14) : t->house == H_MAGNETIC ? col(240, 240, 240) : t->s.ink; }

/* a little VU meter: cream face, red zone, needle */
static void vu(int x, int y, int w, int h, float v)
{
    dr_round(x - 1, y - 1, w + 2, h + 2, 2, col(30, 30, 32), 1.f);
    dr_blend(x, y, w, h, col(240, 228, 190), 1.f);
    float cx = (float)x + (float)w / 2.f, cy = (float)(y + h + 8), r = (float)h + 4.f;
    for (int k = 0; k <= 8; k++) {
        float a = (140.f - 100.f * (float)k / 8.f) * PI_ / 180.f;
        dr_line(cx + cosf(a) * (r - 5), cy - sinf(a) * (r - 5), cx + cosf(a) * (r - 2), cy - sinf(a) * (r - 2), k >= 6 ? col(200, 40, 30) : col(40, 36, 30), 1.f, 1);
    }
    float a = (140.f - 100.f * fminf(1.f, v)) * PI_ / 180.f;
    dr_line(cx, cy, cx + cosf(a) * (r - 2), cy - sinf(a) * (r - 2), col(20, 18, 16), 1.f, 1);
}

/* jacks coloured by job: 0 audio in (yellow), 1 audio out (green), 2 CV (blue) */
static void jack_io(float x, float y, int kind)
{
    static const Col JC[3] = { { 235, 190, 40 }, { 60, 190, 110 }, { 70, 130, 235 } };
    for (int k = 0; k < 6; k++) {
        float a0 = (float)k * PI_ / 3.f, a1 = a0 + PI_ / 3.f;
        dr_tri(x, y, x + cosf(a0) * 5.2f, y + sinf(a0) * 5.2f, x + cosf(a1) * 5.2f, y + sinf(a1) * 5.2f, col(178, 180, 186), 1.f);
    }
    dr_disc(x, y, 3.6f, JC[kind], 1.f);
    dr_disc(x, y, 2.1f, col(8, 8, 10), 1.f);
}

/* ---------- modules ---------- */

typedef struct { float in_x, in_y, out_x, out_y; } Jacks;

/* an effect module: its knobs show the effect's first three settings */
static Jacks fx_module(int x, int y, int w, int h, const FxDef *d, const float *k, int on, int ringing, int act, float lvl, int sel, double t)
{
    Theme th = theme_for(d);
    const Style *st = &th.s;
    Jacks j;
    house_face(x, y, w, h, &th, 0);
    screw((float)x + 7, (float)y - 6);
    screw((float)(x + w - 8), (float)(y + h + 6));
    float cx = (float)x + (float)w / 2.f;
    dr_text_c((int)cx, y + 8, d->name, 1, title_ink(&th), 1.f);
    if (th.house == H_LANTERN && on) dr_glow(cx, (float)y + 46, 22, st->accent, 0.35f + 0.4f * lvl);   /* the lit ring */
    if (th.house == H_LANTERN) dr_ring(cx, (float)y + 46, 19, st->accent, on ? 0.8f : 0.25f);
    knob(cx, (float)y + 46, 15.f, k[0], th.caps[0], st->ink, 0, th.skirt);
    label_c(&th, (int)cx, y + 67, d->p[0].name, 1, 0.85f);
    for (int s = 1; s <= 2 && s < d->nparams; s++) {
        float kx = cx + (s == 1 ? -16.f : 16.f);
        knob(kx, (float)y + 94, 7.f, k[s], th.caps[s], st->ink, 0, th.skirt);
        label_c(&th, (int)kx, y + 106, cut(d->p[s].name, 4), 1, 0.7f);
    }
    toggle(cx - 16, (float)y + 134, on);
    for (int q = 0; q < 3; q++) {
        float thr = q == 0 ? 0.03f : q == 1 ? 0.15f : 0.45f;
        led(cx + 2.f + (float)q * 8.f, (float)y + 134, st->accent, (on || ringing) && lvl > thr ? 1.f : 0.f);
    }
    if (th.house == H_STANDARD) { char m[16]; snprintf(m, sizeof(m), "R-%d", th.num); label_c(&th, (int)cx, y + 154, m, 1, 0.6f); }
    else if (th.house == H_MAGNETIC) vu(x + 9, y + 145, w - 18, 20, lvl);
    else { dr_disc(cx, (float)y + 160, 3.5f, col(220, 220, 224), 1.f); dr_line(cx - 2.5f, (float)y + 160, cx + 2.5f, (float)y + 160, col(40, 40, 44), 1.f, 1); }
    float pw = on ? 1.f : ringing ? 0.35f + 0.25f * sinf((float)t * 4.f) : 0.f;
    led(cx, (float)y + 176, RED, pw);
    label_c(&th, (int)cx, y + 190, MAKER[th.house], 1, 0.5f);   /* the maker's name */
    dr_blend(x + 4, y + h - 64, w - 8, 58, th.house == H_WEST ? col(30, 28, 30) : panel_tone(st), 1.f);
    const char *a = d->action ? d->action : d->tap_param >= 0 ? "TAP" : NULL;
    if (a) {
        label_c(&th, (int)cx, y + h - 61, cut(a, 7), 1, 0.8f);
        button(cx, (float)(y + h - 43), col(225, 60, 50), act);
    } else {
        label_c(&th, (int)cx, y + h - 61, "CV", 1, 0.55f);
        jack_io(cx, (float)(y + h - 43), 2);
    }
    label_c(&th, x + 12, y + h - 30, "IN", 1, 0.75f);
    label_c(&th, x + w - 13, y + h - 30, "OUT", 1, 0.75f);
    j.in_x = (float)(x + 12); j.in_y = (float)(y + h - 15);
    j.out_x = (float)(x + w - 13); j.out_y = (float)(y + h - 15);
    jack_io(j.in_x, j.in_y, 0);
    jack_io(j.out_x, j.out_y, 1);
    if (!on) dr_blend(x, y, w, h, col(0, 0, 0), ringing ? 0.25f : 0.4f);
    if (sel) {
        dr_round_line(x - 2, y - 2, w + 4, h + 4, 3, WARM, 1.f);
        dr_round_line(x - 3, y - 3, w + 6, h + 6, 4, WARM, 0.4f);
    }
    return j;
}
static void blank_module(int x, int y, int w, int h, int sel, int label)
{
    dr_blend(x, y, w, h, BLANK, 1.f);
    for (int yy = y; yy < y + h; yy++) dr_blend(x, yy, w, 1, col(255, 255, 255), 0.03f * hsh(yy, x));
    dr_vline(x, y, y + h - 1, col(255, 255, 255), 0.12f);
    dr_vline(x + w - 1, y, y + h - 1, col(0, 0, 0), 0.4f);
    screw((float)x + 7, (float)y - 6);
    screw((float)(x + w - 8), (float)(y + h + 6));
    if (label) dr_text_c(x + w / 2, y + h / 2 - 8, "EMPTY", 1, GREY, sel ? 0.9f : 0.5f);
    if (sel) {
        dr_text_c(x + w / 2, y + h / 2 + 6, "A: ADD", 1, WARM, 0.9f);
    }
}
/* IN and OUT: a level knob and a column of meter lights */
static Jacks util_module(int x, int y, int w, int h, const char *title, const char *knob_name, float knob_v, float lvl, float clip_t)
{
    const Style *st = &RS[UTIL];
    Jacks j;
    faceplate(x, y, w, h, st);
    screw((float)x + 7, (float)y - 6);
    screw((float)(x + w - 8), (float)(y + h + 6));
    float cx = (float)x + (float)w / 2.f;
    dr_blend(x + 1, y, w - 2, 3, st->accent, 0.9f);
    dr_text_c((int)cx, y + 8, title, 1, st->ink, 1.f);
    knob(cx, (float)y + 38, 9, knob_v, st->cap, st->ink, 0, 1);
    dr_text_c((int)cx, y + 52, knob_name, 1, st->ink, 0.6f);
    float db = lvl > 1e-5f ? 20.f * log10f(lvl) : -100.f;
    float f = fminf(1.f, fmaxf(0.f, (db + 48.f) / 48.f));
    for (int k = 0; k < 10; k++) {   /* top light red, then amber, then green */
        Col c = k == 0 ? RED : k < 3 ? AMBER : GREEN;
        float on = k == 0 ? (clip_t > 0 ? 1.f : 0.f) : (f * 10.f >= (float)(10 - k) ? 1.f : 0.f);
        led(cx, (float)(y + 74 + k * 13), c, on);
    }
    dr_text_c((int)cx, y + h - 50, "L R", 1, st->ink, 0.6f);
    jack(cx, (float)(y + h - 34));
    j.in_x = j.out_x = cx;
    j.in_y = j.out_y = (float)(y + h - 15);
    jack(cx, j.in_y);
    return j;
}
/* a patch cable with some weight: it leaves each jack downward, hangs in a
 * soft loop and casts a shadow; moulded plugs with a ribbed boot */
static void cable(float x0, float y0, float x1, float y1, Col c, float sag)
{
    float sg = sag * 0.9f + 3.f, pts[33][2];
    for (int k = 0; k <= 32; k++) {
        float u = (float)k / 32.f;
        pts[k][0] = x0 + (x1 - x0) * (u - 0.12f * sinf(2.f * PI_ * u));
        pts[k][1] = y0 + 12 + (y1 - y0) * u + sg * 4.f * u * (1 - u);
    }
    Col hi = col_mix(c, col(255, 255, 255), 0.6f), lo = col_scale(c, 0.7f);
    for (int k = 1; k <= 32; k++) dr_line(pts[k - 1][0] + 2.5f, pts[k - 1][1] + 4.f, pts[k][0] + 2.5f, pts[k][1] + 4.f, col(0, 0, 0), 0.3f, 6.f);
    for (int k = 1; k <= 32; k++) dr_line(pts[k - 1][0], pts[k - 1][1], pts[k][0], pts[k][1], lo, 1.f, 4.6f);
    for (int k = 1; k <= 32; k++) dr_line(pts[k - 1][0], pts[k - 1][1], pts[k][0], pts[k][1], c, 1.f, 3.2f);
    for (int k = 1; k <= 32; k++) dr_line(pts[k - 1][0] - 0.9f, pts[k - 1][1] - 0.9f, pts[k][0] - 0.9f, pts[k][1] - 0.9f, hi, 0.5f, 1.f);
    for (int e = 0; e < 2; e++) {
        float x = e ? x1 : x0, y = e ? y1 : y0;
        dr_disc(x, y, 4.2f, col(30, 30, 34), 1.f);
        dr_round((int)x - 3, (int)y + 2, 7, 11, 2, col(36, 36, 40), 1.f);
        dr_round((int)x - 2, (int)y + 11, 5, 4, 1, col_scale(c, 0.8f), 1.f);
        dr_blend((int)x - 3, (int)y + 3, 1, 9, col(255, 255, 255), 0.2f);
        for (int r = 0; r < 3; r++) dr_hline((int)x - 3, (int)x + 3, (int)y + 5 + r * 2, col(0, 0, 0), 0.4f);
    }
}

static int slot_x(int i) { return X0 + IN_W + i * SLOT_W; }

/* the whole row: IN, the six slots, OUT, and the cables between them */
static void skiff_row(const UiState *u)
{
    int focus = u->mode == M_CHAIN || u->mode == M_MENU || u->mode == M_MOVE;
    float mute = u->muted ? 0.f : 1.f;
    Jacks nodes[NSLOTS + 2];
    int nn = 0;
    float trim_k = (u->trim_db + 24.f) / 60.f, lvl_k = (u->level_db + 30.f) / 36.f;
    nodes[nn++] = util_module(X0, MOD_Y, IN_W, MOD_H, "IN", "TRIM", trim_k, show_in, clip_in_t);
    int lifted = u->mode == M_MOVE ? u->sel_slot : -1;
    for (int i = 0; i < NSLOTS; i++) {
        int x = slot_x(i), sel = focus && i == u->sel_slot;
        const FxDef *d = engine_fx(i);
        if (!d) { blank_module(x, MOD_Y, SLOT_W, MOD_H, sel, 1); continue; }
        if (i == lifted) { dr_blend(x, MOD_Y, SLOT_W, MOD_H, col(6, 6, 8), 1.f); continue; }   /* its gap in the case */
        float k[3];
        for (int p = 0; p < 3; p++) k[p] = p < d->nparams ? engine_knob(i, p) : 0.f;
        nodes[nn++] = fx_module(x, MOD_Y, SLOT_W, MOD_H, d, k, engine_on(i), engine_ringing(i), engine_action_active(i),
                                fminf(1.f, sqrtf(show_slot[i]) * 1.5f) * mute, 0, u->t);
    }
    /* the chosen slot stands out: the others dim a little */
    if (focus && lifted < 0)
        for (int i = 0; i < NSLOTS; i++)
            if (i != u->sel_slot) dr_blend(slot_x(i), MOD_Y, SLOT_W, MOD_H, col(0, 0, 0), 0.16f);
    nodes[nn++] = util_module(X0 + IN_W + NSLOTS * SLOT_W, MOD_Y, IN_W, MOD_H, u->line_out ? "LINE" : "OUT", "LEVEL", lvl_k, show_out, clip_out_t);
    {   /* every panel is screwed to the rails, top and bottom */
        for (int i = -1; i <= NSLOTS; i++) {
            int x = i < 0 ? X0 : i == NSLOTS ? X0 + IN_W + NSLOTS * SLOT_W : slot_x(i), w = (i < 0 || i == NSLOTS) ? IN_W : SLOT_W;
            if (i >= 0 && i < NSLOTS && (!engine_fx(i) || i == lifted)) continue;
            screw((float)x + 6.f, CASE_TOP + 6.f);
            screw((float)(x + w) - 6.f, RAIL_B + 6.f);
        }
    }
    for (int c = 0; c + 1 < nn; c++) {
        float dx = nodes[c + 1].in_x - nodes[c].out_x;
        cable(nodes[c].out_x, nodes[c].out_y, nodes[c + 1].in_x, nodes[c + 1].in_y, CABLE[c % 8], 9.f + 5.f * (float)(c % 3) + dx * 0.04f);
    }
    if (lifted >= 0 && engine_fx(lifted)) {   /* the carried module, held out of the case */
        const FxDef *d = engine_fx(lifted);
        int x = slot_x(lifted);
        float k[3];
        for (int p = 0; p < 3; p++) k[p] = p < d->nparams ? engine_knob(lifted, p) : 0.f;
        dr_blend(x + 6, MOD_Y + 4, SLOT_W, MOD_H, col(0, 0, 0), 0.5f);
        fx_module(x, MOD_Y - 10, SLOT_W, MOD_H, d, k, engine_on(lifted), engine_ringing(lifted), 0, 0.f, 1, u->t);
        float p = 0.6f + 0.4f * sinf((float)u->t * 5.f);
        if (lifted > 0) dr_text(x - 12, MOD_Y + MOD_H / 2 - 7, G_LEFT, 2, WARM, p);
        if (lifted < NSLOTS - 1) dr_text(x + SLOT_W + 2, MOD_Y + MOD_H / 2 - 7, G_RIGHT, 2, WARM, p);
    }
    if (focus) {
        /* a warm frame that glides to the chosen slot, and a marker on the top rail above it */
        static float fx = -1;
        float want = (float)slot_x(u->sel_slot);
        if (fx < 0 || u->dt <= 0 || fabsf(want - fx) > SLOT_W * 3) fx = want;
        fx += (want - fx) * fminf(1.f, u->dt * 16.f);
        if (fabsf(want - fx) < 0.5f) fx = want;
        int x = (int)lrintf(fx);
        if (lifted < 0) {
            dr_round_line(x - 4, MOD_Y - 4, SLOT_W + 8, MOD_H + 8, 5, WARM, 0.18f);
            dr_round_line(x - 3, MOD_Y - 3, SLOT_W + 6, MOD_H + 6, 4, WARM, 0.45f);
            dr_round_line(x - 2, MOD_Y - 2, SLOT_W + 4, MOD_H + 4, 3, WARM, 1.f);
            dr_round_line(x - 1, MOD_Y - 1, SLOT_W + 2, MOD_H + 2, 3, WARM, 0.6f);
        }
        float cx = (float)x + SLOT_W / 2.f;
        dr_tri(cx - 8, CASE_TOP + 1, cx + 8, CASE_TOP + 1, cx, CASE_TOP + 10, ORANGE, 1.f);
    }
}

/* ---------- header and footer ---------- */

/* text that glows a little, like a display */
static void glow_text(int x, int y, const char *s, int sc, Col c, float a)
{
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) if (dx || dy) dr_text(x + dx, y + dy, s, sc, c, 0.12f * a);
    dr_text(x, y, s, sc, col_mix(c, col(255, 255, 255), 0.25f), a);
}

/* the header is a display module: the patch in a glass window, then readouts */
static void header(const UiState *u)
{
    const Col VFD = { 255, 190, 110 };
    dr_blend(0, 0, SCR_W, 33, col(14, 14, 16), 1.f);
    dr_round(6, 3, 244, 27, 4, col(6, 8, 9), 1.f);
    dr_round_line(6, 3, 244, 27, 4, col(60, 62, 66), 1.f);
    dr_blend(8, 4, 240, 1, col(255, 255, 255), 0.06f);
    char buf[96];
    float blink = 0.65f + 0.3f * sinf((float)u->t * 3);
    if (!u->a.out_ok) glow_text(14, 12, "NO SOUND OUTPUT - CHECK ADAPTER", 1, RED, blink);
    else if (!u->a.in_ok) glow_text(14, 12, "NO INPUT YET - PLUG IN ADAPTER", 1, AMBER, blink);
    else {
        if (u->scratch) snprintf(buf, sizeof(buf), "NEW");
        else snprintf(buf, sizeof(buf), "%02d", u->patch + 1);
        glow_text(13, 9, buf, 2, col_scale(VFD, 0.6f), 1.f);
        int nx = 13 + dr_text_w(buf, 2) + 8, room = 244 - (nx - 6) - (u->edited ? 16 : 6);
        char name[40];
        snprintf(name, sizeof(name), "%s", u->patch_name ? u->patch_name : "");
        while (name[0] && dr_text_w(name, 2) > room) name[strlen(name) - 1] = 0;   /* a long name is shortened */
        int w = dr_text_w(name, 2);
        glow_text(nx, 9, name, 2, VFD, 1.f);
        if (u->edited) glow_text(nx + w + 3, 9, "*", 2, AMBER, 1.f);
    }
    /* readouts */
    char used[12] = "";
    if (u->input_mode == INPUT_AUTO)
        snprintf(used, sizeof(used), u->m.input_used == INPUT_LEFT ? " L" : u->m.input_used == INPUT_RIGHT ? " R" : " ST");
    char in_s[16], tr[12], lv[12], cpu[16], out_s[16];
    snprintf(in_s, sizeof(in_s), "%s%s", INPUT_MODE_NAMES[u->input_mode], used);
    snprintf(tr, sizeof(tr), "%+d", (int)lrintf(u->trim_db));
    snprintf(lv, sizeof(lv), "%+d", (int)lrintf(u->level_db));
    snprintf(out_s, sizeof(out_s), "%s", u->line_out ? "LINE" : u->a.out_label);
    const char *third = "CPU";
    Col third_c = VFD;
    if (u->line_out) {   /* for setting levels on an iPad or recorder: the output's peak */
        float pk = hold_out > 1e-4f ? 20.f * log10f(hold_out) : -99.f;
        third = "PEAK";
        if (pk > -60.f) snprintf(cpu, sizeof(cpu), "%d", (int)lrintf(pk));
        else snprintf(cpu, sizeof(cpu), "--");
        if (pk > -3.f) third_c = AMBER;
    } else snprintf(cpu, sizeof(cpu), "%d%%", (int)lrintf(u->a.load * 100.f));
    dr_text(260, 5, "IN", 1, GREY, 0.8f);     dr_text(260, 17, in_s, 1, SILK, 0.85f);
    dr_text(310, 5, "TRIM", 1, GREY, 0.8f);   glow_text(310, 17, tr, 1, VFD, 0.9f);
    dr_text(344, 5, "LEVEL", 1, GREY, 0.8f);  glow_text(344, 17, lv, 1, VFD, 0.9f);
    dr_text(382, 5, third, 1, GREY, 0.8f);    glow_text(382, 17, cpu, 1, third_c, 0.9f);
    dr_text(420, 5, "OUT", 1, GREY, 0.8f);    dr_text(420, 17, out_s, 1, SILK, 0.85f);
    if (u->battery >= 0) {
        snprintf(buf, sizeof(buf), "%s%d%%", u->charging ? "+" : "", u->battery);
        Col bc = u->battery <= 15 && !u->charging ? AMBER : VFD;
        dr_text_r(SCR_W - 6, 5, "BATT", 1, GREY, 0.8f);
        glow_text(SCR_W - 6 - dr_text_w(buf, 1), 17, buf, 1, bc, 0.9f);
    } else if (u->is_pi && (u->low_power || u->temp_c >= 0)) {   /* the Pi box: no battery gauge, so the chip's health */
        const char *lab = u->low_power ? "POWER" : "CHIP";
        if (u->low_power) snprintf(buf, sizeof(buf), "LOW");
        else snprintf(buf, sizeof(buf), "%dC", (int)lrintf(u->temp_c));
        Col hc = u->low_power || u->slowed || u->temp_c >= 75.f ? AMBER : VFD;
        dr_text_r(SCR_W - 6, 5, lab, 1, GREY, 0.8f);
        glow_text(SCR_W - 6 - dr_text_w(buf, 1), 17, buf, 1, hc, 0.9f);
    }
}

/* the bottom: one line about what's chosen (or a message), one line of buttons */
static void footer(const UiState *u, const char *desc, const char *keys)
{
    if (u->muted) {
        const char *m = "MUTED - START TO UNMUTE";
        int w = dr_text_w(m, 1) + 20;
        dr_round(SCR_W / 2 - w / 2, 342, w, 15, 7, AMBER, 0.85f + 0.1f * sinf((float)u->t * 3));
        dr_text_c(SCR_W / 2, 346, m, 1, col(30, 20, 10), 1.f);
    } else if (u->toast && u->toast[0] && u->toast_a > 0) {
        dr_text_c(SCR_W / 2, 346, u->toast, 1, WARM, u->toast_a);
    } else if (desc) dr_text_c(SCR_W / 2, 346, desc, 1, SILK, 0.75f);
    if (!keys) return;
    /* button legends as little keycaps, like the print under a synth's buttons */
    char tok[8][48];
    int nt = 0;
    const char *p = keys;
    while (*p && nt < 8) {
        while (*p == ' ') p++;
        const char *e = strstr(p, "   ");
        int n = e ? (int)(e - p) : (int)strlen(p);
        snprintf(tok[nt++], sizeof(tok[0]), "%.*s", n, p);
        p += n;
    }
    char cap[8][24], lab[8][48];
    int cw[8], tw[8], total = 0;
    for (int i = 0; i < nt; i++) {
        /* the cap holds the leading button names (A, B, X, Y, L1, R1, START, SELECT, arrows) */
        int n = 0;
        const char *q = tok[i];
        cap[i][0] = 0;
        while (*q) {
            const char *sp = strchr(q, ' ');
            int len = sp ? (int)(sp - q) : (int)strlen(q);
            char wd[16];
            snprintf(wd, sizeof(wd), "%.*s", len, q);
            int is_key = (len == 1 && strchr("ABXY", wd[0])) || !strcmp(wd, "L1") || !strcmp(wd, "R1") || !strcmp(wd, "L2") ||
                         !strcmp(wd, "R2") || !strcmp(wd, "START") || !strcmp(wd, "SELECT") || (unsigned char)wd[0] < 32;
            if (!is_key) break;
            n += snprintf(cap[i] + n, sizeof(cap[0]) - (size_t)n, "%s%s", n ? " " : "", wd);
            q += len;
            while (*q == ' ') q++;
        }
        snprintf(lab[i], sizeof(lab[0]), "%s", q);
        cw[i] = cap[i][0] ? dr_text_w(cap[i], 1) + 8 : 0;
        tw[i] = cw[i] + (lab[i][0] ? dr_text_w(lab[i], 1) + (cw[i] ? 4 : 0) : 0);
        total += tw[i] + (i ? 12 : 0);
    }
    if (total > SCR_W - 16) { dr_text_c(SCR_W / 2, 366, keys, 1, SILK, 0.9f); return; }
    int x = SCR_W / 2 - total / 2, y = 364;
    for (int i = 0; i < nt; i++) {
        if (cw[i]) {
            dr_round(x, y - 3, cw[i], 13, 3, col(46, 46, 52), 1.f);
            dr_blend(x + 1, y + 8, cw[i] - 2, 1, col(0, 0, 0), 0.4f);
            dr_text(x + 4, y, cap[i], 1, SILK, 1.f);
        }
        if (lab[i][0]) dr_text(x + cw[i] + (cw[i] ? 4 : 0), y, lab[i], 1, SILK, 0.85f);
        x += tw[i] + 12;
    }
}

static void dim_case(float a) { dr_blend(0, CASE_TOP, SCR_W, SCR_H - CASE_TOP, col(0, 0, 0), a); }

/* a big module that comes forward over the case */
static void big_module(int x, int y, int w, int h, const Style *st, const char *title, int scale)
{
    dr_blend(x + w, y + 6, 4, h, col(0, 0, 0), 0.6f);   /* shadow */
    dr_blend(x + 4, y + h, w, 6, col(0, 0, 0), 0.6f);
    faceplate(x, y, w, h, st);
    screw((float)x + 8, (float)y + 8); screw((float)(x + w - 9), (float)y + 8);
    screw((float)x + 8, (float)(y + h - 9)); screw((float)(x + w - 9), (float)(y + h - 9));
    dr_blend(x + 1, y, w - 2, 4, st->accent, 0.9f);
    dr_text_c(x + w / 2, y + 9, title, scale, st->ink, 1.f);
}

/* ---------- adjusting an effect ---------- */

static void settings(const UiState *u)
{
    const FxDef *d = engine_fx(u->sel_slot);
    if (!d) return;
    
    Theme th = theme_for(d);
    const Style *st = &th.s;
    int w = 236, h = 296, x = SCR_W / 2 - w / 2, y = 36;
    dr_blend(x + w, y + 6, 4, h, col(0, 0, 0), 0.6f);
    dr_blend(x + 4, y + h, w, 6, col(0, 0, 0), 0.6f);
    house_face(x, y, w, h, &th, 1);
    screw((float)x + 8, (float)y + 8); screw((float)(x + w - 9), (float)y + 8);
    screw((float)x + 8, (float)(y + h - 9)); screw((float)(x + w - 9), (float)(y + h - 9));
    dr_text_c(x + w / 2, y + 9, d->name, 2, title_ink(&th), 1.f);
    dr_text_r(x + w - 16, y + 223, MAKER[th.house], 1, st->ink, 0.55f);
    int sp = u->sel_param < d->nparams ? u->sel_param : 0;
    /* the module's little screen: the setting being turned */
    oled(x + 22, y + 36, w - 44, 40);
    const ParamDef *p = &d->p[sp];
    float kv = engine_knob(u->sel_slot, sp);
    char v[24];
    fx_param_format(p, kv, v, sizeof(v));
    dr_text(x + 28, y + 43, p->name, 1, OLED, 0.8f);
    dr_text_r(x + w - 28, y + 40, v, 2, OLED, 1.f);   /* the value, big */
    if (fx_param_is_discrete(p)) {
        int n = p->nlabels > 0 ? p->nlabels : 1, cur = (int)fx_param_value(p, kv), cw = (w - 56) / n;
        for (int i = 0; i < n; i++) dr_blend(x + 28 + i * cw + 1, y + 62, cw - 2, 7, OLED, i == cur ? 0.95f : 0.15f);
    } else {
        dr_blend(x + 28, y + 62, w - 56, 7, OLED, 0.15f);
        dr_blend(x + 28, y + 62, (int)((float)(w - 56) * kv), 7, OLED, 0.95f);
    }
    /* the knobs: two big, then up to four small */
    for (int q = 0; q < d->nparams; q++) {
        float cx, cy, r;
        if (q < 2) { cx = (float)x + (q ? 172.f : 64.f); cy = (float)y + 110.f; r = 21.f; }
        else { cx = (float)x + 40.f + 52.f * (float)(q - 2); cy = (float)y + 182.f; r = 11.f; }
        knob(cx, cy, r, engine_knob(u->sel_slot, q), th.caps[q], st->ink, q == sp, th.skirt);
        label_c(&th, (int)cx, (int)(cy + r + 8), d->p[q].name, 1, q == sp ? 1.f : 0.7f);
    }
    /* on / off and the X action */
    int on = engine_on(u->sel_slot), ringing = engine_ringing(u->sel_slot);
    led((float)(x + 30), (float)(y + 226), RED, on ? 1.f : ringing ? 0.4f : 0.f);
    dr_text(x + 40, y + 223, on ? "ON" : ringing ? "RINGING OUT" : "OFF", 1, st->ink, 0.85f);
    (void)st;
    const char *a = d->action ? d->action : d->tap_param >= 0 ? "TAP" : NULL;
    dr_blend(x + 6, y + h - 54, w - 12, 46, th.house == H_WEST ? col(30, 28, 30) : panel_tone(st), 1.f);
    jack_io((float)(x + 30), (float)(y + h - 22), 0);
    jack_io((float)(x + w - 30), (float)(y + h - 22), 1);
    dr_text_c(x + 30, y + h - 46, "IN", 1, st->ink, 0.7f);
    dr_text_c(x + w - 30, y + h - 46, "OUT", 1, st->ink, 0.7f);
    if (a) {
        char lb[24];
        snprintf(lb, sizeof(lb), "X %s", a);
        dr_text_c(x + w / 2, y + h - 46, lb, 1, st->ink, 0.85f);
        button((float)(x + w / 2), (float)(y + h - 24), col(225, 60, 50), engine_action_active(u->sel_slot));
    } else {
        dr_text_c(x + w / 2, y + h - 46, "CV", 1, st->ink, 0.55f);
        jack_io((float)(x + w / 2), (float)(y + h - 22), 2);
    }
    footer(u, d->about, G_UP G_DOWN " KNOB   " G_LEFT G_RIGHT " TURN   Y RESET   A ON/OFF   B BACK");
}

/* ---------- the module menu ---------- */

static void slot_menu(const UiState *u)
{
    if (!engine_fx(u->sel_slot)) return;
    int w = 138, h = 112;
    int x = slot_x(u->sel_slot) + SLOT_W / 2 - w / 2, y = 110;
    if (x < 18) x = 18;
    if (x + w > SCR_W - 18) x = SCR_W - 18 - w;
    const Style *st = &RS[UTIL];
    dr_round(x + 4, y + 6, w, h, 3, col(0, 0, 0), 0.6f);
    faceplate(x, y, w, h, st);
    screw((float)x + 7, (float)y + 7); screw((float)(x + w - 8), (float)(y + h - 8));
    dr_text_c(x + w / 2, y + 5, "MENU", 1, st->ink, 0.8f);
    oled(x + 10, y + 18, w - 20, h - 28);
    const char *items[MENU_COUNT] = { "SETTINGS", "CHANGE MODULE", "MOVE", engine_on(u->sel_slot) ? "SWITCH OFF" : "SWITCH ON",
                                      u->remove_confirm ? "A AGAIN: REMOVE" : "REMOVE" };
    for (int i = 0; i < MENU_COUNT; i++) {
        int ry = y + 23 + i * 16, s = i == u->menu_sel, danger = i == MENU_REMOVE;
        Col c = danger ? RED : OLED;
        if (s) dr_blend(x + 12, ry - 3, w - 24, 14, c, 1.f);
        dr_text(x + 18, ry, items[i], 1, s ? OLED_BG : c, 1.f);
    }
}

/* ---------- the main menu (MENU button) ---------- */

static void finish(int brightness);

static void main_menu(const UiState *u)
{
    int w = 220, h = 150, x = SCR_W / 2 - w / 2, y = 92;
    const Style *st = &RS[UTIL];
    dr_round(x + 4, y + 6, w, h, 3, col(0, 0, 0), 0.6f);
    faceplate(x, y, w, h, st);
    screw((float)x + 7, (float)y + 7); screw((float)(x + w - 8), (float)y + 7);
    screw((float)x + 7, (float)(y + h - 8)); screw((float)(x + w - 8), (float)(y + h - 8));
    dr_blend(x + 1, y, w - 2, 4, ORANGE, 0.9f);
    dr_text_c(x + w / 2, y + 8, "SKIFF", 1, st->ink, 0.8f);
    oled(x + 14, y + 22, w - 28, h - 36);
    char bright[32];
    snprintf(bright, sizeof(bright), "BRIGHTNESS   " G_LEFT " %d " G_RIGHT, u->brightness);
    const char *items[MAIN_COUNT] = { "CATCH", "VIEW", "PATCHES", bright };
    const char *about[MAIN_COUNT] = { "RECORD A SOUND WITH THE MIC", "THE VISUALS", "LOAD, SAVE, SURPRISE ME", "" };
    for (int i = 0; i < MAIN_COUNT; i++) {
        int ry = y + 30 + i * 24, sel = i == u->main_sel;
        if (sel) dr_blend(x + 16, ry - 4, w - 32, 22, OLED, 1.f);
        dr_text(x + 24, ry, items[i], 1, sel ? OLED_BG : OLED, 1.f);
        if (about[i][0]) dr_text(x + 24, ry + 9, about[i], 1, sel ? OLED_BG : OLED, sel ? 0.75f : 0.45f);
    }
}

/* ---------- CATCH ---------- */

void screen_catch(uint32_t *fb, const CatchUi *c)
{
    dr_target(fb);
    if (bg) memcpy(fb, bg, sizeof(uint32_t) * SCR_W * SCR_H);
    else draw_case();
    dr_blend(0, 0, SCR_W, SCR_H, col(0, 0, 0), 0.55f);
    const Style *st = &RS[UTIL];
    int x = 18, y = 10, w = SCR_W - 36, h = 322;
    big_module(x, y, w, h, st, "CATCH", 2);

    /* the four steps; this stage only has the first */
    static const char *STEP[4] = { "CAPTURE", "EDIT", "EFFECTS", "SAVE" };
    int sw = 96, sx = SCR_W / 2 - (4 * sw + 3 * 8) / 2;
    for (int i = 0; i < 4; i++) {
        int bx = sx + i * (sw + 8), on = i == 0;
        dr_round(bx, y + 34, sw, 15, 7, on ? ORANGE : col(50, 51, 56), on ? 1.f : 0.8f);
        dr_text_c(bx + sw / 2, y + 38, STEP[i], 1, on ? col(30, 20, 10) : GREY, on ? 1.f : 0.6f);
    }

    /* the display: the waveform, or what the mic hears */
    int dx = x + 22, dy = y + 60, dw = w - 44, dh = 150;
    oled(dx, dy, dw, dh);
    int mid = dy + dh / 2 + 6;   /* a line at the top for the label */
    char big[48] = "", small[64] = "";
    Col bc = OLED;
    int cap = CATCH_MAX_PEAKS;
    if (c->state == CATCH_NOMIC) {
        snprintf(big, sizeof(big), "THE MIC WON'T OPEN");
        snprintf(small, sizeof(small), "%.60s", c->error ? c->error : "");
        bc = RED;
    } else if (c->state == CATCH_READY) {
        snprintf(big, sizeof(big), "READY");
        snprintf(small, sizeof(small), "A TO RECORD - UP TO %d SECONDS", CATCH_MAX_S);
    } else {
        /* the waveform: while recording it grows across the whole minute, after it fills the window */
        int n = c->npeaks;
        if (c->state == CATCH_TAKE) cap = n > 0 ? n : 1;
        dr_hline(dx + 4, dx + dw - 5, mid, OLED, 0.2f);
        for (int px = 0; px < dw - 8; px++) {
            int a = (int)((long)px * cap / (dw - 8)), b = (int)((long)(px + 1) * cap / (dw - 8));
            if (a >= n) break;
            if (b <= a) b = a + 1;
            float pk = 0;
            for (int k = a; k < b && k < n; k++) if (c->peaks[k] > pk) pk = c->peaks[k];
            float hgt = sqrtf(pk);   /* a gentle curve: quiet sounds show, the mic's hiss stays a thin line */
            if (hgt > 1) hgt = 1;
            int hh = (int)(hgt * (dh / 2 - 16));
            int played = c->state == CATCH_TAKE && c->playing && px < (int)(c->play_pos * (dw - 8));
            Col wc = c->state == CATCH_REC ? RED : played ? ORANGE : OLED;
            if (hh > 0) dr_vline(dx + 4 + px, mid - hh, mid + hh, wc, pk >= 0.99f ? 1.f : 0.85f);
        }
        if (c->state == CATCH_TAKE && c->playing) {
            int ph = dx + 4 + (int)(c->play_pos * (dw - 8));
            dr_vline(ph, dy + 22, dy + dh - 5, WARM, 1.f);
        }
        if (c->state == CATCH_REC) {
            float blink = 0.5f + 0.5f * sinf((float)c->t * 6.f);
            dr_disc(dx + 16, dy + 14, 4.5f, RED, blink);
            char t[32];
            snprintf(t, sizeof(t), "REC  %02d:%02d / %02d:00", (int)c->rec_s / 60, (int)c->rec_s % 60, CATCH_MAX_S / 60);
            dr_text(dx + 26, dy + 10, t, 1, RED, 1.f);
        } else {
            char t[48];
            snprintf(t, sizeof(t), "TAKE  %.1f S%s%s", c->take_s, c->note && c->note[0] ? "   " : "", c->note ? c->note : "");
            dr_text(dx + 10, dy + 10, t, 1, OLED, 0.9f);
            if (c->playing) dr_text_r(dx + dw - 10, dy + 10, "PLAYING", 1, WARM, 1.f);
        }
    }
    if (big[0]) {
        glow_text(SCR_W / 2 - dr_text_w(big, 3) / 2, mid - 20, big, 3, bc, 1.f);
        dr_text_c(SCR_W / 2, mid + 14, small, 1, OLED, 0.8f);
    }

    /* the mic's level and gain */
    int my = dy + dh + 16, mx = dx, mw = dw - 150;
    dr_text(mx, my - 1, "MIC", 1, GREY, 0.9f);
    int bx = mx + 30, bw = mw - 30;
    dr_round(bx, my - 3, bw, 12, 4, col(12, 12, 14), 1.f);
    float lv = c->level > 1e-5f ? (20.f * log10f(c->level) + 60.f) / 60.f : 0.f;
    if (lv < 0) lv = 0;
    if (lv > 1) lv = 1;
    if (c->state != CATCH_NOMIC && lv > 0.01f) {
        Col lc = c->level >= 0.99f ? RED : lv > 0.8f ? AMBER : GREEN;
        int lw = (int)(bw * lv);
        dr_round(bx, my - 3, lw < 6 ? 6 : lw, 12, 4, lc, 0.95f);
    }
    char g[32];
    if (c->gain >= 0) snprintf(g, sizeof(g), "LEVEL %d/%d", c->gain, c->gain_max);
    else snprintf(g, sizeof(g), "LEVEL --");
    dr_text_r(dx + dw, my - 1, g, 1, c->gain >= 0 ? SILK : GREY, 0.9f);
    if (c->level >= 0.99f && c->state != CATCH_NOMIC) dr_text_c(SCR_W / 2, my + 16, "TOO LOUD - TURN THE LEVEL DOWN", 1, RED, 1.f);
    else if (c->state == CATCH_REC) dr_text_c(SCR_W / 2, my + 16, "NOTHING PLAYS WHILE RECORDING", 1, GREY, 0.8f);

    /* the bottom */
    UiState u;
    memset(&u, 0, sizeof(u));
    u.t = c->t;
    u.toast = c->toast;
    u.toast_a = c->toast_a;
    const char *desc = c->state == CATCH_TAKE ? "KEPT UNTIL YOU RECORD AGAIN" : c->state == CATCH_REC ? "" :
                       c->state == CATCH_NOMIC ? "SEND SKIFF-LOG.TXT TO CLAUDE" : "THE BRICK'S OWN MIC";
    const char *keys = c->state == CATCH_REC ? "A STOP" :
                       c->state == CATCH_TAKE ? (c->gain >= 0 ? "A PLAY/STOP   X RECORD AGAIN   " G_UP G_DOWN " LEVEL   B BACK" : "A PLAY/STOP   X RECORD AGAIN   B BACK") :
                       c->state == CATCH_NOMIC ? "B BACK" :
                       c->gain >= 0 ? "A RECORD   " G_UP G_DOWN " MIC LEVEL   B BACK" : "A RECORD   B BACK";
    footer(&u, desc, keys);
    finish(c->brightness);
}

/* ---------- the catalogue: choosing a module ---------- */

static const Col FAV_GOLD = { 255, 200, 80 };

/* a small five-pointed gold star, with a dark edge so it reads on any faceplate */
static void fav_star(float cx, float cy)
{
    float px[10], py[10];
    for (int k = 0; k < 10; k++) {
        float a = -1.5708f + (float)k * 0.6283185f, r = (k & 1) ? 2.4f : 6.f;
        px[k] = cx + r * cosf(a); py[k] = cy + r * sinf(a);
    }
    dr_disc(cx, cy, 7.5f, col(10, 10, 12), 0.55f);
    for (int k = 0; k < 10; k++) {
        int j = (k + 1) % 10;
        dr_tri(cx, cy, px[k], py[k], px[j], py[j], FAV_GOLD, 1.f);
    }
}

static void picker(const UiState *u)
{
    const FxDef *list[32];
    int n = fx_in_category(u->pick_cat, list, 32);
    int per = 6, mw = 80;
    /* the row only scrolls when the highlight would step off an edge, so walking back
       from the end moves the highlight left first instead of sliding the whole row */
    static int first = 0;
    if (u->pick_item < first) first = u->pick_item;
    if (u->pick_item > first + per - 1) first = u->pick_item - (per - 1);
    if (first > n - per) first = n - per;
    if (first < 0) first = 0;
    for (int i = first; i < n && i < first + per; i++) {
        int x = X0 + 2 + (i - first) * mw, s = i == u->pick_item;
        float k[3];
        for (int p = 0; p < 3; p++) k[p] = p < list[i]->nparams ? fx_param_default_knob(&list[i]->p[p]) : 0.f;
        fx_module(x, MOD_Y + 4 - (s ? 6 : 0), mw - 2, MOD_H - 4, list[i], k, 1, 0, 0, s ? 0.5f + 0.5f * sinf((float)u->t * 3.f) : 0.f, 0, u->t);
        if (!s) dr_blend(x, MOD_Y + 4, mw - 2, MOD_H - 4, col(0, 0, 0), 0.16f);   /* the others dim a little */
    }
    if (n > 0) {   /* the same warm frame as the rack, gliding to the chosen module */
        static float fx = -1;
        float want = (float)(X0 + 2 + (u->pick_item - first) * mw);
        if (fx < 0 || u->dt <= 0) fx = want;
        fx += (want - fx) * fminf(1.f, u->dt * 16.f);
        if (fabsf(want - fx) < 0.5f) fx = want;
        int x = (int)lrintf(fx), y = MOD_Y + 4 - 6, w = mw - 2, h = MOD_H - 4;
        dr_round_line(x - 4, y - 4, w + 8, h + 8, 5, WARM, 0.18f);
        dr_round_line(x - 3, y - 3, w + 6, h + 6, 4, WARM, 0.45f);
        dr_round_line(x - 2, y - 2, w + 4, h + 4, 3, WARM, 1.f);
        dr_round_line(x - 1, y - 1, w + 2, h + 2, 3, WARM, 0.6f);
    }
    if (first > 0) dr_text(3, MOD_Y + MOD_H / 2, G_LEFT, 1, WARM, 1.f);
    if (first + per < n) dr_text(SCR_W - 9, MOD_Y + MOD_H / 2, G_RIGHT, 1, WARM, 1.f);
    if (n == 0) {
        if (u->pick_cat == CAT_FAVS) {
            fav_star(SCR_W / 2.f, (float)(MOD_Y + MOD_H / 2 - 18));
            dr_text_c(SCR_W / 2, MOD_Y + MOD_H / 2, "NO FAVOURITES YET", 1, SILK, 1.f);
            dr_text_c(SCR_W / 2, MOD_Y + MOD_H / 2 + 14, "Y ON A MODULE ADDS IT HERE", 1, GREY, 1.f);
        } else dr_text_c(SCR_W / 2, MOD_Y + MOD_H / 2, "NOTHING HERE YET", 1, GREY, 1.f);
    }
    /* the kinds, as tabs on the top rail */
    int tw = (SCR_W - 28) / (CAT_COUNT + 1);
    for (int c = -1; c < CAT_COUNT; c++) {   /* FAVS first */
        int x = 14 + (c + 1) * tw, s = c == u->pick_cat;
        Col acc = c == CAT_FAVS ? FAV_GOLD : RS[c].accent;
        dr_round(x + 1, CASE_TOP, tw - 2, 13, 2, s ? acc : col(60, 62, 68), 1.f);
        dr_text_c(x + tw / 2, CASE_TOP + 3, c == CAT_FAVS ? "FAVS" : TAB_NAMES[c], 1, s ? col(10, 10, 12) : c == CAT_FAVS ? FAV_GOLD : col(200, 200, 206), 1.f);
    }
    char desc[96] = "";
    if (n > 0) {
        const FxDef *d = list[u->pick_item < n ? u->pick_item : 0];
        snprintf(desc, sizeof(desc), "%s%s   %d OF %d", d->about, engine_fx(u->sel_slot) == d ? " (IN THIS SLOT)" : "", u->pick_item + 1, n);
    }
    /* stars last, on each favourite's top corner, clear of its name */
    for (int i = first; i < n && i < first + per; i++)
        if (fx_is_fav(list[i])) fav_star((float)(X0 + 2 + (i - first) * mw + mw - 10), (float)(MOD_Y + 6 - (i == u->pick_item ? 6 : 0)));
    if (u->stock) footer(u, desc, "L1 R1 KIND   " G_LEFT G_RIGHT " MODULE   " G_UP G_DOWN " JUMP   A ADD   Y FAV   B CLOSE");
    else footer(u, desc, G_UP G_DOWN " KIND   " G_LEFT G_RIGHT " MODULE   A PATCH IT IN   Y FAV   B CLOSE");
}

/* ---------- MEMORY: patches ---------- */

static void memory(const UiState *u)
{
    
    const Style *st = &RS[UTIL];
    int w = 330, h = 296, x = SCR_W / 2 - w / 2, y = 36;
    big_module(x, y, w, h, st, "MEMORY", 1);
    oled(x + 14, y + 26, w - 28, 214);
    int rows = 11, first = u->patch_sel - rows / 2;
    if (first < 0) first = 0;
    if (first > NPATCHES - rows) first = NPATCHES - rows;
    int lw = 168;
    for (int r = 0; r < rows; r++) {
        int i = first + r, ry = y + 32 + r * 19, s = i == u->patch_sel;
        const Patch *p = patch_get(i);
        if (s) dr_blend(x + 16, ry - 4, lw, 16, OLED, 1.f);
        char nb[16];
        snprintf(nb, sizeof(nb), "%02d", i + 1);
        dr_text(x + 20, ry, nb, 1, s ? OLED_BG : col_scale(OLED, 0.6f), 1.f);
        dr_text(x + 40, ry, p->used ? cut(p->name, 20) : "-", 1, s ? OLED_BG : p->used ? OLED : col_scale(OLED, 0.4f), 1.f);
        if (i == u->patch && !u->scratch) dr_disc((float)(x + 14 + lw - 6), (float)ry + 3.5f, 2.5f, s ? OLED_BG : ORANGE, 1.f);
    }
    int rx = x + 14 + lw + 10;
    dr_vline(rx - 6, y + 30, y + 236, OLED, 0.3f);
    const Patch *p = patch_get(u->patch_sel);
    char nb[16];
    snprintf(nb, sizeof(nb), "%02d", u->patch_sel + 1);
    dr_text(rx, y + 32, nb, 2, OLED, 1.f);
    if (p->used) {
        int k = 0;
        for (int sl = 0; sl < NSLOTS; sl++)
            if (p->slot[sl].def) {
                int ry = y + 56 + k * 16;
                dr_disc((float)rx + 3, (float)ry + 3, 2.5f, RS[p->slot[sl].def->category].accent, p->slot[sl].on ? 1.f : 0.35f);
                dr_text(rx + 10, ry, p->slot[sl].def->name, 1, OLED, p->slot[sl].on ? 0.9f : 0.45f);
                k++;
            }
    } else {
        dr_text(rx, y + 58, "EMPTY", 1, col_scale(OLED, 0.6f), 1.f);
        dr_text(rx, y + 74, "Y SAVES HERE", 1, col_scale(OLED, 0.6f), 1.f);
    }
    static const char *B[3] = { "A LOAD", "Y SAVE", "X SURPRISE" };
    for (int k = 0; k < 3; k++) {
        float bx = (float)(x + 60 + k * 105), by = (float)(y + h - 24);
        dr_text_c((int)bx, (int)by - 22, B[k], 1, st->ink, 0.75f);
        dr_disc(bx, by, 9, col(20, 20, 22), 1.f);
        dr_disc(bx, by, 7, k == 2 ? col(240, 120, 40) : col(210, 210, 214), 1.f);
        dr_disc(bx - 2, by - 2, 2, col(255, 255, 255), 0.4f);
    }
    footer(u, "SELECT + Y RENAMES THE CHOSEN PATCH", G_UP G_DOWN " PATCH   L1 R1 JUMP 10   A LOAD   B BACK");
}

/* ---------- naming: a keypad module ---------- */

static void naming(const UiState *u)
{
    
    const Style *st = &RS[UTIL];
    int w = 470, h = 296, x = SCR_W / 2 - w / 2, y = 36;
    big_module(x, y, w, h, st, u->name_title ? u->name_title : "NAME", 1);
    oled(x + 30, y + 28, w - 60, 30);
    const char *t = u->name_text ? u->name_text : "";
    int tw = dr_text(x + 40, y + 35, t, 2, OLED, 1.f);
    if (fmod(u->t, 1.0) < 0.6) dr_blend(x + 42 + (t[0] ? tw : 0), y + 33, 2, 18, OLED, 0.9f);
    int kw = 36, kh = 26, gap = 4, kx0 = (SCR_W - (KB_COLS * kw + (KB_COLS - 1) * gap)) / 2, ky0 = y + 72;
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < KB_COLS; c++) {
            int kx = kx0 + c * (kw + gap), ky = ky0 + r * (kh + gap), s = u->key_row == r && u->key_col == c;
            dr_round(kx + 1, ky + 2, kw, kh, 4, col(0, 0, 0), 0.5f);
            dr_round(kx, ky, kw, kh, 4, s ? ORANGE : col(74, 76, 82), 1.f);
            dr_blend(kx + 3, ky + 1, kw - 6, 1, col(255, 255, 255), 0.2f);
            char ch[2] = { KB_KEYS[r][c], 0 };
            dr_text_c(kx + kw / 2, ky + 6, ch, 2, s ? col(20, 14, 8) : SILK, 1.f);
        }
    static const char *BIG[3] = { "SPACE", "DELETE", "DONE" };
    static const int SPAN[3][2] = { { 0, 4 }, { 4, 3 }, { 7, 3 } };
    for (int g = 0; g < 3; g++) {
        int kx = kx0 + SPAN[g][0] * (kw + gap), ww = SPAN[g][1] * (kw + gap) - gap, ky = ky0 + 4 * (kh + gap);
        int s = u->key_row == 4 && kb_group(u->key_col) == g;
        dr_round(kx + 1, ky + 2, ww, kh, 4, col(0, 0, 0), 0.5f);
        dr_round(kx, ky, ww, kh, 4, s ? ORANGE : g == 2 ? col(70, 110, 80) : col(74, 76, 82), 1.f);
        dr_text_c(kx + ww / 2, ky + 9, BIG[g], 1, s ? col(20, 14, 8) : SILK, 1.f);
    }
    footer(u, NULL, "A TYPE   B DELETE   START DONE   Y CANCEL");
}

/* ---------- the quick guide ---------- */

static void guide(const UiState *u)
{
    dim_case(0.7f);
    const Style *st = &RS[UTIL];
    int w = 488, h = u->sticks ? 345 : 330, x = SCR_W / 2 - w / 2, y = u->sticks ? 30 : 34;
    big_module(x, y, w, h, st, "QUICK GUIDE", 1);
    static const char *L[][2] = {
        { G_LEFT " " G_RIGHT, "CHOOSE A SLOT" },
        { "A", "MENU: SETTINGS / CHANGE / MOVE / ON-OFF / REMOVE" },
        { "B", "SWITCH THE MODULE ON / OFF (TAILS RING OUT)" },
        { G_DOWN, "ADJUST ITS KNOBS" },
        { "X", "TAP TEMPO, OR ITS BUTTON (FREEZE, HOLD...)" },
        { "ADJUSTING", G_UP G_DOWN " KNOB  " G_LEFT G_RIGHT " TURN  Y RESET  B BACK" },
        { "MOVING", G_LEFT G_RIGHT " CARRY  A DROP  B PUT BACK" },
        { "L2/R2  START", "INPUT TRIM  /  MUTE" },
        { "R1 / L1", "VIEW (THE VISUALS) / BACK TO THE RACK" },
        { "SEL + L1/R1", "PREVIOUS / NEXT PATCH" },
        { "SEL + X", "MEMORY: LOAD, SAVE + NAME, SURPRISE ME" },
        { "SEL + A", "SAVE OVER THIS PATCH (TWICE)" },
        { "SEL + L2/R2", "OUTPUT LEVEL" },
        { "SEL + B", "INPUT: AUTO/STEREO/LEFT/RIGHT/MONO" },
        { "SEL + Y", "OUTPUT: ADAPTER / LINE OUT / BRICK" },   /* the Pi's names replace this below */
        { "MENU / SEL+" G_RIGHT, "MAIN MENU: CATCH, VIEW, PATCHES, BRIGHTNESS" },
        { "SEL + START", "QUIT" },
    };
    int n = (int)(sizeof(L) / sizeof(L[0]));
    for (int i = 0; i < n; i++) {
        const char *what = L[i][1];
        if (u->is_pi && !strcmp(L[i][0], "SEL + Y")) what = "OUTPUT: ADAPTER / LINE OUT / HDMI / JACK";
        if (u->is_pi && !strcmp(L[i][0], "SEL + START")) what = "POWER OFF (ASKS FIRST)";
        dr_text(x + 16, y + 26 + i * 15, L[i][0], 1, ORANGE, 1.f);
        dr_text(x + 118, y + 26 + i * 15, what, 1, SILK, 0.9f);
    }
    if (u->sticks) {   /* Brick Pro, Xbox pads */
        dr_text(x + 16, y + 26 + n * 15, "R STICK", 1, ORANGE, 1.f);
        dr_text(x + 118, y + 26 + n * 15, "WARP / CLICK: HOLD / SEL+CLICK: MODE / HOLD L-CLICK: LOOP", 1, SILK, 0.9f);
        n++;
    }
    int yy = y + 26 + n * 15 + 2;
    dr_hline(x + 12, x + w - 13, yy, GREY, 0.5f);
    char buf[96];
    snprintf(buf, sizeof(buf), "INPUT   %.48s", u->a.in_ok ? u->a.in_name : "NOT FOUND");
    dr_text(x + 16, yy + 8, buf, 1, GREY, 1.f);
    snprintf(buf, sizeof(buf), "OUTPUT  %s  %.40s", u->a.out_ok ? (u->line_out ? "LINE" : u->a.out_label) : "-", u->a.out_ok ? u->a.out_name : "NOT FOUND");
    dr_text(x + 16, yy + 22, buf, 1, GREY, 1.f);
    OutChoice o[MAX_OUTS];
    int no = audio_outputs(o, MAX_OUTS);
    char all[96] = "";
    for (int i = 0; i < no; i++) {
        char one[24];
        snprintf(one, sizeof(one), "%s%s", i ? " / " : "", o[i].label);
        strncat(all, one, sizeof(all) - strlen(all) - 1);
    }
    if (u->is_pi && u->temp_c >= 0)
        snprintf(buf, sizeof(buf), "FOUND: %.32s   %s %d MS   CHIP %dC%s", all, u->a.driver, (int)lrintf(u->a.latency_ms),
                 (int)lrintf(u->temp_c), u->low_power ? " LOW POWER" : u->slowed ? " SLOWED" : "");
    else
        snprintf(buf, sizeof(buf), "FOUND: %.40s   DRIVER %s   %d MS", all, u->a.driver, (int)lrintf(u->a.latency_ms));
    dr_text(x + 16, yy + 36, buf, 1, GREY, 0.7f);
}

/* ---------- frame ---------- */

void screen_init(void)
{
    bg = malloc(sizeof(uint32_t) * SCR_W * SCR_H);
    under = malloc(sizeof(uint32_t) * SCR_W * SCR_H);
    if (!bg) return;
    dr_target(bg);
    draw_case();
}

static float fall(float shown, float now, float dt, float rate)
{
    if (now > shown) return now;
    float v = shown * expf(-dt * rate);
    return v < now ? now : v;
}

static void finish(int brightness)
{
    static const float BRIGHT[5] = { 0.75f, 0.9f, 1.f, 1.2f, 1.4f };
    dr_brightness(BRIGHT[brightness < 0 ? 0 : brightness > 4 ? 4 : brightness]);
}

static void start_frame(uint32_t *fb)
{
    dr_target(fb);
    if (bg) memcpy(fb, bg, sizeof(uint32_t) * SCR_W * SCR_H);
    else draw_case();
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

    int overlay = u->mode == M_SETTINGS || u->mode == M_PATCHES || u->mode == M_NAME;
    static int last_mode = -1;
    static double under_t = -10;
    if (overlay && under) {
        /* the case behind barely changes: draw it (dimmed) twice a second, not every frame */
        if (u->mode != last_mode || u->t - under_t > 0.5 || u->t < under_t) {
            start_frame(under);
            skiff_row(u);
            dim_case(0.6f);
            under_t = u->t;
        }
        dr_target(fb);
        memcpy(fb, under, sizeof(uint32_t) * SCR_W * SCR_H);
    } else start_frame(fb);
    last_mode = u->mode;
    if (u->mode == M_PICKER) {
        picker(u);
        header(u);
    } else {
        if (!overlay || !under) { skiff_row(u); if (overlay) dim_case(0.6f); }
        header(u);
        if (u->mode == M_SETTINGS) settings(u);
        else if (u->mode == M_PATCHES) memory(u);
        else if (u->mode == M_NAME) naming(u);
        else {
            const FxDef *d = engine_fx(u->sel_slot);
            char desc[96] = "", kb[96] = "";
            if (u->mode == M_MOVE) {
                snprintf(desc, sizeof(desc), "MOVING %s", d ? d->name : "");
                snprintf(kb, sizeof(kb), G_LEFT G_RIGHT " CARRY IT   A DROP HERE   B PUT IT BACK");
            } else if (u->mode == M_MENU) {
                snprintf(desc, sizeof(desc), "%s", d ? d->about : "");
                snprintf(kb, sizeof(kb), G_UP G_DOWN " CHOOSE   A OK   B BACK");
            } else if (!d) {
                snprintf(desc, sizeof(desc), "SLOT %d IS EMPTY", u->sel_slot + 1);
                snprintf(kb, sizeof(kb), G_LEFT G_RIGHT " SLOT   A ADD A MODULE   R1 VIEW   SELECT HOLD: GUIDE");
            } else {
                snprintf(desc, sizeof(desc), "%s  -  %s", d->name, d->about);
                const char *a = d->action ? d->action : d->tap_param >= 0 ? "TAP" : NULL;
                char xs[24] = "";
                if (a) snprintf(xs, sizeof(xs), "   X %s", a);
                snprintf(kb, sizeof(kb), G_LEFT G_RIGHT " SLOT   A MENU   B ON/OFF   " G_DOWN " ADJUST%s", xs);
            }
            if (u->mode == M_MAIN) {
                snprintf(kb, sizeof(kb), G_UP G_DOWN " CHOOSE   A OK   B BACK");
                dim_case(0.5f);
            }
            footer(u, u->mode == M_MAIN ? NULL : desc, kb);
            if (u->mode == M_MENU) slot_menu(u);
            if (u->mode == M_MAIN) main_menu(u);
        }
    }
    if (u->help) guide(u);
    finish(u->brightness);
}

/* ---------- loading screen ---------- */
/* The case in the dark; one by one the power lights come on. */

void screen_splash(uint32_t *fb, double t, const char *status, int brightness)
{
    float tt = (float)t;
    start_frame(fb);
    int px = X0 + 170, pw = 140;
    for (int i = 0; i < 8; i++) {
        int x = X0 + i * 60, w = 60;
        if (x >= px && x + w <= px + pw) continue;   /* fully behind the title module */
        blank_module(x, MOD_Y, w, MOD_H, 0, 0);
        float on = fminf(1.f, fmaxf(0.f, (tt - 0.25f - 0.12f * (float)i) * 5.f));
        float lx = (float)(x + w / 2);
        if (lx > px - 6 && lx < px + pw + 6) lx = x < px ? (float)(x + (px - x) / 2) : (float)(px + pw + (x + w - px - pw) / 2);
        led(lx, (float)(MOD_Y + 30), i % 3 == 0 ? GREEN : i % 3 == 1 ? AMBER : RED, on);
    }
    const Style *st = &RS[UTIL];
    faceplate(px, MOD_Y, pw, MOD_H, st);
    screw((float)px + 7, (float)MOD_Y - 6);
    screw((float)(px + pw - 8), (float)(MOD_Y + MOD_H + 6));
    float tin = fminf(1.f, fmaxf(0.f, (tt - 0.1f) / 0.5f));
    dr_text_c(px + pw / 2, MOD_Y + 84, "SKIFF", 4, SILK, tin);
    dr_blend(px + pw / 2 - 22, MOD_Y + 118, 44, 2, ORANGE, tin);
    dr_text_c(px + pw / 2, MOD_Y + 128, "EFFECTS FOR", 1, GREY, tin);
    dr_text_c(px + pw / 2, MOD_Y + 140, "SYNTHESIZERS", 1, GREY, tin);
    float pw_on = fminf(1.f, fmaxf(0.f, (tt - 0.2f) * 4.f));
    led((float)(px + pw / 2), (float)(MOD_Y + 186), RED, pw_on);
    dr_text_c(px + pw / 2, MOD_Y + 196, "POWER", 1, GREY, 0.8f);
    jack((float)(px + 30), (float)(MOD_Y + MOD_H - 20));
    jack((float)(px + pw - 30), (float)(MOD_Y + MOD_H - 20));
    if (status && status[0]) {
        char buf[64];
        int dots = (int)(tt * 3.f) % 4;
        snprintf(buf, sizeof(buf), "%s%.*s", status, dots, "...");
        dr_text(SCR_W / 2 - dr_text_w(status, 1) / 2, 350, buf, 1, SILK, 0.8f);
    }
    if (tt < 0.4f) dr_blend(0, 0, SCR_W, SCR_H, col(0, 0, 0), 1.f - tt / 0.4f);
    finish(brightness);
}

/* ---------- the volume cue ----------
 * A plain, standard pop-up: a speaker, a bar and the number, on a dark
 * rounded panel at the top, like the one in Knulli's own menus. */
void screen_volume(uint32_t *fb, int pct, int muted, float a)
{
    if (a <= 0.01f) return;
    dr_target(fb);
    const int w = 236, h = 40, x = SCR_W / 2 - w / 2, y = 30;
    const Col white = col(240, 240, 244);
    dr_round(x, y, w, h, 10, col(16, 16, 18), 0.86f * a);
    dr_round_line(x, y, w, h, 10, col(90, 90, 98), 0.6f * a);
    /* the speaker */
    float sx = (float)x + 16.f, sy = (float)y + h / 2.f;
    dr_blend((int)sx, (int)sy - 4, 5, 9, white, a);
    dr_tri(sx + 4.f, sy - 4.5f, sx + 12.f, sy - 10.f, sx + 12.f, sy + 10.f, white, a);
    dr_tri(sx + 4.f, sy - 4.5f, sx + 12.f, sy + 10.f, sx + 4.f, sy + 4.5f, white, a);
    if (muted || pct == 0) {
        dr_line(sx + 16.f, sy - 5.f, sx + 26.f, sy + 5.f, white, a, 2.f);
        dr_line(sx + 16.f, sy + 5.f, sx + 26.f, sy - 5.f, white, a, 2.f);
    } else {
        int waves = pct < 34 ? 1 : pct < 67 ? 2 : 3;
        for (int k = 0; k < waves; k++) {
            float r = 6.f + 5.f * (float)k, lx = 0, ly = 0;
            for (int s = 0; s <= 8; s++) {
                float t = -0.8f + 1.6f * (float)s / 8.f, px_ = sx + 11.f + r * cosf(t), py_ = sy + r * sinf(t);
                if (s) dr_line(lx, ly, px_, py_, white, a, 1.6f);
                lx = px_; ly = py_;
            }
        }
    }
    /* the bar */
    int bx = x + 58, bw = 120, by = y + h / 2 - 3;
    dr_round(bx, by, bw, 6, 3, col(70, 70, 78), a);
    int fw = muted ? 0 : bw * pct / 100;
    if (fw > 0) dr_round(bx, by, fw < 6 ? 6 : fw, 6, 3, white, a);
    char b[16];
    if (muted) snprintf(b, sizeof(b), "MUTED");
    else snprintf(b, sizeof(b), "%d", pct);
    dr_text_r(x + w - 14, y + h / 2 - 3, b, 1, white, a);
}

/* ---------- WARP: the right stick's little XY pad ---------- */

void screen_warp(uint32_t *fb, float x, float y, const char *mode, const char *readout, const char *tag, float a)
{
    if (a <= 0.01f) return;
    dr_target(fb);
    const Col VFD = { 255, 190, 110 }, white = col(240, 240, 244);
    const int w = 96, h = 112, px = SCR_W - w - 10, py = 40;
    dr_round(px, py, w, h, 9, col(14, 14, 16), 0.88f * a);
    int held = tag && *tag;
    dr_round_line(px, py, w, h, 9, held ? AMBER : col(90, 90, 98), (held ? 0.9f : 0.6f) * a);
    dr_text(px + 8, py + 6, mode, 1, white, 0.9f * a);
    if (held) dr_text_r(px + w - 8, py + 6, tag, 1, AMBER, a);
    /* the pad */
    const int s = 72, sx = px + (w - s) / 2, sy = py + 18;
    dr_round(sx, sy, s, s, 4, col(30, 30, 34), a);
    for (int k = 1; k < 4; k++) {
        dr_hline(sx + 2, sx + s - 3, sy + k * s / 4, col(70, 70, 78), (k == 2 ? 0.7f : 0.3f) * a);
        dr_vline(sx + k * s / 4, sy + 2, sy + s - 3, col(70, 70, 78), (k == 2 ? 0.7f : 0.3f) * a);
    }
    float cx = (float)sx + s / 2.f + x * (s / 2.f - 5.f), cy = (float)sy + s / 2.f - y * (s / 2.f - 5.f);
    dr_line((float)sx + s / 2.f, (float)sy + s / 2.f, cx, cy, VFD, 0.35f * a, 1.f);
    dr_glow(cx, cy, 11.f, VFD, 0.55f * a);
    dr_disc(cx, cy, 4.f, held ? AMBER : VFD, a);
    /* what it's doing */
    dr_text(px + 8, py + h - 16, readout, 1, VFD, a);
    if (!strcmp(mode, "TAPE")) {
        const char *t = y > 0.05f ? "WASH" : y < -0.05f ? "DARK" : "";
        if (*t) dr_text_r(px + w - 8, py + h - 16, t, 1, VFD, a);
    }
}

/* ---------- teaching SKIFF the buttons (a pad it doesn't know) ---------- */

void screen_learn(uint32_t *fb, const char *prompt, int step, int total, int skip_in, const char *note)
{
    dr_target(fb);
    dr_blend(0, 0, SCR_W, SCR_H, col(10, 10, 12), 1.f);
    const Style *st = &RS[UTIL];
    int w = 420, h = 220, x = SCR_W / 2 - w / 2, y = SCR_H / 2 - h / 2;
    big_module(x, y, w, h, st, "BUTTON SETUP", 1);
    dr_text_c(SCR_W / 2, y + 40, "SKIFF DOESN'T KNOW THIS PAD YET. ONE AT A TIME:", 1, SILK, 0.85f);
    int ps = dr_text_w(prompt, 3) > w - 40 ? 2 : 3;
    glow_text(SCR_W / 2 - dr_text_w(prompt, ps) / 2, y + 86 - ps * 3, prompt, ps, ORANGE, 1.f);
    dr_text_c(SCR_W / 2, y + 86 - ps * 3, prompt, ps, ORANGE, 1.f);
    char b[48];
    snprintf(b, sizeof(b), "%d OF %d", step, total);
    dr_text_c(SCR_W / 2, y + 128, b, 1, GREY, 1.f);
    /* progress */
    int bw = w - 80, bx = x + 40, by = y + 146;
    dr_round(bx, by, bw, 6, 3, col(60, 60, 66), 1.f);
    int fw = bw * (step - 1) / (total > 0 ? total : 1);
    if (fw > 0) dr_round(bx, by, fw < 6 ? 6 : fw, 6, 3, ORANGE, 1.f);
    if (skip_in > 0) {
        snprintf(b, sizeof(b), "NOT ON THIS PAD? SKIPS IN %d", skip_in);
        dr_text_c(SCR_W / 2, y + 166, b, 1, GREY, 0.9f);
    }
    if (note && *note) dr_text_c(SCR_W / 2, y + 186, note, 1, AMBER, 0.9f);
    finish(2);
}
