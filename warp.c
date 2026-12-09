/* SKIFF - WARP: the right stick as a Kaoss-style pad over the whole sound.
 *
 * TAPE (left/right): every sample goes into a long ring buffer; a read head
 * follows it at a variable speed. Slower than 1 and it falls behind (the
 * sound stretches and drops in pitch, like a tape winding down). Faster than
 * 1 and it would overtake the present, so it hops back a short way and
 * crossfades (the sound rises, with a gentle granular shimmer). Let go and
 * the head speeds up just enough to catch up, then locks to normal again.
 *
 * TEXTURE (up/down): up feeds a diffuser with a little feedback (a soft
 * wash); down closes a resonant lowpass. Centred, both mix out smoothly. */
#include <math.h>
#include <stdio.h>
#include "warp.h"
#include "dsp.h"

#define WN (1 << 19)                 /* about 11 seconds at 48 kHz */

static float sr = 48000.f;
static Delay tl, tr;                 /* the tape */
static double lag, lag_old;          /* how far behind the present each head reads, in samples */
static float fade = 1.f;             /* 0 -> 1: crossfading from the old head to the new one */
static float fade_step, fade_rate;
static float spd = 1.f;              /* tape speed now */
static int ready;

static volatile float tx, ty;        /* targets from the stick */
static float xs, ys, ysw;            /* smoothed; ysw = wash amount (slower release) */
static float kx, ky, kwash_up, kwash_down;

/* the wash */
#define NAP 4
static Allpass apl[NAP], apr[NAP];
static Delay fbl, fbr;
static int fb_len_l, fb_len_r;
static float damp_l, damp_r, damp_k;

/* the dark filter */
static Svf lp_l, lp_r;
static float dark_mix;
static int dark_cnt;

static int ms(float m) { return (int)(m * sr / 1000.f); }

/* ---- the other modes ---- */
static volatile int mode_req;
static int mode, mode_next = -1;
static float act;                      /* how much of the mode's sound is in (0 = dry) */
static float mode_fade = 1.f;          /* 1 = fully the current mode; dips to 0 while switching */
static Svf fl_l, fl_r;                 /* FILTER */
static int fl_cnt;
static unsigned anchor;                /* STUTTER / SCRUB: where in the tape the frozen sound ends */
static double st_ph;                   /* STUTTER: position in the repeat */
static float st_len;
static int engaged;
static Delay dub_l, dub_r;             /* DUB */
static float dub_t, dub_lp_l, dub_lp_r;
static float gr_ph[2];                 /* SCRUB: two overlapping grains */
static float gr_pos[2];
static Rng rng;
static PitchShift ps_l, ps_r, ps_hl, ps_hr;   /* PITCH, and its shimmer */
static float ps_semi;

static const char *MODE_NAME[WARP_MODES] = { "TAPE", "FILTER", "STUTTER", "DUB", "SCRUB", "PITCH" };
const char *warp_mode_name(int m) { return m >= 0 && m < WARP_MODES ? MODE_NAME[m] : ""; }
void warp_set_mode(int m) { if (m >= 0 && m < WARP_MODES) mode_req = m; }
int warp_mode(void) { return mode_req; }

static inline float tape_at(const Delay *d, unsigned pos)   /* an absolute tape position */
{
    return d->buf[pos & d->mask];
}

void warp_init(float rate)
{
    sr = rate;
    ready = delay_init(&tl, WN) && delay_init(&tr, WN);
    static const float LL[NAP] = { 7.23f, 9.60f, 12.77f, 17.77f }, LR[NAP] = { 7.77f, 10.15f, 13.35f, 18.35f };
    for (int i = 0; i < NAP; i++) {
        apl[i].len = ms(LL[i]); apr[i].len = ms(LR[i]);
        ready = ready && delay_init(&apl[i].d, apl[i].len + 4) && delay_init(&apr[i].d, apr[i].len + 4);
    }
    fb_len_l = ms(113.f); fb_len_r = ms(131.f);
    ready = ready && delay_init(&fbl, fb_len_l + 4) && delay_init(&fbr, fb_len_r + 4);
    kx = onepole_coef(1.f / (2.f * 3.14159f * 0.06f), sr);
    ky = onepole_coef(1.f / (2.f * 3.14159f * 0.08f), sr);
    kwash_up = ky;
    kwash_down = onepole_coef(1.f / (2.f * 3.14159f * 0.35f), sr);   /* the wash lets go slowly, so its tail isn't cut */
    damp_k = onepole_coef(3500.f, sr);
    ready = ready && delay_init(&dub_l, (int)(2.f * sr)) && delay_init(&dub_r, (int)(2.f * sr));
    ready = ready && pitch_init(&ps_l, 0.06f * sr) && pitch_init(&ps_r, 0.06f * sr)
                  && pitch_init(&ps_hl, 0.05f * sr) && pitch_init(&ps_hr, 0.05f * sr);
    rng_seed(&rng, 777);
    dub_t = 0.3f * sr;
    fade_step = 1.f / (0.015f * sr);
    fade_rate = fade_step;
    svf_set(&lp_l, 18000.f, 0.f, sr);
    svf_set(&lp_r, 18000.f, 0.f, sr);
}

void warp_set(float x, float y)
{
    tx = clampf(x, -1.f, 1.f);
    ty = clampf(y, -1.f, 1.f);
}

float warp_speed(void) { return spd; }
int warp_busy(void) { return lag > 1.0 || fade < 1.f || ysw > 0.01f || dark_mix > 0.01f || fabsf(xs) > 0.01f || act > 0.01f; }

void warp_readout(char *b, int n)
{
    float x = xs, y = ys;
    switch (mode) {
    case WARP_TAPE: snprintf(b, n, "%.2fX", spd); break;
    case WARP_FILTER: snprintf(b, n, "%s", x < -0.05f ? "LOW" : x > 0.05f ? "HIGH" : "OPEN"); break;
    case WARP_STUTTER: snprintf(b, n, "%dMS", (int)(st_len * 1000.f / sr)); break;
    case WARP_DUB: snprintf(b, n, "%dMS", (int)(dub_t * 1000.f / sr)); break;
    case WARP_SCRUB: snprintf(b, n, "%s", engaged ? "FROZEN" : "-"); break;
    case WARP_PITCH: snprintf(b, n, "%+d", (int)lrintf(ps_semi)); break;
    default: b[0] = 0;
    }
    (void)y;
}

/* del >= 2: Hermite read from the tape */
static inline float tape(const Delay *d, double del)
{
    if (del < 2.0) del = 2.0;
    if (del > (double)(WN - 8)) del = (double)(WN - 8);
    return delay_read_cubic(d, (float)del);
}

void warp_process(float *l, float *r, int n)
{
    if (!ready) return;
    const double jump_up = 0.10 * sr;            /* speeding up: how far back the head hops */
    const double jump_dn = 0.50 * sr;            /* very slow for very long: hop forward this much */
    const double lag_max = (double)WN - 0.6 * sr;
    const double catch_k = 1.0 / (0.30 * sr);    /* letting go: catch up over a few tenths of a second */
    const double fsamp = 0.015 * sr;             /* the crossfade, in samples */
    const double snap = 0.12 * sr;               /* further behind than this when let go: snap back instead */

    if (mode_req != mode && mode_next < 0) mode_next = mode_req;
    for (int i = 0; i < n; i++) {
        /* switching mode: dip the mode's own sound out, switch, bring it back */
        if (mode_next >= 0) {
            mode_fade -= 1.f / (0.03f * sr);
            if (mode_fade <= 0.f) {
                mode_fade = 0.f; mode = mode_next; mode_next = -1;
                lag = 0; fade = 1.f; engaged = 0; act = 0;
            }
        } else if (mode_fade < 1.f) mode_fade += 1.f / (0.03f * sr);
        if (mode != WARP_TAPE) {
            float dl = l[i], dr = r[i];
            xs += (tx - xs) * kx;
            ys += (ty - ys) * ky;
            delay_write(&tl, dl);
            delay_write(&tr, dr);
            float on = (fabsf(xs) > 0.03f || fabsf(ys) > 0.03f) ? 1.f : 0.f;
            act += (on - act) * ky;
            float wl = dl, wr = dr, y01 = 0.5f * (ys + 1.f);
            switch (mode) {
            case WARP_FILTER:
                if (--fl_cnt <= 0) {
                    fl_cnt = 32;
                    float fc = xs < 0.f ? 20000.f * powf(150.f / 20000.f, -xs) : 20.f * powf(6000.f / 20.f, xs);
                    float res = 0.1f + 0.85f * y01;
                    svf_set(&fl_l, fc, res, sr); svf_set(&fl_r, fc, res, sr);
                }
                {
                    float hpl, hpr;
                    float lpl = svf_tick(&fl_l, dl, 0, &hpl), lpr = svf_tick(&fl_r, dr, 0, &hpr);
                    wl = xs < 0.f ? lpl : hpl; wr = xs < 0.f ? lpr : hpr;
                    wl = soft_clip(wl); wr = soft_clip(wr);
                }
                break;
            case WARP_STUTTER: {
                if (on > 0.f && !engaged) { engaged = 1; anchor = (unsigned)tl.w; st_ph = 0; }
                if (on == 0.f && act < 0.001f) engaged = 0;
                float len = 0.5f * powf(0.06f, 0.5f * (xs + 1.f)) * sr;    /* left: long repeats, right: tiny glitches */
                st_len = len;
                float down = ys < 0.f ? -ys : 0.f, chop = ys > 0.f ? ys : 0.f;
                double speed = 1.0 - 0.5 * down;                          /* down: each repeat drops in pitch */
                st_ph += speed;
                if (st_ph >= len) st_ph -= len;
                if (engaged) {
                    unsigned start = anchor - (unsigned)len;
                    float p = (float)st_ph, frac = p - floorf(p);
                    unsigned k = start + (unsigned)p;
                    float a0 = tape_at(&tl, k), a1 = tape_at(&tl, k + 1), b0 = tape_at(&tr, k), b1 = tape_at(&tr, k + 1);
                    float edge = fminf(p, len - p) / fmaxf(1.f, fminf(0.004f * sr, len * 0.25f));
                    float env = fminf(1.f, edge);
                    float duty = 1.f - 0.7f * chop;                          /* up: choppier */
                    if (p > duty * len) env *= fmaxf(0.f, 1.f - (p - duty * len) / (0.003f * sr));
                    wl = (a0 + (a1 - a0) * frac) * env;
                    wr = (b0 + (b1 - b0) * frac) * env;
                }
                break; }
            case WARP_DUB: {
                float tt = 0.06f * powf(0.75f / 0.06f, 0.5f * (xs + 1.f)) * sr;
                dub_t += (tt - dub_t) * 0.0004f;                             /* slides, so moving it warbles like tape */
                float fb = 0.3f + 0.67f * y01;
                float el = delay_read(&dub_l, dub_t), er = delay_read(&dub_r, dub_t * 1.01f);
                dub_lp_l += (el - dub_lp_l) * 0.25f; dub_lp_r += (er - dub_lp_r) * 0.25f;
                float send = on;                                              /* only what comes in while the stick is pushed */
                delay_write(&dub_l, soft_clip(dl * send + dub_lp_r * fb));
                delay_write(&dub_r, soft_clip(dr * send + dub_lp_l * fb));
                l[i] = dl + el * 0.7f * mode_fade;
                r[i] = dr + er * 0.7f * mode_fade;
                continue; }
            case WARP_SCRUB: {
                if (on > 0.f && !engaged) { engaged = 1; anchor = (unsigned)tl.w; gr_ph[0] = 0.f; gr_ph[1] = 0.5f; }
                if (on == 0.f && act < 0.001f) engaged = 0;
                if (engaged) {
                    float back = 0.5f * (1.f - xs) * 3.f * sr + 0.1f * sr;   /* left: further back */
                    float spray = y01 * 0.15f * sr, glen = 0.08f * sr;
                    wl = wr = 0.f;
                    for (int g = 0; g < 2; g++) {
                        gr_ph[g] += 1.f / glen;
                        if (gr_ph[g] >= 1.f) { gr_ph[g] -= 1.f; gr_pos[g] = fmaxf(back + rng_bi(&rng) * spray, glen + 16.f); }
                        float w = 0.5f - 0.5f * cosf(gr_ph[g] * 6.2831853f);
                        unsigned k = anchor - (unsigned)gr_pos[g] + (unsigned)(gr_ph[g] * glen);
                        wl += tape_at(&tl, k) * w;
                        wr += tape_at(&tr, k) * w;
                    }
                }
                break; }
            case WARP_PITCH: {
                float semi = rintf(xs * 12.f);
                ps_semi = semi;
                float ratio = powf(2.f, semi / 12.f);
                float pl = pitch_tick(&ps_l, dl, ratio), pr = pitch_tick(&ps_r, dr, ratio);
                float sh = ys > 0.f ? ys : 0.f;
                float hl = pitch_tick(&ps_hl, pl, 2.f), hr = pitch_tick(&ps_hr, pr, 2.f);
                wl = pl + hl * 0.6f * sh;
                wr = pr + hr * 0.6f * sh;
                if (ys < 0.f) { wl *= 1.f + ys * 0.5f; wr *= 1.f + ys * 0.5f; wl += dl * -ys * 0.5f; wr += dr * -ys * 0.5f; }   /* down: blend the dry back in */
                break; }
            }
            float m = act * mode_fade;
            l[i] = dl + (wl - dl) * m;
            r[i] = dr + (wr - dr) * m;
            continue;
        }
        xs += (tx - xs) * kx;
        ys += (ty - ys) * ky;
        float up = ys > 0.f ? ys : 0.f;
        ysw += (up - ysw) * (up > ysw ? kwash_up : kwash_down);

        delay_write(&tl, l[i]);
        delay_write(&tr, r[i]);

        /* the tape's speed */
        float ax = fabsf(xs);
        double s;
        if (ax < 0.02f && lag > snap && fade >= 1.f) {
            /* let go after a long stretch: snap back to the present with a soft crossfade */
            lag_old = lag; lag = 0.0; fade = 0.f; fade_rate = fade_step * 0.3f;
        }
        if (ax < 0.02f) s = lag > 0.5 ? 1.0 + fmin(lag * catch_k, 0.3) : 1.0;   /* let go: a short catch-up */
        else s = xs < 0.f ? 1.0 + 0.75 * xs : 1.0 + xs;                           /* 0.25x .. 2x */
        if (ax < 0.02f && lag <= 0.5 && fade >= 1.f) lag = 0.0;

        lag += 1.0 - s;
        if (fade < 1.f) {
            lag_old += 1.0 - s;
            if (lag_old < 0.0) lag_old = 0.0;
        }
        /* about to overtake the present: hop back and crossfade */
        if (s > 1.0 && lag < 4.0 + fsamp * (s - 1.0) && fade >= 1.f && ax >= 0.02f) {
            lag_old = lag; lag += jump_up; fade = 0.f; fade_rate = fade_step;
        }
        /* fallen too far behind: hop forward */
        if (lag > lag_max && fade >= 1.f) {
            lag_old = lag; lag -= jump_dn; fade = 0.f; fade_rate = fade_step;
        }
        if (lag < 0.0) lag = 0.0;
        spd = (float)s;

        float a = tape(&tl, 2.0 + lag), b = tape(&tr, 2.0 + lag);
        if (fade < 1.f) {
            float g_new = 0.5f - 0.5f * cosf(fade * 3.14159265f), g_old = 1.f - g_new;   /* sums to 1: no bump in level */
            a = a * g_new + tape(&tl, 2.0 + lag_old) * g_old;
            b = b * g_new + tape(&tr, 2.0 + lag_old) * g_old;
            fade += fade_rate;
            if (fade > 1.f) fade = 1.f;
        }

        /* the wash (cleared once it has gone, so an old tail never comes back) */
        static int wash_dirty;
        if (ysw <= 0.0005f && wash_dirty) {
            for (int k = 0; k < NAP; k++) { delay_clear(&apl[k].d); delay_clear(&apr[k].d); }
            delay_clear(&fbl); delay_clear(&fbr);
            damp_l = damp_r = 0.f;
            wash_dirty = 0;
        }
        if (ysw > 0.0005f) {
            wash_dirty = 1;
            float fbg = 0.42f + 0.38f * ysw;
            damp_l += (delay_tap(&fbl, fb_len_l) - damp_l) * damp_k;
            damp_r += (delay_tap(&fbr, fb_len_r) - damp_r) * damp_k;
            float wl = a + damp_r * fbg, wr = b + damp_l * fbg;   /* crossed feedback: wider */
            for (int k = 0; k < NAP; k++) { wl = allpass_tick(&apl[k], wl, 0.65f); wr = allpass_tick(&apr[k], wr, 0.65f); }
            delay_write(&fbl, wl);
            delay_write(&fbr, wr);
            a = a * (1.f - 0.55f * ysw) + soft_clip(wl * 0.9f) * ysw;
            b = b * (1.f - 0.55f * ysw) + soft_clip(wr * 0.9f) * ysw;
        }

        /* the dark filter */
        float d = ys < 0.f ? -ys : 0.f;
        float want = d > 0.002f ? 1.f : 0.f;
        dark_mix += (want - dark_mix) * ky;
        if (dark_mix > 0.0005f) {
            if (--dark_cnt <= 0) {
                dark_cnt = 32;
                float fc = 18000.f * powf(250.f / 18000.f, d);
                float res = 0.15f + 0.35f * d;
                svf_set(&lp_l, fc, res, sr);
                svf_set(&lp_r, fc, res, sr);
            }
            float fa = svf_tick(&lp_l, a, 0, 0), fb = svf_tick(&lp_r, b, 0, 0);
            a += (fa - a) * dark_mix;
            b += (fb - b) * dark_mix;
        } else {
            lp_l.ic1 = lp_l.ic2 = lp_r.ic1 = lp_r.ic2 = 0.f;
            dark_cnt = 0;
        }

        l[i] = l[i] + (a - l[i]) * mode_fade;
        r[i] = r[i] + (b - r[i]) * mode_fade;
    }
}
