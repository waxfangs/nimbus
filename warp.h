/* SKIFF - WARP: the right stick as a Kaoss-style pad over the whole sound.
 *
 * Left/right is tape speed. Left slows the sound down like a tape winding
 * down (lower, stretched); right speeds it up (higher). Let go and it glides
 * back, like a tape catching up. Up smears the sound into a wash; down closes
 * a dark filter. Centred, it is clean.
 *
 * warp_set is called from the main thread; warp_process on the audio thread. */
#ifndef SKIFF_WARP_H
#define SKIFF_WARP_H

void  warp_init(float sample_rate);
void  warp_set(float x, float y);            /* -1..1 each; 0,0 = clean */
void  warp_process(float *l, float *r, int n);
float warp_speed(void);                      /* the tape speed right now, for the screen (1 = normal) */
int   warp_busy(void);                       /* still doing something (gliding back, a tail ringing) */

/* Modes, like a Kaoss pad's programs. Each uses the stick its own way. */
enum { WARP_TAPE, WARP_FILTER, WARP_STUTTER, WARP_DUB, WARP_SCRUB, WARP_PITCH, WARP_MODES };
void  warp_set_mode(int m);
int   warp_mode(void);
const char *warp_mode_name(int m);
void  warp_readout(char *buf, int n);        /* what it's doing now, for the little pad */

#endif
