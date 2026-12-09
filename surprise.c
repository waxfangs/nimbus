/* SKIFF - Surprise me: a random but musical chain.
 * Effects are picked by role and placed in a sensible order (shape the sound,
 * then movement, then a delay, then a reverb last). Settings start from each
 * effect's own musical defaults and wander from there, never to extremes.
 * The result is measured offline and levelled like the presets. */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "surprise.h"
#include "dsp.h"

static const char *const SHAPE[] = {
    "swell", "compressor", "warmth", "tape_age", "vinyl", "radio", "bitcrush", "sub_octave",
    "harmony", "choir", "resonator", "ring_mod", "vowel", "drift", "envelope", "stutter",
    "grain_cloud", "spectral_blur", "vactrol", "comb", "sample_hold", "fuzz", "ocean", "soften",
    "memory", "whale", "prism", "stretch", "drone_bed",
    "underwater", "horizon", "seasons", "arpeggio", "shadow", "sympathy", "reply", "shepard",
};
static const char *const MOVE[] = { "chorus", "tide", "phaser", "tremolo", "flanger", "vibrato", "rotary", "doppler",
                                     "orbit", "ensemble", "freq_shift", "throb", "breath",
                                     "split_trem", "slicer", "pendulum" };
static const char *const ECHO[] = { "tape_echo", "reverse", "ping_pong", "blur_echo", "multi_tap", "pitch_echo", "dub_echo", "duck_echo",
                                    "cascade", "layers" };
static const char *const VERB[] = { "hall", "shimmer", "plate", "bloom", "spring", "infinite", "cathedral", "cloud_verb", "ghost", "dark", "crystals" };
#define COUNT(a) (int)(sizeof(a) / sizeof(a[0]))

static const char *const ADJ[] = {
    "QUIET", "VELVET", "HOLLOW", "DISTANT", "AMBER", "PALE", "SLOW", "SILVER", "DROWSY", "MISTY",
    "GENTLE", "LOST", "WARM", "FADED", "DEEP", "GLASS", "SUNKEN", "LUNAR", "PAPER", "ASH",
};
static const char *const NOUN[] = {
    "HARBOR", "STATIC", "TIDES", "LANTERN", "ORCHARD", "SIGNAL", "CHAPEL", "MOTH", "RIVER", "ATTIC",
    "DUNES", "COMET", "GARDEN", "CANYON", "WINDOW", "HALO", "FOREST", "ECHOES", "SNOW", "SHORE",
};

static float rf(Rng *r) { return rng_f(r); }

static void set_fx(SlotSpec *s, const char *key, Rng *r)
{
    memset(s, 0, sizeof(*s));
    s->def = fx_find(key);
    if (!s->def) return;
    s->on = 1;
    for (int p = 0; p < s->def->nparams; p++) {
        const ParamDef *pd = &s->def->p[p];
        float k = fx_param_default_knob(pd);
        if (fx_param_is_discrete(pd)) {
            k = pd->nlabels > 1 ? (float)(int)(rf(r) * pd->nlabels) / (float)(pd->nlabels - 1) : 0.f;
            /* keep the default some of the time: it is usually the most musical choice */
            if (rf(r) < 0.4f) k = fx_param_default_knob(pd);
        } else if (!strcmp(pd->name, "MIX")) {
            k = fx_param_knob(pd, 0.25f + 0.25f * rf(r));
        } else if (!strcmp(pd->name, "FEEDBACK")) {
            k = fx_param_knob(pd, 0.2f + 0.4f * rf(r));
        } else if (!strcmp(pd->name, "DRY") || !strcmp(pd->name, "LEVEL") || !strcmp(pd->name, "MAKEUP")
                   || (!strcmp(pd->name, "DEPTH") && !strcmp(key, "swell"))) {
            /* keep as is */
        } else {
            k += (rf(r) - 0.5f) * 0.5f;   /* wander up to a quarter of the way either side */
        }
        s->knob[p] = clampf(k, 0.05f, 0.95f);
    }
}

static float weight(const SlotSpec *s, int n)
{
    float w = 0;
    for (int i = 0; i < n; i++) if (s[i].def) w += s[i].def->load;
    return w;
}

/* how much louder the chain makes a soft synth chord, in dB */
float surprise_measure_db(const SlotSpec spec[NSLOTS], float sr)
{
    void *st[NSLOTS] = { 0 };
    float v[NSLOTS][FX_MAXP];
    for (int i = 0; i < NSLOTS; i++) {
        if (!spec[i].def || !spec[i].on) continue;
        st[i] = spec[i].def->create(sr);
        for (int p = 0; p < spec[i].def->nparams; p++) v[i][p] = fx_param_value(&spec[i].def->p[p], spec[i].knob[p]);
    }
    static const float HZ[4] = { 130.8f, 196.f, 261.6f, 329.6f };
    float ph[4] = { 0 }, l[256], r[256];
    double in = 1e-12, out = 1e-12;
    long n = 0, total = (long)(3.f * sr);
    while (n < total) {
        for (int k = 0; k < 256; k++, n++) {
            float x = 0, t = (float)n / sr;
            for (int j = 0; j < 4; j++) { ph[j] += HZ[j] / sr; if (ph[j] >= 1.f) ph[j] -= 1.f; x += (2.f * ph[j] - 1.f) * 0.06f; }
            x *= fminf(1.f, t * 3.f);
            l[k] = r[k] = x;
            in += (double)(x * x);
        }
        for (int i = 0; i < NSLOTS; i++) if (st[i]) spec[i].def->process(st[i], l, r, 256, v[i]);
        for (int k = 0; k < 256; k++) out += 0.5 * (double)(l[k] * l[k] + r[k] * r[k]);
    }
    for (int i = 0; i < NSLOTS; i++) if (st[i]) spec[i].def->destroy(st[i]);
    return (float)(10.0 * log10(out / in));
}

void surprise_make(SlotSpec spec[NSLOTS], float *level_db, char *name, int name_len, unsigned seed, float sr)
{
    Rng r;
    rng_seed(&r, seed);
    for (int tries = 0; tries < 8; tries++) {
        memset(spec, 0, sizeof(SlotSpec) * NSLOTS);
        /* which roles this chain gets: always a reverb, and at least three effects */
        int shape = rf(&r) < 0.8f, move = rf(&r) < 0.75f, echo = rf(&r) < 0.85f;
        while (shape + move + echo < 2) { if (!echo) echo = 1; else if (!move) move = 1; else shape = 1; }
        int n = 0;
        if (shape) set_fx(&spec[n++], SHAPE[(int)(rf(&r) * COUNT(SHAPE))], &r);
        if (move)  set_fx(&spec[n++], MOVE[(int)(rf(&r) * COUNT(MOVE))], &r);
        if (echo)  set_fx(&spec[n++], ECHO[(int)(rf(&r) * COUNT(ECHO))], &r);
        set_fx(&spec[n++], VERB[(int)(rf(&r) * COUNT(VERB))], &r);
        if (weight(spec, n) <= 2.6f) break;   /* stay well inside the Brick's CPU */
    }
    float db = surprise_measure_db(spec, sr);
    float lv = roundf((5.f - db) * 2.f) / 2.f;   /* match the presets' loudness */
    *level_db = clampf(lv, -12.f, 6.f);
    snprintf(name, (size_t)name_len, "%s %s", ADJ[(int)(rf(&r) * COUNT(ADJ))], NOUN[(int)(rf(&r) * COUNT(NOUN))]);
}
