/* SKIFF - patches */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "patch.h"
#include "dsp.h"

static Patch patches[NPATCHES];
static char file_path[256] = "patches.txt";
static int file_version;   /* which preset set the file was written with */

const Patch *patch_get(int i) { return i >= 0 && i < NPATCHES ? &patches[i] : NULL; }

/* ---------- text format ---------- */

void patch_write_slot(FILE *f, int i, const SlotSpec *s)
{
    if (!s->def) { fprintf(f, "slot%d = empty\n", i + 1); return; }
    fprintf(f, "slot%d = %s %s", i + 1, s->def->key, s->on ? "on" : "off");
    for (int p = 0; p < s->def->nparams; p++) fprintf(f, " %.4f", s->knob[p]);
    fprintf(f, "\n");
}

static void set_defaults(SlotSpec *s)
{
    for (int p = 0; p < FX_MAXP; p++)
        s->knob[p] = s->def && p < s->def->nparams ? fx_param_default_knob(&s->def->p[p]) : 0.f;
}

int patch_parse_slot(const char *line, int *index, SlotSpec *s)
{
    int idx;
    char key[32], onoff[8];
    if (sscanf(line, " slot%d = %31s", &idx, key) != 2 || idx < 1 || idx > NSLOTS) return 0;
    *index = idx - 1;
    memset(s, 0, sizeof(*s));
    if (!strcmp(key, "empty")) return 1;
    s->def = fx_find(key);
    if (!s->def) return 1;   /* an effect this version doesn't know: leave the slot empty */
    set_defaults(s);
    const char *q = strstr(line, key) + strlen(key);
    int used = 0;
    if (sscanf(q, " %7s%n", onoff, &used) == 1) { s->on = !strcmp(onoff, "on"); q += used; }
    for (int p = 0; p < s->def->nparams; p++) {
        float v;
        if (sscanf(q, " %f%n", &v, &used) != 1) break;
        s->knob[p] = v < 0 ? 0 : v > 1 ? 1 : v;
        q += used;
    }
    return 1;
}

static void save_file(void)
{
    char tmp[300];
    snprintf(tmp, sizeof(tmp), "%s.tmp", file_path);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "# SKIFF patches. slotN = effect on/off, then each setting as a knob position 0..1\n");
    fprintf(f, "version %d\n", file_version);
    for (int i = 0; i < NPATCHES; i++) {
        const Patch *p = &patches[i];
        if (!p->used) continue;
        fprintf(f, "\n[%d] %s\n", i + 1, p->name);
        if (p->level_db != 0.f) fprintf(f, "level %.1f\n", p->level_db);
        for (int s = 0; s < NSLOTS; s++) patch_write_slot(f, s, &p->slot[s]);
    }
    fflush(f);
    fclose(f);
    rename(tmp, file_path);   /* never leaves a half-written file behind */
}

static int load_file(void)
{
    FILE *f = fopen(file_path, "r");
    if (!f) return 0;
    char line[256];
    Patch *cur = NULL;
    int any = 0;
    while (fgets(line, sizeof(line), f)) {
        int n, used;
        if (line[0] == '[' && sscanf(line, "[%d]%n", &n, &used) == 1 && n >= 1 && n <= NPATCHES) {
            cur = &patches[n - 1];
            memset(cur, 0, sizeof(*cur));
            cur->used = 1;
            const char *nm = line + used;
            while (*nm == ' ') nm++;
            snprintf(cur->name, PATCH_NAME, "%s", nm);
            cur->name[strcspn(cur->name, "\r\n")] = 0;
            any = 1;
            continue;
        }
        if (!cur && sscanf(line, "version %d", &n) == 1) { file_version = n; continue; }
        float lv;
        if (cur && sscanf(line, "level %f", &lv) == 1) { cur->level_db = clampf(lv, -24.f, 12.f); continue; }
        int idx;
        SlotSpec s;
        if (cur && patch_parse_slot(line, &idx, &s)) cur->slot[idx] = s;
    }
    fclose(f);
    return any;
}

/* ---------- factory patches ----------
 * Two sets live here: the presets from before version 2 (only used to
 * recognise untouched old presets when upgrading) and the current 30. */

/* set a slot from real-world values (as shown on screen), NAN = default */
static void fx(Patch *p, int i, const char *key, int on, float a, float b, float c, float d, float e, float g)
{
    SlotSpec *s = &p->slot[i];
    s->def = fx_find(key);
    if (!s->def) return;
    s->on = on;
    float v[FX_MAXP] = { a, b, c, d, e, g };
    for (int k = 0; k < s->def->nparams; k++)
        s->knob[k] = isnan(v[k]) ? fx_param_default_knob(&s->def->p[k]) : fx_param_knob(&s->def->p[k], v[k]);
}

static Patch *target = patches;   /* where named()/fresh() build presets */

static Patch *named(int i, const char *name)
{
    Patch *p = &target[i];
    memset(p, 0, sizeof(*p));
    p->used = 1;
    snprintf(p->name, PATCH_NAME, "%s", name);
    return p;
}

#define D NAN
static void legacy_factory(void)
{
    Patch *p;
    /* HALL: decay size predelay tone wander mix      SHIMMER: decay shimmer interval tone mix
     * TAPE ECHO: time fb wow tone mix                 REVERSE: time fb tone mix
     * CHORUS: rate depth spread mix                   TIDE: period depth shape pan
     * DRIFT: type cutoff reso drift speed             TAPE AGE: wow flutter drive age hiss
     * FREEZE: grain drift level dry fade              RESONATOR: note octave chord decay tone mix */
    p = named(0, "FIRST LIGHT");
    fx(p, 0, "chorus", 1, 0.3f, 0.45f, 0.8f, 0.4f, D, D);
    fx(p, 1, "tape_echo", 1, 520, 0.45f, 0.3f, 4000, 0.35f, D);
    fx(p, 2, "hall", 1, 8, 0.75f, 40, 5000, 0.4f, 0.45f);

    p = named(1, "GLASS CATHEDRAL");
    fx(p, 0, "tide", 1, 12, 0.35f, 1, 0.3f, D, D);
    fx(p, 1, "shimmer", 1, 18, 0.65f, 0, 7000, 0.55f, D);

    p = named(2, "WORN CASSETTE");
    fx(p, 0, "tape_age", 1, 0.5f, 0.35f, 0.35f, 0.55f, 0.25f, D);
    fx(p, 1, "chorus", 1, 0.2f, 0.4f, 0.7f, 0.35f, D, D);
    fx(p, 2, "hall", 1, 5, 0.6f, 20, 4000, 0.3f, 0.35f);

    p = named(3, "BACKWARDS DREAM");
    fx(p, 0, "reverse", 1, 900, 0.45f, 5000, 0.5f, D, D);
    fx(p, 1, "hall", 1, 12, 0.85f, 60, 5500, 0.5f, 0.45f);

    p = named(4, "ENDLESS");
    fx(p, 0, "freeze", 1, 420, 10, 1.0f, 1.0f, 3.0f, D);
    fx(p, 1, "shimmer", 1, 15, 0.35f, 1, 6000, 0.45f, D);

    p = named(5, "SINGING STRINGS");
    fx(p, 0, "resonator", 1, 2, 1, 0, 6, 3500, 0.55f);
    fx(p, 1, "hall", 1, 9, 0.8f, 30, 5000, 0.4f, 0.4f);

    p = named(6, "UNDERWATER");
    fx(p, 0, "drift", 1, 0, 700, 0.45f, 0.55f, 0.05f, D);
    fx(p, 1, "chorus", 1, 0.15f, 0.7f, 1.0f, 0.5f, D, D);
    fx(p, 2, "hall", 1, 10, 0.8f, 30, 2500, 0.5f, 0.5f);

    p = named(7, "TIDE POOL");
    fx(p, 0, "tide", 1, 6, 0.7f, 0, 0.7f, D, D);
    fx(p, 1, "tape_echo", 1, 750, 0.55f, 0.2f, 3500, 0.4f, D);
    fx(p, 2, "hall", 1, 6, 0.65f, 25, 4500, 0.4f, 0.4f);

    p = named(8, "DUB SPACE");
    fx(p, 0, "drift", 1, 0, 1400, 0.4f, 0.35f, 0.03f, D);
    fx(p, 1, "tape_echo", 1, 380, 0.8f, 0.4f, 2500, 0.45f, D);
    fx(p, 2, "hall", 1, 4, 0.5f, 10, 4000, 0.3f, 0.3f);

    p = named(9, "VAST");
    fx(p, 0, "hall", 1, 30, 1.0f, 80, 6000, 0.6f, 0.6f);
    fx(p, 1, "shimmer", 1, 25, 0.3f, 3, 5000, 0.35f, D);
}

/* Presets added with later effects (before version 2). */
static Patch *fresh(int i, const char *name) { return named(i, name); }
#define FX(...) do { if (p) fx(p, __VA_ARGS__); } while (0)
static void legacy_more(void)
{
    Patch *p;
    /* PLATE: decay predelay tone mix         PING-PONG: time fb tone width mix
     * BLUR ECHO: time fb blur tone mix        PHASER: rate depth fb stages mix
     * TREMOLO: rate depth shape stereo        VOWEL: vowel drift speed reso mix
     * BITCRUSH: bits rate tone mix            VINYL DUST: crackle pops surface wobble warmth
     * SWELL: attack sense depth               GRAINS: size density spread pitch mix
     * RING MOD: freq drift spread mix */
    p = fresh(10, "SLOW BLOOM");
    FX(0, "swell", 1, 2.0f, 0.5f, 1.f, D, D, D);
    FX(1, "chorus", 1, 0.2f, 0.5f, 0.9f, 0.4f, D, D);
    FX(2, "blur_echo", 1, 520, 0.65f, 0.7f, 3500, 0.45f, D);
    FX(3, "plate", 1, 6, 20, 7000, 0.35f, D, D);

    p = fresh(11, "PARTICLES");
    FX(0, "grain_cloud", 1, 220, 18, 1.5f, 0, 0.6f, D);
    FX(1, "hall", 1, 10, 0.85f, 40, 5000, 0.5f, 0.45f);

    p = fresh(12, "OLD RECORD");
    FX(0, "vinyl", 1, 0.45f, 0.2f, 0.2f, 0.3f, 0.55f, D);
    FX(1, "bitcrush", 1, 11, 16000, 7000, 0.25f, D, D);
    FX(2, "plate", 1, 2.5f, 10, 6000, 0.3f, D, D);

    p = fresh(13, "SINGING PHASE");
    FX(0, "vowel", 1, 3, 0.5f, 0.07f, 0.6f, 0.75f, D);
    FX(1, "phaser", 1, 0.08f, 0.8f, 0.5f, 1, 0.5f, D);
    FX(2, "ping_pong", 1, 600, 0.5f, 4500, 1.f, 0.35f, D);
    FX(3, "hall", 1, 8, 0.75f, 30, 5000, 0.4f, 0.4f);

    p = fresh(14, "BELL GARDEN");
    FX(0, "ring_mod", 1, 330, 0.2f, 0.6f, 0.3f, D, D);
    FX(1, "ping_pong", 1, 450, 0.55f, 6000, 1.f, 0.4f, D);
    FX(2, "shimmer", 1, 14, 0.45f, 0, 7000, 0.45f, D);

    p = fresh(15, "OCTAVE SPARKLE");
    FX(0, "grain_cloud", 1, 140, 24, 0.8f, 1, 0.5f, D);
    FX(1, "tremolo", 1, 0.4f, 0.35f, 2, 0.8f, D, D);
    FX(2, "plate", 1, 8, 30, 9000, 0.4f, D, D);

    /* batch 2
     * BLOOM: decay bloom tone mix            SPRING: decay drip tone mix
     * MULTI-TAP: time pattern fb tone mix    PITCH ECHO: time interval fb tone mix
     * FLANGER: rate depth fb mix             VIBRATO: rate depth shape stereo
     * ENVELOPE: type sense range response reso
     * RADIO: tuning drift static warp mix    COMPRESSOR: thresh ratio attack release makeup mix
     * BLUR: blur smear tone mix              DOPPLER: period close path mix */
    p = fresh(16, "SPRING RAIN");
    FX(0, "spring", 1, 2.5f, 0.7f, 3500, 0.4f, D, D);
    FX(1, "multi_tap", 1, 1400, 2, 0.35f, 4500, 0.35f, D);

    p = fresh(17, "GHOST STATION");
    FX(0, "radio", 1, 900, 0.6f, 0.35f, 0.35f, 0.85f, D);
    FX(1, "tape_echo", 1, 600, 0.55f, 0.4f, 3000, 0.35f, D);
    FX(2, "hall", 1, 9, 0.8f, 30, 4000, 0.4f, 0.45f);

    p = fresh(18, "WET PAINT");
    FX(0, "spectral_blur", 1, 4, 0.4f, 5000, 0.55f, D, D);
    FX(1, "bloom", 1, 14, 2.5f, 4500, 0.4f, D, D);

    p = fresh(19, "PASSING TRAIN");
    FX(0, "doppler", 1, 10, 0.7f, 0, 1.f, D, D);
    FX(1, "hall", 1, 6, 0.7f, 20, 5000, 0.3f, 0.35f);

    p = fresh(20, "ASCENSION");
    FX(0, "pitch_echo", 1, 450, 1, 0.6f, 6000, 0.4f, D);
    FX(1, "shimmer", 1, 16, 0.4f, 0, 6500, 0.45f, D);

    p = fresh(21, "JET STREAM");
    FX(0, "flanger", 1, 0.05f, 0.8f, 0.6f, 0.5f, D, D);
    FX(1, "ping_pong", 1, 520, 0.45f, 5000, 1.f, 0.35f, D);
    FX(2, "plate", 1, 5, 20, 8000, 0.35f, D, D);

    p = fresh(22, "SOFT FOCUS");
    FX(0, "compressor", 1, -28, 6, 20, 400, 8, 1.f);
    FX(1, "swell", 1, 1.5f, 0.5f, 1.f, D, D, D);
    FX(2, "vibrato", 1, 0.6f, 0.15f, 1, 0.6f, D, D);
    FX(3, "bloom", 1, 16, 3, 4000, 0.5f, D, D);

    /* batch 3
     * INFINITE: decay size tone mix          TILT EQ: tilt pivot level
     * CUT: low high slope                    WARMTH: drive bias tone level
     * ROTARY: speed ramp depth mix           STUTTER: slice chance repeats mode mix
     * HARMONY: voice a, voice b, detune, mix SUB OCTAVE: sub1 sub2 tone dry
     * CHOIR: vowel voices breath move mix */
    p = fresh(23, "ETERNAL");   /* press X on Infinite to hold the pad */
    FX(0, "chorus", 1, 0.25f, 0.4f, 0.8f, 0.35f, D, D);
    FX(1, "infinite", 1, 25, 0.9f, 4500, 0.45f, D, D);

    p = fresh(24, "GHOST CHOIR");
    FX(0, "choir", 1, 0, 0.6f, 0.3f, 0.35f, 0.7f, D);
    FX(1, "hall", 1, 12, 0.9f, 40, 4500, 0.5f, 0.5f);

    p = fresh(25, "DEEP DRONE");
    FX(0, "sub_octave", 1, 0.6f, 0.25f, 450, 1.f, D, D);
    FX(1, "tape_age", 1, 0.3f, 0.2f, 0.25f, 0.4f, 0.1f, D);
    FX(2, "hall", 1, 14, 0.9f, 30, 3500, 0.5f, 0.4f);

    p = fresh(26, "ORGAN ROOM");
    FX(0, "warmth", 1, 0.45f, 0.35f, 8000, -2, D, D);
    FX(1, "rotary", 1, 0, 1.5f, 0.7f, 1.f, D, D);
    FX(2, "spring", 1, 1.8f, 0.5f, 4000, 0.3f, D, D);

    p = fresh(27, "GLITCH GARDEN");
    FX(0, "stutter", 1, 180, 0.3f, 4, 1, 0.9f, D);
    FX(1, "ping_pong", 1, 360, 0.45f, 5000, 1.f, 0.35f, D);
    FX(2, "plate", 1, 4, 20, 8000, 0.35f, D, D);

    p = fresh(28, "HARMONIC HALO");
    FX(0, "harmony", 1, 6, 7, 8, 0.3f, D, D);
    FX(1, "cut", 1, 120, 9000, 0, D, D, D);
    FX(2, "bloom", 1, 14, 2, 5000, 0.32f, D, D);
}
#undef FX
#undef D

/* ---------- the 30 presets (version 2) ----------
 * Each is a full chain in a sensible order: dynamics and texture first, then
 * filters and modulation, then delays, with the reverb last.
 *
 * HALL: decay size predelay tone wander mix    SHIMMER: decay shimmer interval tone mix
 * PLATE: decay predelay tone mix               BLOOM: decay bloom tone mix
 * SPRING: decay drip tone mix                  INFINITE: decay size tone mix
 * TAPE ECHO: time fb wow tone mix              REVERSE: time fb tone mix
 * PING-PONG: time fb tone width mix            BLUR ECHO: time fb blur tone mix
 * MULTI-TAP: time pattern fb tone mix          PITCH ECHO: time interval fb tone mix
 * CHORUS: rate depth spread mix                TIDE: period depth shape pan
 * PHASER: rate depth fb stages mix             TREMOLO: rate depth shape stereo
 * FLANGER: rate depth fb mix                   VIBRATO: rate depth shape stereo
 * ROTARY: speed ramp depth mix                 DRIFT: type cutoff reso drift speed
 * VOWEL: vowel drift speed reso mix            ENVELOPE: type sense range response reso
 * TILT EQ: tilt pivot level                    CUT: low high slope
 * TAPE AGE: wow flutter drive age hiss         BITCRUSH: bits rate tone mix
 * VINYL: crackle pops surface wobble warmth    RADIO: tuning drift static warp mix
 * WARMTH: drive bias tone level                SWELL: attack sense depth
 * COMPRESSOR: thresh ratio attack release makeup mix
 * FREEZE: grain drift level dry fade           RESONATOR: note octave chord decay tone mix
 * GRAINS: size density spread pitch mix        RING MOD: freq drift spread mix
 * SMEAR: blur spread tone mix                  DOPPLER: period close path mix
 * STUTTER: slice chance repeats mode mix       HARMONY: voice a, voice b, detune, mix
 * SUB OCTAVE: sub1 sub2 tone dry               CHOIR: vowel voices breath move mix */
#define D NAN
#define FX(...) fx(p, __VA_ARGS__)
static void presets(void)
{
    Patch *p;
    p = named(0, "FIRST LIGHT");
    p->level_db = -2.0f;
    FX(0, "swell", 1, 0.8f, 0.5f, 0.6f, D, D, D);
    FX(1, "chorus", 1, 0.3f, 0.45f, 0.8f, 0.4f, D, D);
    FX(2, "tape_echo", 1, 520, 0.45f, 0.3f, 4000, 0.3f, D);
    FX(3, "hall", 1, 8, 0.75f, 40, 5000, 0.4f, 0.4f);

    p = named(1, "GLASS CATHEDRAL");
    p->level_db = 1.5f;
    FX(0, "tide", 1, 12, 0.3f, 1, 0.3f, D, D);
    FX(1, "chorus", 1, 0.2f, 0.35f, 0.9f, 0.3f, D, D);
    FX(2, "shimmer", 1, 18, 0.6f, 0, 7000, 0.5f, D);

    p = named(2, "WORN CASSETTE");
    p->level_db = -3.5f;
    FX(0, "tape_age", 1, 0.5f, 0.35f, 0.35f, 0.55f, 0.2f, D);
    FX(1, "chorus", 1, 0.2f, 0.4f, 0.7f, 0.35f, D, D);
    FX(2, "tape_echo", 1, 380, 0.35f, 0.5f, 3000, 0.25f, D);
    FX(3, "plate", 1, 3, 10, 6000, 0.3f, D, D);

    p = named(3, "BACKWARDS DREAM");
    p->level_db = -1.0f;
    FX(0, "swell", 1, 1.2f, 0.5f, 1.f, D, D, D);
    FX(1, "reverse", 1, 900, 0.45f, 5000, 0.5f, D, D);
    FX(2, "hall", 1, 12, 0.85f, 60, 5500, 0.5f, 0.45f);

    p = named(4, "ENDLESS");   /* X on Freeze catches the sound */
    p->level_db = 1.5f;
    FX(0, "freeze", 1, 420, 10, 1.f, 1.f, 3.f, D);
    FX(1, "chorus", 1, 0.15f, 0.3f, 1.f, 0.3f, D, D);
    FX(2, "shimmer", 1, 15, 0.35f, 1, 6000, 0.4f, D);

    p = named(5, "SINGING STRINGS");
    p->level_db = 0.5f;
    FX(0, "resonator", 1, 2, 1, 0, 6, 3500, 0.5f);
    FX(1, "chorus", 1, 0.2f, 0.3f, 0.8f, 0.3f, D, D);
    FX(2, "hall", 1, 9, 0.8f, 30, 5000, 0.4f, 0.4f);

    p = named(6, "UNDERWATER");
    p->level_db = -6.0f;
    FX(0, "drift", 1, 0, 700, 0.45f, 0.55f, 0.05f, D);
    FX(1, "chorus", 1, 0.15f, 0.7f, 1.f, 0.5f, D, D);
    FX(2, "blur_echo", 1, 600, 0.5f, 0.7f, 2500, 0.35f, D);
    FX(3, "hall", 1, 10, 0.8f, 30, 2500, 0.5f, 0.45f);

    p = named(7, "TIDE POOL");
    p->level_db = 1.5f;
    FX(0, "tide", 1, 6, 0.6f, 0, 0.7f, D, D);
    FX(1, "ping_pong", 1, 750, 0.5f, 3500, 1.f, 0.35f, D);
    FX(2, "hall", 1, 6, 0.65f, 25, 4500, 0.4f, 0.4f);

    p = named(8, "DUB SPACE");
    p->level_db = -2.5f;
    FX(0, "drift", 1, 0, 1400, 0.4f, 0.35f, 0.03f, D);
    FX(1, "tape_echo", 1, 380, 0.78f, 0.4f, 2500, 0.45f, D);
    FX(2, "spring", 1, 2, 0.6f, 3500, 0.3f, D, D);

    p = named(9, "VAST");
    FX(0, "tilt", 1, -3, 800, 0, D, D, D);
    FX(1, "hall", 1, 30, 1.f, 80, 6000, 0.6f, 0.55f);
    FX(2, "shimmer", 1, 25, 0.3f, 3, 5000, 0.3f, D);

    p = named(10, "SLOW BLOOM");
    p->level_db = -5.5f;
    FX(0, "swell", 1, 2.f, 0.5f, 1.f, D, D, D);
    FX(1, "chorus", 1, 0.2f, 0.5f, 0.9f, 0.4f, D, D);
    FX(2, "blur_echo", 1, 520, 0.65f, 0.7f, 3500, 0.4f, D);
    FX(3, "plate", 1, 6, 20, 7000, 0.3f, D, D);

    p = named(11, "PARTICLES");
    p->level_db = 1.0f;
    FX(0, "grain_cloud", 1, 220, 18, 1.5f, 0, 0.55f, D);
    FX(1, "ping_pong", 1, 450, 0.35f, 5000, 1.f, 0.25f, D);
    FX(2, "hall", 1, 10, 0.85f, 40, 5000, 0.5f, 0.4f);

    p = named(12, "OLD RECORD");
    p->level_db = -7.0f;
    FX(0, "vinyl", 1, 0.45f, 0.2f, 0.2f, 0.3f, 0.55f, D);
    FX(1, "warmth", 1, 0.3f, 0.3f, 8000, -1, D, D);
    FX(2, "bitcrush", 1, 11, 16000, 7000, 0.2f, D, D);
    FX(3, "plate", 1, 2.5f, 10, 6000, 0.3f, D, D);

    p = named(13, "SINGING PHASE");
    p->level_db = -6.0f;
    FX(0, "vowel", 1, 3, 0.5f, 0.07f, 0.6f, 0.7f, D);
    FX(1, "phaser", 1, 0.08f, 0.8f, 0.5f, 1, 0.5f, D);
    FX(2, "ping_pong", 1, 600, 0.45f, 4500, 1.f, 0.3f, D);
    FX(3, "hall", 1, 8, 0.75f, 30, 5000, 0.4f, 0.35f);

    p = named(14, "BELL GARDEN");
    p->level_db = 2.0f;
    FX(0, "ring_mod", 1, 330, 0.2f, 0.6f, 0.3f, D, D);
    FX(1, "ping_pong", 1, 450, 0.5f, 6000, 1.f, 0.35f, D);
    FX(2, "shimmer", 1, 14, 0.45f, 0, 7000, 0.4f, D);

    p = named(15, "OCTAVE SPARKLE");
    p->level_db = 3.0f;
    FX(0, "grain_cloud", 1, 140, 24, 0.8f, 1, 0.45f, D);
    FX(1, "tremolo", 1, 0.4f, 0.3f, 2, 0.8f, D, D);
    FX(2, "plate", 1, 8, 30, 9000, 0.35f, D, D);

    p = named(16, "SPRING RAIN");
    p->level_db = -3.5f;
    FX(0, "chorus", 1, 0.3f, 0.3f, 0.8f, 0.25f, D, D);
    FX(1, "spring", 1, 2.5f, 0.7f, 3500, 0.4f, D, D);
    FX(2, "multi_tap", 1, 1400, 2, 0.35f, 4500, 0.3f, D);

    p = named(17, "GHOST STATION");
    p->level_db = -2.5f;
    FX(0, "radio", 1, 900, 0.6f, 0.35f, 0.35f, 0.85f, D);
    FX(1, "tape_echo", 1, 600, 0.5f, 0.4f, 3000, 0.3f, D);
    FX(2, "hall", 1, 9, 0.8f, 30, 4000, 0.4f, 0.4f);

    p = named(18, "WET PAINT");
    p->level_db = -1.0f;
    FX(0, "spectral_blur", 1, 4, 0.4f, 5000, 0.55f, D, D);
    FX(1, "chorus", 1, 0.15f, 0.3f, 1.f, 0.25f, D, D);
    FX(2, "bloom", 1, 14, 2.5f, 4500, 0.38f, D, D);

    p = named(19, "PASSING TRAIN");
    p->level_db = 2.5f;
    FX(0, "doppler", 1, 10, 0.7f, 0, 1.f, D, D);
    FX(1, "tape_age", 1, 0.2f, 0.15f, 0.2f, 0.3f, 0.05f, D);
    FX(2, "hall", 1, 6, 0.7f, 20, 5000, 0.3f, 0.3f);

    p = named(20, "ASCENSION");
    p->level_db = 3.0f;
    FX(0, "swell", 1, 1.f, 0.5f, 1.f, D, D, D);
    FX(1, "pitch_echo", 1, 450, 1, 0.55f, 6000, 0.35f, D);
    FX(2, "shimmer", 1, 16, 0.4f, 0, 6500, 0.4f, D);

    p = named(21, "JET STREAM");
    p->level_db = -2.0f;
    FX(0, "flanger", 1, 0.05f, 0.8f, 0.6f, 0.5f, D, D);
    FX(1, "ping_pong", 1, 520, 0.45f, 5000, 1.f, 0.3f, D);
    FX(2, "plate", 1, 5, 20, 8000, 0.3f, D, D);

    p = named(22, "SOFT FOCUS");
    p->level_db = 4.5f;
    FX(0, "compressor", 1, -28, 6, 20, 400, 8, 1.f);
    FX(1, "swell", 1, 1.5f, 0.5f, 1.f, D, D, D);
    FX(2, "vibrato", 1, 0.6f, 0.15f, 1, 0.6f, D, D);
    FX(3, "bloom", 1, 16, 3, 4000, 0.45f, D, D);

    p = named(23, "ETERNAL");   /* X on Infinite holds the pad */
    p->level_db = -4.5f;
    FX(0, "cut", 1, 60, 14000, 0, D, D, D);
    FX(1, "chorus", 1, 0.25f, 0.4f, 0.8f, 0.35f, D, D);
    FX(2, "infinite", 1, 25, 0.9f, 4500, 0.45f, D, D);

    p = named(24, "GHOST CHOIR");
    p->level_db = -2.0f;
    FX(0, "choir", 1, 0, 0.6f, 0.3f, 0.35f, 0.7f, D);
    FX(1, "tide", 1, 10, 0.25f, 1, 0.3f, D, D);
    FX(2, "hall", 1, 12, 0.9f, 40, 4500, 0.5f, 0.45f);

    p = named(25, "DEEP DRONE");
    p->level_db = -5.0f;
    FX(0, "sub_octave", 1, 0.6f, 0.25f, 450, 1.f, D, D);
    FX(1, "tape_age", 1, 0.3f, 0.2f, 0.25f, 0.4f, 0.1f, D);
    FX(2, "hall", 1, 14, 0.9f, 30, 3500, 0.5f, 0.4f);

    p = named(26, "ORGAN ROOM");
    p->level_db = -3.0f;
    FX(0, "warmth", 1, 0.45f, 0.35f, 8000, -2, D, D);
    FX(1, "rotary", 1, 0, 1.5f, 0.7f, 1.f, D, D);
    FX(2, "spring", 1, 1.8f, 0.5f, 4000, 0.3f, D, D);

    p = named(27, "GLITCH GARDEN");
    p->level_db = 1.5f;
    FX(0, "stutter", 1, 180, 0.3f, 4, 1, 0.9f, D);
    FX(1, "ping_pong", 1, 360, 0.45f, 5000, 1.f, 0.3f, D);
    FX(2, "plate", 1, 4, 20, 8000, 0.3f, D, D);

    p = named(28, "HARMONIC HALO");
    p->level_db = 1.5f;
    FX(0, "harmony", 1, 6, 7, 8, 0.3f, D, D);
    FX(1, "cut", 1, 120, 9000, 0, D, D, D);
    FX(2, "bloom", 1, 14, 2, 5000, 0.32f, D, D);

    p = named(29, "SLOW WAH");
    p->level_db = -3.0f;
    FX(0, "swell", 1, 0.6f, 0.5f, 0.7f, D, D, D);
    FX(1, "envelope", 1, 0, 0.45f, 0.55f, 0.6f, 0.45f, D);
    FX(2, "tape_echo", 1, 420, 0.4f, 0.25f, 3500, 0.3f, D);
    FX(3, "hall", 1, 7, 0.7f, 25, 4500, 0.4f, 0.35f);

    /* ---- version 3: twenty more. 31-40 show off the newer effects ---- */
    p = named(30, "DARK WATER");
    p->level_db = 0.5f;
    FX(0, "underwater", 1, 0.55f, 0.5f, 0.35f, 0.8f, D, D);
    FX(1, "dark", 1, 12, 0.6f, 0.85f, 2200, 0.5f, D);
    FX(2, "layers", 1, 10, 0.8f, 3500, 0.35f, D, D);

    p = named(31, "GLASS GARDEN");
    p->level_db = 1.0f;
    FX(0, "cascade", 1, 420, 0, 0.35f, 6000, 0.4f, D);
    FX(1, "crystals", 1, 10, 260, 0.3f, 7000, 0.45f, D);
    FX(2, "pendulum", 1, 3, 8, 0.7f, 0.3f, D, D);

    p = named(32, "ENDLESS STAIR");
    p->level_db = 4.0f;
    FX(0, "shepard", 1, 20, 0, 0.55f, 5000, 0.55f, D);
    FX(1, "horizon", 1, 0.3f, 0.3f, 0.5f, D, D, D);
    FX(2, "hall", 1, 10, 0.8f, 40, 5000, 0.4f, 0.4f);

    p = named(33, "STRING ROOM");
    p->level_db = 4.5f;
    FX(0, "sympathy", 1, 7, 3000, 60, 0.55f, D, D);
    FX(1, "split_trem", 1, 1800, 0.55f, 700, D, D, D);
    FX(2, "plate", 1, 4, 15, 8000, 0.3f, D, D);

    p = named(34, "DUET");   /* stop playing and it answers */
    p->level_db = 0.0f;
    FX(0, "reply", 1, 0, 1.2f, 3500, 0.8f, D, D);
    FX(1, "tape_echo", 1, 480, 0.4f, 0.3f, 4000, 0.3f, D);
    FX(2, "cloud_verb", 1, 12, 0.7f, 0.5f, 4500, 0.45f, D);

    p = named(35, "FOUR SEASONS");
    p->level_db = 2.0f;
    FX(0, "chorus", 1, 0.2f, 0.35f, 0.9f, 0.3f, D, D);
    FX(1, "pendulum", 1, 3.5f, 10, 0.6f, 0.25f, D, D);
    FX(2, "seasons", 1, 12, 0, 0.75f, 0.55f, D, D);

    p = named(36, "SHADOW PLAY");
    p->level_db = -5.5f;
    FX(0, "shadow", 1, 1, 0, 0.4f, 900, 0.3f, D);
    FX(1, "ensemble", 1, 0.4f, 0.5f, 0.4f, 7000, 0.5f, D);
    FX(2, "bloom", 1, 14, 2.5f, 4500, 0.45f, D, D);

    p = named(37, "MUSIC BOX");
    p->level_db = 0.5f;
    FX(0, "arpeggio", 1, 300, 2, 0.6f, 0.55f, D, D);
    FX(1, "ping_pong", 1, 600, 0.45f, 5000, 1.f, 0.3f, D);
    FX(2, "crystals", 1, 8, 200, 0.25f, 8000, 0.4f, D);

    p = named(38, "TAPE LOOP");   /* X on Micro Loop catches a loop */
    p->level_db = -3.0f;
    FX(0, "micro_loop", 1, 2, 1, 1.f, 1.f, D, D);
    FX(1, "tape_age", 1, 0.45f, 0.3f, 0.3f, 0.5f, 0.15f, D);
    FX(2, "layers", 1, 14, 0.85f, 4000, 0.4f, D, D);
    FX(3, "hall", 1, 8, 0.75f, 30, 4500, 0.4f, 0.35f);

    p = named(39, "SLOW PULSE");
    p->level_db = 3.0f;
    FX(0, "slicer", 1, 300, 0, 40, 0.6f, D, D);
    FX(1, "tape_echo", 1, 600, 0.45f, 0.25f, 3500, 0.3f, D);
    FX(2, "dark", 1, 10, 0.4f, 0.8f, 2600, 0.45f, D);

    /* ---- 41-50: chains that turn into very different things depending on what you feed them ---- */
    p = named(40, "MOTH WINGS");
    p->level_db = -1.0f;
    FX(0, "flanger", 1, 0.05f, 0.6f, 0.4f, 0.35f, D, D);
    FX(1, "freq_shift", 1, 0.3f, 0, 0.2f, 0.3f, D, D);
    FX(2, "cloud_verb", 1, 14, 0.8f, 0.6f, 4000, 0.45f, D);

    p = named(41, "OLD CHAPEL");
    p->level_db = -6.5f;
    FX(0, "choir", 1, 0, 0.5f, 0.25f, 0.3f, 0.4f, D);
    FX(1, "vowel", 1, 0, 0.3f, 0.05f, 0.5f, 0.4f, D);
    FX(2, "cathedral", 1, 18, 80, 2800, 0.5f, 0.45f, D);

    p = named(42, "RUST BELT");
    p->level_db = -7.5f;
    FX(0, "fuzz", 1, 0.35f, 1800, 0.2f, 0.45f, D, D);
    FX(1, "dub_echo", 1, 500, 0.7f, 1000, 0.4f, 0.4f, D);
    FX(2, "spring", 1, 3, 0.6f, 3500, 0.35f, D, D);

    p = named(43, "NIGHT TRAIN");
    p->level_db = 3.0f;
    FX(0, "doppler", 1, 12, 0.5f, 0, 1.f, D, D);
    FX(1, "tape_echo", 1, 650, 0.5f, 0.35f, 3000, 0.35f, D);
    FX(2, "hall", 1, 9, 0.8f, 40, 4000, 0.4f, 0.4f);

    p = named(44, "GLACIER");
    p->level_db = -3.0f;
    FX(0, "sub_octave", 1, 0.5f, 0, 400, 1.f, D, D);
    FX(1, "stretch", 1, 16, 5000, 0.55f, D, D, D);
    FX(2, "infinite", 1, 30, 0.9f, 4000, 0.45f, D, D);

    p = named(45, "BELL TOWER");
    p->level_db = -0.5f;
    FX(0, "ring_mod", 1, 220, 0.3f, 0.6f, 0.35f, D, D);
    FX(1, "comb", 1, 220, 0.85f, 5000, 0.3f, 0.4f, D);
    FX(2, "plate", 1, 6, 30, 7000, 0.35f, D, D);

    p = named(46, "FIREFLIES");
    p->level_db = -2.0f;
    FX(0, "grain_cloud", 1, 120, 20, 1.5f, 0, 0.5f, D);
    FX(1, "pitch_echo", 1, 400, D, 0.4f, 6000, 0.3f, D);
    FX(2, "shimmer", 1, 14, 0.45f, 0, 7000, 0.45f, D);

    p = named(47, "DEEP SEA BED");
    p->level_db = -2.0f;
    FX(0, "drone_bed", 1, 1, 1.f, 20, 1200, 0.45f, D);
    FX(1, "ocean", 1, 0.5f, 0.25f, 10, 1200, 0.5f, D);
    FX(2, "dark", 1, 14, 0.5f, 0.85f, 2000, 0.45f, D);

    p = named(48, "RADIO GHOSTS");
    p->level_db = -4.0f;
    FX(0, "radio", 1, 900, 0.5f, 0.25f, 0.3f, 0.7f, D);
    FX(1, "memory", 1, 6, 3, 30, 0, 3000, 0.45f);
    FX(2, "ghost", 1, 1500, 5, 5000, 0.45f, D, D);

    p = named(49, "SLOW MOTION");
    p->level_db = -1.0f;
    FX(0, "soften", 1, 0.7f, 80, 0.4f, D, D, D);
    FX(1, "whale", 1, 5, 4, 0, 4000, 0.35f, D);
    FX(2, "bloom", 1, 16, 3, 4500, 0.5f, D, D);
}
#undef FX
#undef D

/* ---------- loading, and upgrading older patch files ---------- */

static int moved_to[NPATCHES];
static int moved_count;

int patch_moved(int old) { return old >= 0 && old < NPATCHES ? moved_to[old] : -1; }
int patch_moved_count(void) { return moved_count; }

static int same_patch(const Patch *a, const Patch *b)
{
    return a->used && b->used && !strcmp(a->name, b->name) && patch_same(a, b->slot);
}

void patch_init(const char *path)
{
    if (path) snprintf(file_path, sizeof(file_path), "%s", path);
    memset(patches, 0, sizeof(patches));
    moved_count = 0;
    for (int i = 0; i < NPATCHES; i++) moved_to[i] = -1;
    file_version = 0;

    static Patch fresh_set[NPRESETS];
    memset(fresh_set, 0, sizeof(fresh_set));
    target = fresh_set;
    presets();
    target = patches;

    if (!load_file()) {
        memcpy(patches, fresh_set, sizeof(fresh_set));
        file_version = PRESET_VERSION;
        save_file();
        return;
    }
    if (file_version >= PRESET_VERSION) return;

    /* An older file: presets you never changed are replaced by the new ones;
     * anything you saved yourself in the preset slots (1-30 before, 1-50 now)
     * moves to the first free slot from 51 up, so nothing of yours is lost.
     * In the unlikely case there's no free slot, your patch stays where it is
     * and that one preset is left out. */
    static Patch old_set[NPRESETS];
    memset(old_set, 0, sizeof(old_set));
    if (file_version >= 2) memcpy(old_set, fresh_set, sizeof(Patch) * OLD_PRESETS);   /* the 30 of version 2 are unchanged */
    else {
        target = old_set;
        legacy_factory();
        legacy_more();
        target = patches;
    }
    int keep[NPRESETS] = { 0 };
    for (int i = 0; i < NPRESETS; i++) {
        if (!patches[i].used || (i < OLD_PRESETS && same_patch(&patches[i], &old_set[i]))) continue;
        keep[i] = 1;
        for (int j = NPRESETS; j < NPATCHES; j++)
            if (!patches[j].used) {
                patches[j] = patches[i];
                moved_to[i] = j;
                moved_count++;
                keep[i] = 0;
                break;
            }
    }
    for (int i = 0; i < NPRESETS; i++) if (!keep[i]) patches[i] = fresh_set[i];
    file_version = PRESET_VERSION;
    save_file();
}

void patch_store(int i, const SlotSpec spec[NSLOTS], const char *name, float level_db)
{
    if (i < 0 || i >= NPATCHES) return;
    Patch *p = &patches[i];
    char nm[PATCH_NAME];
    if (name && *name) snprintf(nm, sizeof(nm), "%s", name);
    else patch_auto_name(spec, nm, sizeof(nm));
    memset(p, 0, sizeof(*p));
    p->used = 1;
    snprintf(p->name, PATCH_NAME, "%s", nm);
    memcpy(p->slot, spec, sizeof(p->slot));
    p->level_db = level_db;
    save_file();
}

void patch_rename(int i, const char *name)
{
    if (i < 0 || i >= NPATCHES || !patches[i].used || !name || !*name) return;
    snprintf(patches[i].name, PATCH_NAME, "%s", name);
    save_file();
}

void patch_auto_name(const SlotSpec spec[NSLOTS], char *out, int n)
{
    out[0] = 0;
    int count = 0;
    for (int i = 0; i < NSLOTS && count < 2; i++) {
        if (!spec[i].def) continue;
        if (count) strncat(out, " + ", (size_t)(n - (int)strlen(out) - 1));
        strncat(out, spec[i].def->name, (size_t)(n - (int)strlen(out) - 1));
        count++;
    }
    if (!count) snprintf(out, (size_t)n, "SILENCE");
}

int patch_same(const Patch *p, const SlotSpec spec[NSLOTS])
{
    if (!p || !p->used) return 0;
    for (int i = 0; i < NSLOTS; i++) {
        const SlotSpec *a = &p->slot[i], *b = &spec[i];
        if (a->def != b->def) return 0;
        if (!a->def) continue;
        if (a->on != b->on) return 0;
        for (int k = 0; k < a->def->nparams; k++) if (fabsf(a->knob[k] - b->knob[k]) > 0.0015f) return 0;
    }
    return 1;
}
