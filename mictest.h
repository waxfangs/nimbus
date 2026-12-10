/* SKIFF - MIC TEST: a one-off check of the Brick's built-in microphone.
 * Records about 12 seconds (a moment to settle, 3 s of quiet, 8 s of sound),
 * then writes mictest.wav (exactly what the mic heard) and mictest-report.txt
 * (what the mic delivers: speed, channels, levels, background hiss).
 * Nothing is played back, so there's no feedback. Started by SKIFF MIC TEST. */
#ifndef SKIFF_MICTEST_H
#define SKIFF_MICTEST_H
#include <stdint.h>

/* fb: the 512x384 picture; present: shows it; running: cleared to stop early.
 * Returns 0 when the test finished and the files were written. */
int mictest_run(uint32_t *fb, void (*present)(void), volatile int *running);

#endif
