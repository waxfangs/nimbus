/* RACK - WARP: the right stick as a Kaoss-style pad over the whole sound.
 *
 * Left/right is tape speed. Left slows the sound down like a tape winding
 * down (lower, stretched); right speeds it up (higher). Let go and it glides
 * back, like a tape catching up. Up smears the sound into a wash; down closes
 * a dark filter. Centred, it is clean.
 *
 * warp_set is called from the main thread; warp_process on the audio thread. */
#ifndef RACK_WARP_H
#define RACK_WARP_H

void  warp_init(float sample_rate);
void  warp_set(float x, float y);            /* -1..1 each; 0,0 = clean */
void  warp_process(float *l, float *r, int n);
float warp_speed(void);                      /* the tape speed right now, for the screen (1 = normal) */
int   warp_busy(void);                       /* still doing something (gliding back, a tail ringing) */

#endif
