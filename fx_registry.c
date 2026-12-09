/* SKIFF - the list of effects, and parameter mapping/formatting */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "fx.h"

const char *CAT_NAMES[CAT_COUNT] = { "REVERB", "DELAY", "MODULATION", "FILTER", "TEXTURE", "DYNAMICS", "STRANGE" };

extern const FxDef FX_HALL, FX_SHIMMER;
extern const FxDef FX_TAPE_ECHO, FX_REVERSE;
extern const FxDef FX_CHORUS, FX_TIDE;
extern const FxDef FX_DRIFT;
extern const FxDef FX_TAPE_AGE;
extern const FxDef FX_FREEZE, FX_RESONATOR;
/* batch 1 */
extern const FxDef FX_PLATE, FX_PING_PONG, FX_BLUR_ECHO, FX_PHASER, FX_TREMOLO, FX_VOWEL,
                   FX_BITCRUSH, FX_VINYL, FX_SWELL, FX_GRAIN_CLOUD, FX_RING_MOD;
/* batch 2 */
extern const FxDef FX_BLOOM, FX_SPRING, FX_MULTI_TAP, FX_PITCH_ECHO, FX_FLANGER, FX_VIBRATO,
                   FX_ENVELOPE, FX_RADIO, FX_COMPRESSOR, FX_SPECTRAL_BLUR, FX_DOPPLER;
/* batch 3 */
extern const FxDef FX_INFINITE, FX_TILT, FX_CUT, FX_WARMTH, FX_ROTARY, FX_STUTTER, FX_HARMONY,
                   FX_SUB_OCTAVE, FX_CHOIR;
extern const FxDef FX_GATE;
/* batch 4 */
extern const FxDef FX_CATHEDRAL, FX_CLOUD, FX_GHOST, FX_DUB_ECHO, FX_DUCK_ECHO, FX_ORBIT, FX_ENSEMBLE,
                   FX_FREQ_SHIFT, FX_THROB, FX_VACTROL, FX_COMB, FX_SNH, FX_FUZZ, FX_OCEAN,
                   FX_BREATH, FX_SOFTEN, FX_LIMITER, FX_STRETCH, FX_MEMORY, FX_WHALE, FX_PRISM, FX_DRONE_BED;
/* batch 5 */
extern const FxDef FX_DARK, FX_CRYSTALS, FX_SEASONS, FX_CASCADE, FX_LAYERS, FX_SPLIT_TREM, FX_SLICER, FX_PENDULUM,
                   FX_UNDERWATER, FX_HORIZON, FX_MICRO_LOOP, FX_ARPEGGIO, FX_BRAKE, FX_SHADOW, FX_SYMPATHY,
                   FX_REPLY, FX_SHEPARD;

/* Order here is the order in the effect picker (grouped by category on screen). */
static const FxDef *ALL[] = {
    &FX_HALL, &FX_SHIMMER, &FX_PLATE, &FX_BLOOM, &FX_SPRING, &FX_INFINITE, &FX_CATHEDRAL, &FX_CLOUD, &FX_GHOST,
    &FX_DARK, &FX_CRYSTALS,
    &FX_TAPE_ECHO, &FX_REVERSE, &FX_PING_PONG, &FX_BLUR_ECHO, &FX_MULTI_TAP, &FX_PITCH_ECHO, &FX_DUB_ECHO, &FX_DUCK_ECHO,
    &FX_CASCADE, &FX_LAYERS,
    &FX_CHORUS, &FX_TIDE, &FX_PHASER, &FX_TREMOLO, &FX_FLANGER, &FX_VIBRATO, &FX_ROTARY,
    &FX_ORBIT, &FX_ENSEMBLE, &FX_FREQ_SHIFT, &FX_THROB, &FX_SPLIT_TREM, &FX_SLICER, &FX_PENDULUM,
    &FX_DRIFT, &FX_VOWEL, &FX_ENVELOPE, &FX_TILT, &FX_CUT, &FX_VACTROL, &FX_COMB, &FX_SNH, &FX_UNDERWATER,
    &FX_TAPE_AGE, &FX_BITCRUSH, &FX_VINYL, &FX_RADIO, &FX_WARMTH, &FX_FUZZ, &FX_OCEAN, &FX_HORIZON, &FX_SEASONS,
    &FX_SWELL, &FX_COMPRESSOR, &FX_GATE, &FX_BREATH, &FX_SOFTEN, &FX_LIMITER,
    &FX_FREEZE, &FX_RESONATOR, &FX_GRAIN_CLOUD, &FX_RING_MOD, &FX_SPECTRAL_BLUR, &FX_DOPPLER,
    &FX_STUTTER, &FX_HARMONY, &FX_SUB_OCTAVE, &FX_CHOIR, &FX_STRETCH, &FX_MEMORY, &FX_WHALE, &FX_PRISM, &FX_DRONE_BED,
    &FX_MICRO_LOOP, &FX_ARPEGGIO, &FX_BRAKE, &FX_SHADOW, &FX_SYMPATHY, &FX_REPLY, &FX_SHEPARD,
};
#define NFX (int)(sizeof(ALL) / sizeof(ALL[0]))

int fx_count(void) { return NFX; }
const FxDef *fx_get(int i) { return i >= 0 && i < NFX ? ALL[i] : NULL; }

const FxDef *fx_find(const char *key)
{
    for (int i = 0; i < NFX; i++) if (!strcmp(ALL[i]->key, key)) return ALL[i];
    return NULL;
}

int fx_index(const FxDef *d)
{
    for (int i = 0; i < NFX; i++) if (ALL[i] == d) return i;
    return -1;
}

/* ---------- favourites ---------- */

#define MAX_FAVS 32
static const FxDef *favs[MAX_FAVS];
static int nfavs;

int fx_is_fav(const FxDef *d)
{
    for (int i = 0; i < nfavs; i++) if (favs[i] == d) return 1;
    return 0;
}

int fx_toggle_fav(const FxDef *d)
{
    if (!d) return 0;
    for (int i = 0; i < nfavs; i++)
        if (favs[i] == d) {
            memmove(favs + i, favs + i + 1, sizeof(favs[0]) * (size_t)(nfavs - i - 1));
            nfavs--;
            return 0;
        }
    if (nfavs == MAX_FAVS) return 0;
    favs[nfavs++] = d;   /* in the order you starred them */
    return 1;
}

void fx_favs_write(FILE *f)
{
    if (!nfavs) return;
    fprintf(f, "favs");
    for (int i = 0; i < nfavs; i++) fprintf(f, " %s", favs[i]->key);
    fprintf(f, "\n");
}

void fx_favs_read(const char *keys)
{
    nfavs = 0;
    char k[32];
    int used;
    while (nfavs < MAX_FAVS && sscanf(keys, " %31s%n", k, &used) == 1) {
        const FxDef *d = fx_find(k);
        if (d && !fx_is_fav(d)) favs[nfavs++] = d;
        keys += used;
    }
}

int fx_in_category(int cat, const FxDef **out, int max)
{
    int n = 0;
    if (cat == CAT_FAVS) {
        for (int i = 0; i < nfavs && n < max; i++) out[n++] = favs[i];
        return n;
    }
    for (int i = 0; i < NFX && n < max; i++) if (ALL[i]->category == cat) out[n++] = ALL[i];
    return n;
}

/* ---------- parameters ---------- */

int fx_param_is_discrete(const ParamDef *p) { return p->unit == UNIT_LABEL; }

float fx_param_value(const ParamDef *p, float k)
{
    if (k < 0) k = 0;
    if (k > 1) k = 1;
    if (p->unit == UNIT_LABEL) return floorf(k * (float)(p->nlabels - 1) + 0.5f);
    if (p->curve == CURVE_EXP) return p->min * powf(p->max / p->min, k);
    return p->min + (p->max - p->min) * k;
}

float fx_param_knob(const ParamDef *p, float v)
{
    float k;
    if (p->unit == UNIT_LABEL) k = p->nlabels > 1 ? v / (float)(p->nlabels - 1) : 0;
    else if (p->curve == CURVE_EXP) k = logf(v / p->min) / logf(p->max / p->min);
    else k = (v - p->min) / (p->max - p->min);
    return k < 0 ? 0 : k > 1 ? 1 : k;
}

float fx_param_default_knob(const ParamDef *p) { return fx_param_knob(p, p->def); }

float fx_param_step(const ParamDef *p)
{
    if (p->unit == UNIT_LABEL) return p->nlabels > 1 ? 1.f / (float)(p->nlabels - 1) : 1.f;
    return 0.01f;
}

void fx_param_format(const ParamDef *p, float k, char *out, int n)
{
    float v = fx_param_value(p, k);
    switch (p->unit) {
    case UNIT_PCT:   snprintf(out, n, "%d%%", (int)lrintf(v * 100.f)); break;
    case UNIT_MS:
        if (v < 1000.f) snprintf(out, n, "%d MS", (int)lrintf(v));
        else snprintf(out, n, "%.2f S", v / 1000.f);
        break;
    case UNIT_SEC:
        if (v < 10.f) snprintf(out, n, "%.2f S", v);
        else snprintf(out, n, "%.1f S", v);
        break;
    case UNIT_HZ:
        if (v < 10.f) snprintf(out, n, "%.2f HZ", v);
        else if (v < 1000.f) snprintf(out, n, "%d HZ", (int)lrintf(v));
        else snprintf(out, n, "%.1f KHZ", v / 1000.f);
        break;
    case UNIT_CENTS: snprintf(out, n, "%d CENTS", (int)lrintf(v)); break;
    case UNIT_DB:    snprintf(out, n, "%+.1f DB", v); break;
    case UNIT_INT:   snprintf(out, n, "%d", (int)lrintf(v)); break;
    case UNIT_RATIO: snprintf(out, n, "%.1f:1", v); break;
    case UNIT_PER_SEC: snprintf(out, n, "%d/S", (int)lrintf(v)); break;
    case UNIT_PER_MIN: snprintf(out, n, "%d/MIN", (int)lrintf(v)); break;
    case UNIT_SEMI:  snprintf(out, n, "%d SEMI", (int)lrintf(v)); break;
    case UNIT_TIMES: snprintf(out, n, v < 10.f ? "%.1fX" : "%.0fX", v); break;
    case UNIT_MIN:   snprintf(out, n, "%d MIN", (int)lrintf(v)); break;
    case UNIT_LABEL: {
        int i = (int)v;
        snprintf(out, n, "%s", (i >= 0 && i < p->nlabels) ? p->labels[i] : "?");
        break; }
    default: snprintf(out, n, "%.2f", v);
    }
}
