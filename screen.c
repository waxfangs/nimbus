/* Nimbus - what's on the screen.
 * A dark sky with slow mist. Your sound runs along a thread of light from IN to
 * OUT through six glowing stones (the slots); the card below shows the chosen
 * effect's settings. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "screen.h"
#include "patch.h"

#define BG_W 1024
static uint32_t *bg;   /* sky + mist, twice the screen width so it can scroll */

static const Col WHITE = { 236, 234, 248 };
static const Col SOFT  = { 160, 158, 190 };
static const Col DIM   = { 96, 96, 128 };
static const Col INK   = { 16, 16, 32 };
static const Col CARD  = { 22, 22, 42 };
static const Col AMBER = { 255, 186, 92 };
static const Col RED   = { 255, 92, 92 };

/* category colours */
static const Col HUES[CAT_COUNT + 1] = {
    { 120, 176, 255 },   /* reverb: moonlight blue */
    { 92, 222, 204 },    /* delay: sea glass */
    { 196, 148, 255 },   /* modulation: violet */
    { 255, 196, 104 },   /* filter: amber */
    { 255, 140, 170 },   /* texture: rose */
    { 236, 226, 150 },   /* dynamics: pale gold */
    { 170, 246, 136 },   /* strange: phosphor green */
    { 150, 150, 170 },   /* clear */
};
static const char *TAB_NAMES[CAT_COUNT] = { "REVERB", "DELAY", "MOD", "FILTER", "TEXTURE", "DYNAMICS", "STRANGE" };

Col screen_hue(int c) { return HUES[c >= 0 && c <= CAT_COUNT ? c : CAT_COUNT]; }

/* displayed meter levels (with falloff) */
static float show_in, show_out, show_slot[NSLOTS], hold_in, hold_out;
static float clip_in_t, clip_out_t;

/* ---------- background ---------- */

static float hash2(int x, int y)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xFFFF) / 65535.f;
}

/* value noise that wraps every `period` cells horizontally */
static float vnoise(float x, float y, int cell, int period)
{
    float fx = x / cell, fy = y / cell;
    int ix = (int)floorf(fx), iy = (int)floorf(fy);
    float tx = fx - ix, ty = fy - iy;
    tx = tx * tx * (3 - 2 * tx); ty = ty * ty * (3 - 2 * ty);
    int x0 = ((ix % period) + period) % period, x1 = (x0 + 1) % period;
    float a = hash2(x0, iy), b = hash2(x1, iy), c = hash2(x0, iy + 1), d = hash2(x1, iy + 1);
    return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
}

void screen_init(void)
{
    bg = malloc(sizeof(uint32_t) * BG_W * SCR_H);
    if (!bg) return;
    Col top = { 14, 11, 30 }, bottom = { 6, 16, 28 }, mist = { 120, 110, 170 };
    for (int y = 0; y < SCR_H; y++) {
        Col base = col_mix(top, bottom, (float)y / SCR_H);
        for (int x = 0; x < BG_W; x++) {
            float n = vnoise((float)x, y * 1.6f, 128, BG_W / 128) * 0.55f
                    + vnoise((float)x, y * 1.6f, 64, BG_W / 64) * 0.3f
                    + vnoise((float)x, y * 1.6f, 32, BG_W / 32) * 0.15f;
            float m = n - 0.45f;
            m = m > 0 ? m * m * 0.55f : 0.f;
            /* a few faint stars high up */
            float star = (y < 150 && hash2(x * 7 + 3, y * 13 + 1) > 0.9985f) ? 0.5f * (1.f - y / 150.f) : 0.f;
            Col c = col_mix(base, mist, m);
            c = col_mix(c, WHITE, star);
            bg[y * BG_W + x] = 0xFF000000u | ((uint32_t)c.r << 16) | ((uint32_t)c.g << 8) | (uint32_t)c.b;
        }
    }
}

static void draw_background(uint32_t *fb, double t)
{
    if (!bg) { for (int i = 0; i < SCR_W * SCR_H; i++) fb[i] = 0xFF0C0C1C; return; }
    int off = (int)fmod(t * 3.0, (double)BG_W);
    for (int y = 0; y < SCR_H; y++) {
        const uint32_t *row = bg + y * BG_W;
        int first = BG_W - off < SCR_W ? BG_W - off : SCR_W;
        memcpy(fb + y * SCR_W, row + off, sizeof(uint32_t) * (size_t)first);
        if (first < SCR_W) memcpy(fb + y * SCR_W + first, row, sizeof(uint32_t) * (size_t)(SCR_W - first));
    }
}

/* ---------- pieces ---------- */

#define TILE_W 66
#define TILE_H 88
#define TILE_GAP 12
#define TILE_Y 74
#define THREAD_Y 118
static int tile_x(int i) { return (SCR_W - (NSLOTS * TILE_W + (NSLOTS - 1) * TILE_GAP)) / 2 + i * (TILE_W + TILE_GAP); }

static void meter(int x, int y, int w, float lvl, float hold, float clip_t)
{
    dr_blend(x, y, w, 3, INK, 0.8f);
    float db = lvl > 1e-5f ? 20.f * log10f(lvl) : -100.f;
    float f = (db + 48.f) / 48.f;
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    Col c = clip_t > 0 ? RED : db > -6.f ? AMBER : col(120, 220, 200);
    dr_blend(x, y, (int)(w * f), 3, c, 0.9f);
    float hd = hold > 1e-5f ? 20.f * log10f(hold) : -100.f;
    float hf = (hd + 48.f) / 48.f;
    if (hf > 0 && hf <= 1) dr_vline(x + (int)(w * hf) - 1, y, y + 2, WHITE, 0.6f);
}

static void header(const UiState *u)
{
    dr_text(14, 10, "N I M B U S", 1, col(200, 190, 255), 0.85f);
    char buf[64];
    if (u->scratch) snprintf(buf, sizeof(buf), "NEW");
    else snprintf(buf, sizeof(buf), "%02d", u->patch + 1);
    dr_text(u->scratch ? 94 : 100, 10, buf, 1, u->scratch ? AMBER : SOFT, 1.f);
    int w = dr_text(118, 10, u->patch_name ? u->patch_name : "", 1, WHITE, 1.f);
    if (u->edited) dr_text(122 + w, 10, "*", 1, AMBER, 1.f);

    dr_text(330, 10, "IN", 1, DIM, 1.f);
    meter(346, 9, 60, show_in, hold_in, clip_in_t);
    dr_text(414, 10, "OUT", 1, DIM, 1.f);
    meter(436, 9, 62, show_out, hold_out, clip_out_t);

    /* battery, top right of the second line */
    if (u->battery >= 0) {
        snprintf(buf, sizeof(buf), "%s%d%%", u->charging ? "+" : "", u->battery);
        Col bc = u->battery <= 15 && !u->charging ? AMBER : DIM;
        int bw = dr_text_w(buf, 1);
        dr_text_r(SCR_W - 14, 28, buf, 1, bc, 1.f);
        /* a little battery outline */
        int bx = SCR_W - 14 - bw - 22, by = 27;
        dr_round_line(bx, by, 16, 9, 2, bc, 0.9f);
        dr_blend(bx + 16, by + 3, 2, 3, bc, 0.9f);
        dr_blend(bx + 2, by + 2, (int)(12.f * u->battery / 100.f + 0.5f), 5, bc, 0.9f);
    }
    /* second line: the quiet facts */
    if (!u->a.out_ok) {
        dr_text(14, 28, "NO SOUND OUTPUT FOUND - CHECK THE ADAPTER", 1, RED, 0.6f + 0.3f * (float)sin(u->t * 3));
    } else if (!u->a.in_ok) {
        dr_text(14, 28, "NO INPUT YET - PLUG IN THE ADAPTER", 1, AMBER, 0.55f + 0.3f * (float)sin(u->t * 3));
    } else {
        const char *im = INPUT_MODE_NAMES[u->input_mode];
        char used[12] = "";
        if (u->input_mode == INPUT_AUTO)
            snprintf(used, sizeof(used), u->m.input_used == INPUT_LEFT ? " L" : u->m.input_used == INPUT_RIGHT ? " R" : " ST");
        snprintf(buf, sizeof(buf), "TRIM %+d  LEVEL %+d  IN %s%s  OUT %s  CPU %d%%  %d MS",
                 (int)lrintf(u->trim_db), (int)lrintf(u->level_db), im, used, u->a.out_label,
                 (int)lrintf(u->a.load * 100.f), (int)lrintf(u->a.latency_ms));
        dr_text(14, 28, buf, 1, DIM, 0.9f);
    }
}

static void thread_and_tiles(const UiState *u)
{
    /* the thread of light, with motes that travel with the sound */
    float lvl[NSLOTS + 1];
    lvl[0] = show_in;
    for (int i = 0; i < NSLOTS; i++) {
        float s = engine_fx(i) && (engine_on(i) || engine_ringing(i)) ? show_slot[i] : 0.f;
        lvl[i + 1] = fmaxf(lvl[i] * 0.85f, s);
    }
    float mute = u->muted ? 0.25f : 1.f;
    for (int seg = 0; seg <= NSLOTS; seg++) {
        int xa = seg == 0 ? 12 : tile_x(seg - 1) + TILE_W;
        int xb = seg == NSLOTS ? SCR_W - 12 : tile_x(seg);
        float l = fminf(1.f, sqrtf(lvl[seg]) * 1.4f) * mute;
        dr_hline(xa, xb, THREAD_Y, col(150, 140, 220), 0.18f + 0.25f * l);
        if (l > 0.02f)
            for (float x = xa + fmodf((float)u->t * 26.f, 14.f); x < xb; x += 14.f) {
                float fade = fminf(1.f, fminf(x - xa, xb - x) / 6.f);
                dr_disc(x, THREAD_Y + 0.5f, 1.1f, WHITE, l * 0.8f * fade);
            }
    }
    dr_disc(10, THREAD_Y + 0.5f, 3.f, SOFT, 0.8f);
    dr_disc(SCR_W - 10, THREAD_Y + 0.5f, 3.f, SOFT, 0.8f);
    dr_text_c(10, THREAD_Y + 8, "IN", 1, DIM, 1.f);
    dr_text_c(SCR_W - 12, THREAD_Y + 8, "OUT", 1, DIM, 1.f);

    for (int i = 0; i < NSLOTS; i++) {
        const FxDef *d = engine_fx(i);
        int sel = i == u->sel_slot;
        int focus = sel && (u->mode == M_CHAIN || u->mode == M_MENU || u->mode == M_MOVE);
        int moving = sel && u->mode == M_MOVE;
        int x = tile_x(i), y = TILE_Y - (moving ? 12 : focus ? 4 : 0);
        if (moving) dr_glow(x + TILE_W / 2, y + TILE_H / 2, 52.f, WHITE, 0.10f);
        int cx = x + TILE_W / 2;
        char num[4];
        snprintf(num, sizeof(num), "%d", i + 1);
        if (!d) {
            dr_round(x, y, TILE_W, TILE_H, 9, INK, 0.55f);
            dr_dashed_round(x, y, TILE_W, TILE_H, 9, sel ? WHITE : DIM, focus ? 0.9f : sel ? 0.6f : 0.4f);
            dr_text_c(cx, y + 24, "+", 2, sel ? WHITE : DIM, 0.8f);
            dr_text_c(cx, y + 48, "EMPTY", 1, DIM, 1.f);
            dr_text_c(cx, y + 74, num, 1, DIM, 0.7f);
        } else {
            Col hue = screen_hue(d->category);
            int on = engine_on(i), ring = engine_ringing(i);
            float act = fminf(1.f, sqrtf(show_slot[i]) * 1.6f);
            dr_round(x, y, TILE_W, TILE_H, 9, CARD, 0.9f);
            if (on) dr_round(x, y, TILE_W, TILE_H, 9, hue, 0.08f + 0.06f * act);
            dr_round_line(x, y, TILE_W, TILE_H, 9, sel ? hue : DIM, focus ? 1.f : sel ? 0.6f : 0.45f);
            if (focus) dr_round_line(x - 2, y - 2, TILE_W + 4, TILE_H + 4, 11, hue, 0.35f);
            float oy = y + 24;
            if (on) {
                dr_glow(cx, oy, 16.f + 8.f * act, hue, 0.25f + 0.45f * act);
                dr_disc(cx, oy, 7.f, hue, 1.f);
                dr_disc(cx - 2, oy - 2, 2.5f, WHITE, 0.55f);
            } else {
                dr_ring(cx, oy, 7.f, hue, 0.6f);
                if (ring) dr_disc(cx, oy, 6.f, hue, 0.35f * act + 0.1f);
            }
            if (engine_action_active(i)) {
                float p = 0.5f + 0.5f * (float)sin(u->t * 2.5);
                dr_ring(cx, oy, 11.f + 2.f * p, hue, 0.4f + 0.4f * p);
            }
            dr_text_c(cx, y + 44, d->name, 1, on ? WHITE : SOFT, on ? 1.f : 0.75f);
            dr_text_c(cx, y + 56, CAT_NAMES[d->category], 1, hue, on ? 0.7f : 0.4f);
            dr_text_c(cx, y + 74, num, 1, DIM, 0.7f);
        }
        if (sel) {
            if (moving) {
                float p = 0.6f + 0.4f * (float)sin(u->t * 5);
                if (i > 0) dr_text(x - 12, y + TILE_H / 2 - 7, G_LEFT, 2, WHITE, p);
                if (i < NSLOTS - 1) dr_text(x + TILE_W + 2, y + TILE_H / 2 - 7, G_RIGHT, 2, WHITE, p);
                dr_text_c(cx, TILE_Y + TILE_H + 5, "MOVING", 1, WHITE, 0.9f);
            } else dr_text_c(cx, TILE_Y + TILE_H + 5, G_UP, 1, WHITE, focus ? 0.9f : 0.4f);
        }
    }
}

static void param_row(int y, const ParamDef *p, float knob, int sel, Col hue)
{
    /* sel: 0 = plain, 1 = chosen but not adjusting, 2 = adjusting */
    if (sel == 1) sel = 0;
    if (sel) dr_round(16, y - 2, SCR_W - 32, 17, 6, hue, 0.12f);
    dr_text(28, y + 3, p->name, 1, sel ? WHITE : SOFT, 1.f);
    int x0 = 118, x1 = 386;
    if (fx_param_is_discrete(p)) {
        int n = p->nlabels, cur = (int)fx_param_value(p, knob);
        for (int i = 0; i < n; i++) {
            float x = x0 + (n > 1 ? (float)(x1 - x0) * i / (n - 1) : 0);
            if (i == cur) dr_disc(x, y + 6.5f, 4.f, hue, 1.f);
            else dr_disc(x, y + 6.5f, 2.f, DIM, 0.9f);
        }
    } else {
        dr_hline(x0, x1, y + 6, DIM, 0.6f);
        int xk = x0 + (int)((x1 - x0) * knob);
        dr_blend(x0, y + 5, xk - x0, 3, hue, 0.85f);
        if (sel) dr_glow((float)xk, y + 6.5f, 9.f, hue, 0.4f);
        dr_disc((float)xk, y + 6.5f, 4.f, sel ? WHITE : hue, 1.f);
    }
    char v[24];
    fx_param_format(p, knob, v, sizeof(v));
    if (sel) {
        dr_text_r(480, y + 3, v, 1, WHITE, 1.f);
        dr_text(484, y + 3, G_RIGHT, 1, hue, 0.9f);
        dr_text(474 - dr_text_w(v, 1) - 8, y + 3, G_LEFT, 1, hue, 0.9f);
    } else dr_text_r(480, y + 3, v, 1, SOFT, 1.f);
}

static void card(const UiState *u)
{
    int x = 10, y = 178, w = SCR_W - 20, h = 174;
    const FxDef *d = engine_fx(u->sel_slot);
    Col hue = d ? screen_hue(d->category) : DIM;
    int active = u->mode == M_SETTINGS;
    dr_round(x, y, w, h, 12, CARD, active ? 0.9f : 0.82f);
    dr_round_line(x, y, w, h, 12, hue, active ? 0.9f : 0.3f);
    if (active) dr_round_line(x - 2, y - 2, w + 4, h + 4, 14, hue, 0.3f);
    char buf[48];
    if (!d) {
        snprintf(buf, sizeof(buf), "SLOT %d IS EMPTY", u->sel_slot + 1);
        dr_text(26, y + 16, buf, 2, SOFT, 1.f);
        dr_text(26, y + 46, "PRESS A TO CHOOSE AN EFFECT", 1, DIM, 1.f);
        return;
    }
    int on = engine_on(u->sel_slot);
    dr_text(26, y + 14, d->name, 2, hue, 1.f);
    dr_text(26, y + 36, d->about, 1, SOFT, 0.9f);

    /* on/off pill and the X action */
    int px = SCR_W - 26;
    const char *st = on ? "ON" : engine_ringing(u->sel_slot) ? "RINGING OUT" : "OFF";
    int sw = dr_text_w(st, 1) + 16;
    dr_round(px - sw, y + 12, sw, 13, 6, on ? hue : DIM, on ? 0.9f : 0.35f);
    dr_text_c(px - sw / 2, y + 15, st, 1, on ? INK : WHITE, 1.f);
    const char *b = d->action ? d->action : d->tap_param >= 0 ? "TAP" : NULL;
    if (b) {
        int lit = engine_action_active(u->sel_slot);
        snprintf(buf, sizeof(buf), "X %s", b);
        int bw = dr_text_w(buf, 1) + 16;
        dr_round(px - sw - 8 - bw, y + 12, bw, 13, 6, hue, lit ? 0.9f : 0.15f);
        dr_text_c(px - sw - 8 - bw / 2, y + 15, buf, 1, lit ? INK : hue, 1.f);
    }

    for (int p = 0; p < d->nparams; p++)
        param_row(y + 56 + p * 19, &d->p[p], engine_knob(u->sel_slot, p), p == u->sel_param ? (active ? 2 : 1) : 0, hue);
    if (!active) dr_text_r(SCR_W - 26, y + 32, G_DOWN " TO ADJUST", 1, DIM, 0.8f);
}

static void footer(const UiState *u)
{
    if (u->muted) {
        int w = dr_text_w("MUTED - START TO UNMUTE", 1) + 20;
        dr_round(SCR_W / 2 - w / 2, 358, w, 16, 7, AMBER, 0.85f + 0.1f * (float)sin(u->t * 3));
        dr_text_c(SCR_W / 2, 362, "MUTED - START TO UNMUTE", 1, INK, 1.f);
        return;
    }
    if (u->toast && u->toast[0] && u->toast_a > 0) {
        dr_text_c(SCR_W / 2, 362, u->toast, 1, WHITE, u->toast_a);
        return;
    }
    const FxDef *d = engine_fx(u->sel_slot);
    char buf[96];
    switch (u->mode) {
    case M_CHAIN:
        if (!d) snprintf(buf, sizeof(buf), G_LEFT G_RIGHT " SLOT   A CHOOSE EFFECT   HOLD SELECT: HELP");
        else {
            const char *act = d->action ? d->action : d->tap_param >= 0 ? "TAP" : NULL;
            char xs[24] = "";
            if (act) snprintf(xs, sizeof(xs), "   X %s", act);
            snprintf(buf, sizeof(buf), G_LEFT G_RIGHT " SLOT   A MENU   B ON/OFF   " G_DOWN " ADJUST%s", xs);
        }
        break;
    case M_MENU:     snprintf(buf, sizeof(buf), G_UP G_DOWN " CHOOSE   A OK   B BACK"); break;
    case M_SETTINGS: snprintf(buf, sizeof(buf), G_UP G_DOWN " SETTING   " G_LEFT G_RIGHT " TURN   Y RESET   A ON/OFF   B BACK"); break;
    case M_MOVE:     snprintf(buf, sizeof(buf), G_LEFT G_RIGHT " CARRY IT   A DROP HERE   B PUT IT BACK"); break;
    default:         buf[0] = 0;
    }
    dr_text_c(SCR_W / 2, 362, buf, 1, DIM, 0.85f);
}

/* ---------- overlays ---------- */

static void slot_menu(const UiState *u)
{
    const FxDef *d = engine_fx(u->sel_slot);
    if (!d) return;
    Col hue = screen_hue(d->category);
    const char *items[MENU_COUNT] = { "SETTINGS", "CHANGE EFFECT", "MOVE",
                                      engine_on(u->sel_slot) ? "TURN OFF" : "TURN ON",
                                      u->remove_confirm ? "A AGAIN: REMOVE" : "REMOVE" };
    int w = 132, h = 18 + MENU_COUNT * 18;
    int x = tile_x(u->sel_slot) + TILE_W / 2 - w / 2;
    if (x < 8) x = 8;
    if (x + w > SCR_W - 8) x = SCR_W - 8 - w;
    int y = TILE_Y + TILE_H + 14;
    dr_round(x + 3, y + 4, w, h, 10, col(0, 0, 0), 0.4f);   /* shadow */
    dr_round(x, y, w, h, 10, col(26, 26, 48), 0.98f);
    dr_round_line(x, y, w, h, 10, hue, 0.8f);
    for (int i = 0; i < MENU_COUNT; i++) {
        int ry = y + 9 + i * 18;
        int s = i == u->menu_sel;
        int danger = i == MENU_REMOVE;
        Col c = danger ? (u->remove_confirm ? RED : col(255, 150, 150)) : s ? WHITE : SOFT;
        if (s) dr_round(x + 5, ry - 3, w - 10, 15, 6, danger ? RED : hue, danger ? 0.25f : 0.22f);
        dr_text(x + 16, ry + 1, items[i], 1, c, 1.f);
        if (s) dr_text(x + 7, ry + 1, G_RIGHT, 1, danger ? RED : hue, 1.f);
    }
}

static void panel(int x, int y, int w, int h, Col edge)
{
    dr_blend(0, 0, SCR_W, SCR_H, col(0, 0, 8), 0.55f);
    dr_round(x, y, w, h, 12, col(18, 18, 36), 0.97f);
    dr_round_line(x, y, w, h, 12, edge, 0.5f);
}

static void picker(const UiState *u)
{
    Col hue = screen_hue(u->pick_cat);
    panel(24, 44, SCR_W - 48, 300, hue);
    char buf[48];
    snprintf(buf, sizeof(buf), "CHOOSE AN EFFECT FOR SLOT %d", u->sel_slot + 1);
    dr_text_c(SCR_W / 2, 58, buf, 1, SOFT, 1.f);
    /* category tabs */
    int tw = (SCR_W - 80) / CAT_COUNT;
    for (int c = 0; c < CAT_COUNT; c++) {
        int tx = 40 + c * tw;
        int s = c == u->pick_cat;
        Col h = screen_hue(c);
        if (s) dr_round(tx + 2, 74, tw - 4, 17, 7, h, 0.9f);
        dr_text_c(tx + tw / 2, 79, TAB_NAMES[c], 1, s ? INK : h, s ? 1.f : 0.75f);
    }
    dr_text(30, 79, G_LEFT, 1, DIM, 0.8f);
    dr_text(SCR_W - 35, 79, G_RIGHT, 1, DIM, 0.8f);

    {
        const FxDef *list[32];
        int n = fx_in_category(u->pick_cat, list, 32);
        int rows = 6, first = u->pick_item - rows + 1;
        if (first < 0) first = 0;
        if (first > 0) dr_text_c(SCR_W / 2, 96, G_UP, 1, DIM, 0.8f);
        if (first + rows < n) dr_text_c(SCR_W / 2, 302, G_DOWN, 1, DIM, 0.8f);
        for (int i = first; i < n && i < first + rows; i++) {
            int ry = 104 + (i - first) * 32;
            int s = i == u->pick_item;
            if (s) dr_round(40, ry, SCR_W - 80, 30, 8, hue, 0.16f);
            dr_disc(56, ry + 15, s ? 5.f : 3.5f, hue, s ? 1.f : 0.6f);
            dr_text(70, ry + 5, list[i]->name, 1, s ? WHITE : SOFT, 1.f);
            dr_text(70, ry + 17, list[i]->about, 1, DIM, s ? 1.f : 0.7f);
            if (engine_fx(u->sel_slot) == list[i]) dr_text_r(SCR_W - 52, ry + 11, "IN USE", 1, hue, 0.8f);
        }
        if (n == 0) dr_text_c(SCR_W / 2, 140, "NOTHING HERE YET", 1, DIM, 1.f);
    }
    dr_text_c(SCR_W / 2, 326, G_LEFT G_RIGHT " TYPE   " G_UP G_DOWN " EFFECT   A CHOOSE   B BACK", 1, DIM, 1.f);
}

static void patch_list(const UiState *u)
{
    panel(56, 30, SCR_W - 112, 326, col(200, 190, 255));
    dr_text_c(SCR_W / 2, 42, "PATCHES", 1, SOFT, 1.f);
    int rows = 13, first = u->patch_sel - rows / 2;
    if (first < 0) first = 0;
    if (first > NPATCHES - rows) first = NPATCHES - rows;
    for (int r = 0; r < rows; r++) {
        int i = first + r, ry = 58 + r * 20;
        const Patch *p = patch_get(i);
        int s = i == u->patch_sel;
        if (s) dr_round(70, ry - 4, SCR_W - 140, 17, 7, col(200, 190, 255), 0.16f);
        char buf[40];
        snprintf(buf, sizeof(buf), "%02d", i + 1);
        dr_text(84, ry, buf, 1, s ? WHITE : DIM, 1.f);
        dr_text(108, ry, p->used ? p->name : "- EMPTY -", 1, p->used ? (s ? WHITE : SOFT) : DIM, 1.f);
        if (i == u->patch) dr_disc(SCR_W - 86, ry + 3.5f, 3.f, AMBER, 1.f);
        /* little colour dots for the chain inside */
        if (p->used)
            for (int k = 0, dx = 0; k < NSLOTS; k++)
                if (p->slot[k].def) { dr_disc(300 + dx, ry + 3.5f, 2.5f, screen_hue(p->slot[k].def->category), p->slot[k].on ? 0.9f : 0.3f); dx += 9; }
    }
    dr_text_c(SCR_W / 2, 318, "A LOAD   Y SAVE HERE   X SURPRISE ME", 1, DIM, 1.f);
    dr_text_c(SCR_W / 2, 332, "SEL+Y RENAME   L1/R1 JUMP 10   B BACK", 1, DIM, 1.f);
}

static void naming(const UiState *u)
{
    Col edge = col(200, 190, 255);
    panel(36, 40, SCR_W - 72, 306, edge);
    dr_text_c(SCR_W / 2, 54, u->name_title ? u->name_title : "", 1, SOFT, 1.f);
    /* the name so far, with a blinking cursor */
    int fx = 60, fy = 72, fw = SCR_W - 120;
    dr_round(fx, fy, fw, 28, 8, INK, 0.9f);
    dr_round_line(fx, fy, fw, 28, 8, edge, 0.6f);
    const char *t = u->name_text ? u->name_text : "";
    int tw = dr_text(fx + 12, fy + 7, t, 2, WHITE, 1.f);
    if (fmod(u->t, 1.0) < 0.6) dr_blend(fx + 14 + (t[0] ? tw : 0), fy + 6, 2, 16, edge, 0.9f);
    /* keys */
    int kw = 36, kh = 26, gap = 4, kx0 = (SCR_W - (KB_COLS * kw + (KB_COLS - 1) * gap)) / 2, ky0 = 114;
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < KB_COLS; c++) {
            int x = kx0 + c * (kw + gap), y = ky0 + r * (kh + gap);
            int s = u->key_row == r && u->key_col == c;
            dr_round(x, y, kw, kh, 6, s ? edge : CARD, s ? 0.9f : 0.9f);
            char ch[2] = { KB_KEYS[r][c], 0 };
            dr_text_c(x + kw / 2, y + 6, ch, 2, s ? INK : WHITE, 1.f);
        }
    static const char *BIG[3] = { "SPACE", "DELETE", "DONE" };
    static const int SPAN[3][2] = { { 0, 4 }, { 4, 3 }, { 7, 3 } };
    for (int g = 0; g < 3; g++) {
        int x = kx0 + SPAN[g][0] * (kw + gap), w = SPAN[g][1] * (kw + gap) - gap, y = ky0 + 4 * (kh + gap);
        int s = u->key_row == 4 && kb_group(u->key_col) == g;
        Col c = g == 2 ? col(120, 220, 200) : edge;
        dr_round(x, y, w, kh, 6, s ? c : CARD, 0.9f);
        dr_text_c(x + w / 2, y + 9, BIG[g], 1, s ? INK : (g == 2 ? c : WHITE), 1.f);
    }
    dr_text_c(SCR_W / 2, 326, "A TYPE   B DELETE   START DONE   Y CANCEL", 1, DIM, 1.f);
}

static void help(const UiState *u)
{
    panel(20, 12, SCR_W - 40, 360, col(200, 190, 255));
    static const char *L[][2] = {
        { G_LEFT " " G_RIGHT, "CHOOSE A SLOT IN THE CHAIN" },
        { "A", "SLOT MENU: SETTINGS / CHANGE / MOVE / ON-OFF / REMOVE" },
        { "B", "EFFECT ON / OFF (TAILS RING OUT)" },
        { G_DOWN, "ADJUST ITS SETTINGS" },
        { "X", "TAP TEMPO, OR THE EFFECT'S ACTION (FREEZE)" },
        { "IN SETTINGS", G_UP G_DOWN " SETTING  " G_LEFT G_RIGHT " TURN  Y RESET  B BACK" },
        { "MOVING", G_LEFT G_RIGHT " CARRY  A DROP  B PUT BACK" },
        { "L2 / R2", "INPUT TRIM" },
        { "START", "MUTE / UNMUTE" },
        { "SEL + L1/R1", "PREVIOUS / NEXT PATCH" },
        { "SEL + X", "PATCHES: LOAD, SAVE + NAME, SURPRISE ME" },
        { "SEL + A", "SAVE OVER THIS PATCH (TWICE)" },
        { "SEL + L2/R2", "OUTPUT LEVEL" },
        { "SEL + B", "INPUT: AUTO/STEREO/LEFT/RIGHT/MONO" },
        { "SEL + Y", "OUTPUT: ADAPTER / BRICK" },
        { "SEL + " G_UP " " G_DOWN, "SCREEN BRIGHTNESS" },
        { "SEL + START", "QUIT" },
    };
    int n = (int)(sizeof(L) / sizeof(L[0]));
    for (int i = 0; i < n; i++) {
        dr_text(40, 24 + i * 15, L[i][0], 1, col(200, 190, 255), 1.f);
        dr_text(168, 24 + i * 15, L[i][1], 1, SOFT, 1.f);
    }
    /* what Nimbus is connected to */
    int y = 24 + n * 15 + 6;
    dr_hline(40, SCR_W - 40, y - 4, DIM, 0.5f);
    char buf[96];
    snprintf(buf, sizeof(buf), "%.48s", u->a.in_ok ? u->a.in_name : "NOT FOUND");
    dr_text(40, y + 2, "INPUT", 1, DIM, 1.f);
    dr_text(100, y + 2, buf, 1, SOFT, 1.f);
    snprintf(buf, sizeof(buf), "%s  %.40s", u->a.out_ok ? u->a.out_label : "-", u->a.out_ok ? u->a.out_name : "NOT FOUND");
    dr_text(40, y + 16, "OUTPUT", 1, DIM, 1.f);
    dr_text(100, y + 16, buf, 1, SOFT, 1.f);
    OutChoice o[MAX_OUTS];
    int no = audio_outputs(o, MAX_OUTS);
    char all[160] = "";
    for (int i = 0; i < no; i++) {
        char one[48];
        snprintf(one, sizeof(one), "%s%s", i ? "  /  " : "", o[i].label);
        strncat(all, one, sizeof(all) - strlen(all) - 1);
    }
    snprintf(buf, sizeof(buf), "FOUND: %.60s   DRIVER %s", all, u->a.driver);
    dr_text(40, y + 30, buf, 1, DIM, 1.f);
}

/* ---------- frame ---------- */

static float fall(float shown, float now, float dt, float rate)
{
    if (now > shown) return now;
    float v = shown * expf(-dt * rate);
    return v < now ? now : v;
}

void screen_draw(uint32_t *fb, const UiState *u)
{
    dr_target(fb);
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

    draw_background(fb, u->t);
    header(u);
    thread_and_tiles(u);
    card(u);
    footer(u);
    if (u->mode == M_MENU) slot_menu(u);
    if (u->mode == M_PICKER) picker(u);
    else if (u->mode == M_PATCHES) patch_list(u);
    else if (u->mode == M_NAME) naming(u);
    else if (u->help) help(u);

    static const float BRIGHT[5] = { 0.75f, 0.9f, 1.f, 1.2f, 1.4f };
    dr_brightness(BRIGHT[u->brightness < 0 ? 0 : u->brightness > 4 ? 4 : u->brightness]);
}
