/* RACK - VIEW: a video-synth tab to watch while you play.
 * Twelve styles drawn from the sound coming out of RACK, through a shared
 * analog-video finish. Made to be calm: nothing flashes, every change of
 * brightness is slowed down region by region (see view.c), patterns are soft
 * and slow, and there are no big areas of saturated red. */
#ifndef RACK_VIEW_H
#define RACK_VIEW_H
#include <stdint.h>

#define VIEW_STYLES 12
#define VIEW_PALETTES 4
extern const char *const VIEW_STYLE_NAMES[VIEW_STYLES];
extern const char *const VIEW_PALETTE_NAMES[VIEW_PALETTES];

typedef struct {
    double t;                  /* seconds since launch */
    int style, palette, drift;
    float bar;                 /* 0..1: how visible the info bar is */
    const char *patch;         /* "05 ENDLESS" */
    int muted, brightness;
    const char *toast;
    float toast_a;
} ViewUi;

void view_init(void);
void view_set_rate(float hz);   /* the sound's sample rate, for following notes */
/* the latest output (n samples per side, up to 1024), once per frame */
void view_feed(const float *l, const float *r, int n, float dt);
void view_draw(uint32_t *fb, const ViewUi *u);

/* for the tests: how much the brightness of any part of the screen changed
 * in the last frame, after the safety limit (0..1, linear light) */
float view_last_max_change(void);

#endif
