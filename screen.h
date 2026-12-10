/* SKIFF - what's on the screen */
#ifndef SKIFF_SCREEN_H
#define SKIFF_SCREEN_H
#include <stdint.h>
#include "engine.h"
#include "audio.h"
#include "draw.h"

enum { M_CHAIN, M_MENU, M_SETTINGS, M_MOVE, M_PICKER, M_PATCHES, M_NAME, M_VIEW, M_CATCH };
enum { MENU_SETTINGS, MENU_CHANGE, MENU_MOVE, MENU_ONOFF, MENU_REMOVE, MENU_COUNT };

typedef struct {
    double t;
    float dt;
    int mode;                   /* M_CHAIN ... */
    int sel_slot, sel_param;
    int menu_sel, remove_confirm;
    int patch, edited, scratch;  /* scratch: an unsaved Surprise chain */
    const char *patch_name;
    int battery, charging;       /* battery -1 = unknown */
    Meters m;
    AudioStatus a;
    float trim_db, level_db;
    int input_mode, muted;
    int brightness;             /* 0..4 */
    const char *toast;
    float toast_a;
    /* overlays */
    int pick_cat, pick_item;
    int patch_sel;
    /* naming keyboard */
    const char *name_text, *name_title;
    int key_row, key_col;
    int help;
    int line_out;           /* LINE OUT: the adapter at full level, for an iPad or recorder */
    int is_pi;              /* running on the Raspberry Pi box */
    float temp_c;           /* its chip, -1 unknown */
    int low_power, slowed;  /* the supply can't keep up / the chip is holding back */
    int sticks;             /* the pad has sticks (Brick Pro, Xbox): the guide mentions WARP */
    int stock;              /* the stock TrimUI system: the picker's L1/R1 change the kind */
} UiState;

/* CATCH's screen */
typedef struct {
    double t;
    int state;              /* CATCH_READY ... */
    float level;            /* the mic right now, 0..1 */
    float rec_s, take_s, play_pos;
    int playing;
    int gain, gain_max;     /* gain -1: no control (or the adapter) */
    int boost_from;         /* above this the level is the digital boost */
    int adapter, adapter_present;   /* recording from the adapter's mic jack / one is plugged in */
    float raised_db;        /* how much the take was made louder */
    const float *peaks;
    int npeaks;
    const char *error, *note;
    const char *toast;
    float toast_a;
    int brightness;
} CatchUi;

/* the naming keyboard: four rows of letters, then SPACE / DELETE / DONE */
#define KB_ROWS 5
#define KB_COLS 10
static const char KB_KEYS[4][KB_COLS + 1] = { "ABCDEFGHIJ", "KLMNOPQRST", "UVWXYZ-'&.", "0123456789" };
static inline int kb_group(int col) { return col < 4 ? 0 : col < 7 ? 1 : 2; }   /* bottom row */

void screen_init(void);
void screen_draw(uint32_t *fb, const UiState *u);
/* the volume cue that pops up when the Brick's volume buttons are used; a = 0..1 */
void screen_volume(uint32_t *fb, int pct, int muted, float a);
/* the loading screen: t = seconds since launch, status = what it is doing */
void screen_splash(uint32_t *fb, double t, const char *status, int brightness);
Col  screen_hue(int category);
/* WARP's XY pad (top right): x,y -1..1, the tape speed, held = latched; a = 0..1 */
void screen_warp(uint32_t *fb, float x, float y, const char *mode, const char *readout, const char *tag, float a);
/* the button setup for a pad SKIFF doesn't know: skip_in > 0 shows the countdown for an optional step */
void screen_catch(uint32_t *fb, const CatchUi *c);
/* the tabs along the bottom: 0 CATCH, 1 RACK, 2 VISUAL; a = 0..1 */
void screen_tabs(uint32_t *fb, int which, float a);
void screen_learn(uint32_t *fb, const char *prompt, int step, int total, int skip_in, const char *note);

#endif
