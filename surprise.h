/* Tacklebox - Surprise me: a random but musical chain, levelled like the presets */
#ifndef TACKLEBOX_SURPRISE_H
#define TACKLEBOX_SURPRISE_H
#include <stdio.h>
#include "engine.h"

void  surprise_make(SlotSpec spec[NSLOTS], float *level_db, char *name, int name_len, unsigned seed, float sr);
float surprise_measure_db(const SlotSpec spec[NSLOTS], float sr);

#endif
