/* SKIFF - how an effect describes itself.
 *
 * Adding a new effect:
 *   1. write create/destroy/process (and optionally reset/action/bypass/active)
 *   2. fill in an FxDef with its parameters
 *   3. list it in fx_registry.c
 * The chain, screen, patches and tap tempo all work from the FxDef alone. */
#ifndef SKIFF_FX_H
#define SKIFF_FX_H

#include <stdio.h>

#define FX_MAXP 6

enum { CAT_REVERB, CAT_DELAY, CAT_MOD, CAT_FILTER, CAT_TEXTURE, CAT_DYNAMICS, CAT_STRANGE, CAT_COUNT };
#define CAT_FAVS (-1)      /* not a kind of effect: the modules you've starred, for the catalogue */
extern const char *CAT_NAMES[CAT_COUNT];

enum { CURVE_LIN, CURVE_EXP };
enum { UNIT_PCT, UNIT_MS, UNIT_SEC, UNIT_HZ, UNIT_CENTS, UNIT_DB, UNIT_INT, UNIT_RATIO, UNIT_PER_SEC, UNIT_LABEL, UNIT_PER_MIN, UNIT_SEMI, UNIT_TIMES, UNIT_MIN };

typedef struct {
    const char *name;     /* shown on screen, upper case, <= 9 chars */
    float min, max;       /* real range (for UNIT_PCT: 0..1 shown as 0..100%) */
    float def;            /* default in real units (label index for UNIT_LABEL) */
    int curve;
    int unit;
    const char *const *labels;   /* UNIT_LABEL only */
    int nlabels;
} ParamDef;

typedef struct FxDef {
    const char *key;      /* stable id stored in patches - never rename */
    const char *name;     /* screen name, <= 10 chars */
    const char *about;    /* one line, <= 44 chars */
    int category;
    int nparams;
    ParamDef p[FX_MAXP];
    int has_tail;         /* keeps ringing out after being switched off (trails) */
    int tap_param;        /* which parameter X (tap tempo) sets, or -1 */
    const char *action;   /* what X does for this effect ("FREEZE"), or NULL */
    float load;           /* rough CPU weight, 1.0 = a big reverb */

    void *(*create)(float sr);
    void  (*destroy)(void *st);
    /* In-place stereo processing. v[] holds the current real parameter values
     * (smoothed by the chain, already mapped through min/max/curve). n <= 256. */
    void  (*process)(void *st, float *l, float *r, int n, const float *v);
    void  (*reset)(void *st);          /* clear all sound (optional) */
    void  (*act)(void *st);            /* the X action, audio thread (optional) */
    void  (*bypass)(void *st);         /* switched off, audio thread (optional) */
    int   (*active)(void *st);         /* action state for the screen (optional) */
} FxDef;

/* registry */
int           fx_count(void);
const FxDef  *fx_get(int i);
const FxDef  *fx_find(const char *key);
int           fx_index(const FxDef *d);
int           fx_in_category(int cat, const FxDef **out, int max);   /* CAT_FAVS gives your favourites */

/* favourites: modules you've starred in the catalogue */
int           fx_is_fav(const FxDef *d);
int           fx_toggle_fav(const FxDef *d);                  /* returns 1 if it is now a favourite */
void          fx_favs_write(FILE *f);                         /* "favs key key ..." */
void          fx_favs_read(const char *keys);                 /* the part after "favs " */

/* parameter helpers: knob is 0..1 */
float fx_param_value(const ParamDef *p, float knob);
float fx_param_knob(const ParamDef *p, float value);
float fx_param_default_knob(const ParamDef *p);
float fx_param_step(const ParamDef *p);               /* one press of L1/R1 */
int   fx_param_is_discrete(const ParamDef *p);
void  fx_param_format(const ParamDef *p, float knob, char *out, int n);

#endif
