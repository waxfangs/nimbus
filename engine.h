/* SKIFF - the effect chain: six slots in series, like a row of pedals.
 *
 * Threads: engine_process runs on the audio thread; everything else is called
 * from the main thread. Structural changes (new effect, reorder, patch load)
 * are made click-free by fading, then swapped under the audio lock. */
#ifndef SKIFF_ENGINE_H
#define SKIFF_ENGINE_H
#include "fx.h"

#define NSLOTS 6

typedef struct {
    const FxDef *def;          /* NULL = empty slot */
    int on;
    float knob[FX_MAXP];       /* 0..1 */
} SlotSpec;

enum { INPUT_AUTO, INPUT_STEREO, INPUT_LEFT, INPUT_RIGHT, INPUT_MONO, INPUT_MODES };
extern const char *INPUT_MODE_NAMES[INPUT_MODES];

typedef struct {
    float in_l, in_r, out_l, out_r;   /* peaks since the last call, 0..1+ */
    float slot[NSLOTS];               /* each slot's own sound, for the screen */
    int in_clip, out_clip;
    int input_used;                   /* what AUTO decided: INPUT_STEREO / LEFT / RIGHT */
} Meters;

void engine_init(float sample_rate);
void engine_shutdown(void);
void engine_set_lock(void (*lock)(void), void (*unlock)(void));

/* audio thread: process n frames in place */
void engine_process(float *l, float *r, int n);

/* the chain */
const FxDef *engine_fx(int slot);
int   engine_on(int slot);
void  engine_set_on(int slot, int on);
float engine_knob(int slot, int p);
void  engine_set_knob(int slot, int p, float knob);
int   engine_set_fx(int slot, const FxDef *def);   /* starts at its defaults, switched on */
void  engine_swap(int a, int b);
void  engine_load(const SlotSpec spec[NSLOTS]);
void  engine_get(SlotSpec spec[NSLOTS]);
void  engine_action(int slot);
int   engine_action_active(int slot);
int   engine_ringing(int slot);                    /* switched off but its tail still sounds */

/* levels */
void  engine_set_trim(float db);       /* input, -24..+36 (USB synths send a quiet signal) */
void  engine_set_level(float db);      /* output, -30..+6 */
void  engine_set_patch_level(float db); /* the loaded patch's own level */
void  engine_set_mute(int mute);
void  engine_duck(int down);           /* quick fade to silence and back, for device changes */
int   engine_muted(void);
void  engine_set_input_mode(int mode);
void  engine_meters(Meters *m);
void  engine_scope(float *l, float *r, int n);   /* the last n output samples (n <= 2048), for VIEW */
float engine_weight(void);             /* rough CPU weight of the active chain */

#endif
