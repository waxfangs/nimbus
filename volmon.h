/* SKIFF - watches the system volume, so a volume cue can pop up when the
 * Brick's volume buttons are pressed (Knulli handles those buttons itself,
 * so SKIFF never sees the presses, only the volume changing). */
#ifndef SKIFF_VOLMON_H
#define SKIFF_VOLMON_H

void volmon_start(void);
/* Returns 1 once for each change seen since the last call, with the new
 * volume (0-100) and whether it is muted. */
int  volmon_changed(int *pct, int *muted);
void volmon_stop(void);

#endif
