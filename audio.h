/* Nimbus - sound in and out through SDL.
 * The capture device fills a small ring buffer; the playback callback takes from
 * it, runs the effect chain and plays the result. Devices are re-tried if they
 * are missing or unplugged, so the adapter can be connected after launch. */
#ifndef NIMBUS_AUDIO_H
#define NIMBUS_AUDIO_H

typedef struct {
    int rate;               /* 48000 */
    int frames;             /* buffer size, 128..2048 */
    char in_dev[96];        /* "auto", "none" or part of a device name */
    char out_dev[96];       /* "auto", "default" or part of a device name */
} AudioConfig;

typedef struct {
    int in_ok, out_ok;
    char in_name[64], out_name[64];
    int rate, frames;
    float load;             /* 0..1 of the time available per buffer */
    unsigned dropouts;
    float latency_ms;       /* rough estimate, in to out */
} AudioStatus;

void audio_start(const AudioConfig *cfg);   /* after SDL_Init(SDL_INIT_AUDIO) */
void audio_poll(double now);                /* main loop: re-open missing devices */
void audio_device_event(int added, int iscapture, unsigned id);
void audio_stop(void);
void audio_status(AudioStatus *s);
void audio_lock(void);
void audio_unlock(void);

#endif
