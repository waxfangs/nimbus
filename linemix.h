/* Tacklebox - LINE OUT: puts the adapter's own output volume at full, so the
 * level reaching an iPad or recorder is the same every time and Tacklebox's
 * LEVEL (Select + L2/R2) is the only control. The volumes it changed are
 * remembered and put back when you switch to ADAPTER or BRICK again. */
#ifndef TACKLEBOX_LINEMIX_H
#define TACKLEBOX_LINEMIX_H

void line_mix_full(const char *card);   /* card id, as in /proc/asound/cards */
void line_mix_restore(void);

#endif
