/* Nimbus - what's on the screen */
#ifndef NIMBUS_SCREEN_H
#define NIMBUS_SCREEN_H
#include <stdint.h>
#include "engine.h"
#include "audio.h"
#include "draw.h"

#define PICK_CLEAR CAT_COUNT   /* the last picker tab: empty the slot */

typedef struct {
    double t;
    float dt;
    int sel_slot, sel_param;
    int moving;                 /* Y held: Left/Right carries the effect */
    int patch, edited;
    const char *patch_name;
    Meters m;
    AudioStatus a;
    float trim_db, level_db;
    int input_mode, muted;
    int brightness;             /* 0..4 */
    const char *toast;
    float toast_a;
    /* overlays */
    int picker, pick_cat, pick_item;
    int patches, patch_sel, patch_confirm;
    int help;
} UiState;

void screen_init(void);
void screen_draw(uint32_t *fb, const UiState *u);
Col  screen_hue(int category);

#endif
