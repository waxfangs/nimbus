/* Nimbus - what's on the screen */
#ifndef NIMBUS_SCREEN_H
#define NIMBUS_SCREEN_H
#include <stdint.h>
#include "engine.h"
#include "audio.h"
#include "draw.h"

enum { M_CHAIN, M_MENU, M_SETTINGS, M_MOVE, M_PICKER, M_PATCHES };
enum { MENU_SETTINGS, MENU_CHANGE, MENU_MOVE, MENU_ONOFF, MENU_REMOVE, MENU_COUNT };

typedef struct {
    double t;
    float dt;
    int mode;                   /* M_CHAIN ... */
    int sel_slot, sel_param;
    int menu_sel, remove_confirm;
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
    int pick_cat, pick_item;
    int patch_sel, patch_confirm;
    int help;
} UiState;

void screen_init(void);
void screen_draw(uint32_t *fb, const UiState *u);
Col  screen_hue(int category);

#endif
