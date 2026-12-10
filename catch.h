/* SKIFF - CATCH: record a sound with the Brick's built-in mic and play it back.
 * Stage 2 of CATCH (capture). Later stages add trimming, the effect chain and saving.
 *
 * While CATCH is open it owns the output: SKIFF's rack is faded out, the live
 * input is let go (it may be the same mic) and nothing plays while recording,
 * so there's no feedback. The mic is opened the way the MIC TEST found works on
 * the stock TrimUI system (16-bit, blocks of 1024) when SKIFF's usual way is refused. */
#ifndef SKIFF_CATCH_H
#define SKIFF_CATCH_H

#define CATCH_MAX_S 60
#define CATCH_PEAKS_PER_S 50           /* the waveform: one peak per 20 ms */
#define CATCH_MAX_PEAKS (CATCH_MAX_S * CATCH_PEAKS_PER_S)

enum { CATCH_READY, CATCH_REC, CATCH_TAKE, CATCH_NOMIC };

void catch_open(float rate);           /* entering CATCH (main thread) */
void catch_close(void);                /* leaving: mic closed, mixer put back */
void catch_poll(double now);           /* main loop, while CATCH is open */

int  catch_state(void);
void catch_record(void);               /* READY or TAKE: start a new take */
void catch_stop(void);                 /* REC: stop and keep it */
void catch_play_toggle(void);
int  catch_playing(void);
int  catch_just_filled(void);          /* the take reached the 60 s limit (asked once) */

float catch_level(void);               /* the mic right now, 0..1 peak */
float catch_rec_seconds(void);
float catch_take_seconds(void);
float catch_play_pos(void);            /* 0..1 through the take */
const float *catch_peaks(int *n);      /* the take's (or recording's) waveform */
const char *catch_mic_error(void);
const char *catch_mic_note(void);      /* which mic / which side, for the screen */

/* the level: 0..max; above boost_from it's the digital boost. -1: no control (or the adapter) */
int  catch_gain(int *max, int *boost_from);
void catch_gain_step(int dir);

/* the input: the Brick's own mic or the adapter's mic jack */
int  catch_adapter_present(void);
int  catch_input_adapter(void);
int  catch_switch_input(void);         /* 1 switched, -1 no adapter, 0 not now (recording) */

/* each take is made louder so its loudest moment is just under full */
float catch_take_raised(void);         /* dB */
int   catch_just_kept(float *db);      /* a new take was kept (asked once) */

/* audio thread: 1 while CATCH owns the output; fills l/r with the take or silence */
int  catch_active(void);
void catch_fill(float *l, float *r, int n);

#endif
