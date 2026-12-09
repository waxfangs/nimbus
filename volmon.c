/* SKIFF - the volume watcher. A background thread (never the audio one) asks
 * the system for the volume a few times a second. Knulli may keep the volume
 * the buttons change in PipeWire (wpctl) or on the sound card (amixer), so at
 * first both are watched; once one of them moves, only that one is. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "volmon.h"
#include "log.h"

#define MAXC 24

typedef struct { char name[48]; int pct, mute; } Ctl;

static pthread_t thr;
static volatile int running, started;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int seq, seen_seq, cur_pct, cur_mute;
static int use_wp = 1, use_amix = 1;
static int have_wpctl;

/* PipeWire: "Volume: 0.45" or "Volume: 0.45 [MUTED]" */
static int read_wpctl(int *pct, int *mute)
{
    FILE *p = popen("wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null", "r");
    if (!p) return 0;
    char line[128] = "";
    int ok = 0;
    if (fgets(line, sizeof(line), p)) {
        float v;
        if (sscanf(line, "Volume: %f", &v) == 1) {
            *pct = (int)(v * 100.f + 0.5f);
            *mute = strstr(line, "MUTED") != NULL;
            ok = 1;
        }
    }
    pclose(p);
    return ok;
}

/* the sound card: every simple control with a playback volume */
static int read_amixer(Ctl *c, int max)
{
    FILE *p = popen("amixer scontents 2>/dev/null", "r");
    if (!p) return 0;
    char line[256];
    int n = -1;
    while (fgets(line, sizeof(line), p)) {
        if (!strncmp(line, "Simple mixer control '", 22)) {
            if (n + 1 >= max) break;
            n++;
            char *e = strchr(line + 22, '\'');
            int len = e ? (int)(e - (line + 22)) : 0;
            if (len > 47) len = 47;
            memcpy(c[n].name, line + 22, (size_t)len);
            c[n].name[len] = 0;
            c[n].pct = -1;
            c[n].mute = 0;
            continue;
        }
        if (n < 0 || c[n].pct >= 0 || !strstr(line, "Playback")) continue;
        char *b = strchr(line, '[');
        if (b && strchr(b, '%')) {
            c[n].pct = atoi(b + 1);
            c[n].mute = strstr(line, "[off]") != NULL;
        }
    }
    pclose(p);
    return n + 1;
}

static void report(int pct, int mute)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    pthread_mutex_lock(&mu);
    cur_pct = pct;
    cur_mute = mute;
    seq++;
    pthread_mutex_unlock(&mu);
}

static void *run(void *arg)
{
    (void)arg;
    Ctl prev[MAXC], now[MAXC];
    int np = 0, wp_pct = -1, wp_mute = 0, first = 1;
    while (running) {
        if (use_wp && have_wpctl) {
            int p, m;
            if (read_wpctl(&p, &m)) {
                if (!first && wp_pct >= 0 && (p != wp_pct || m != wp_mute)) {
                    if (use_amix) { nlog("volume: following PipeWire (wpctl)"); use_amix = 0; }
                    report(p, m);
                }
                wp_pct = p; wp_mute = m;
            } else if (first) use_wp = 0;
        }
        if (use_amix) {
            int n = read_amixer(now, MAXC);
            if (!first && n == np)
                for (int i = 0; i < n; i++)
                    if (now[i].pct >= 0 && (now[i].pct != prev[i].pct || now[i].mute != prev[i].mute)) {
                        if (use_wp) { nlog("volume: following the sound card control '%s'", now[i].name); use_wp = 0; }
                        report(now[i].pct, now[i].mute);
                        break;
                    }
            memcpy(prev, now, sizeof(Ctl) * (size_t)n);
            np = n;
        }
        first = 0;
        if (!use_wp && !use_amix) break;   /* nothing to watch on this system */
        for (int k = 0; k < 6 && running; k++) usleep(50000);   /* about three times a second */
    }
    return NULL;
}

void volmon_start(void)
{
    if (started) return;
    have_wpctl = access("/usr/bin/wpctl", X_OK) == 0 || access("/bin/wpctl", X_OK) == 0;
    running = 1;
    if (pthread_create(&thr, NULL, run, NULL) == 0) started = 1;
    else running = 0;
}

int volmon_changed(int *pct, int *muted)
{
    pthread_mutex_lock(&mu);
    int ch = seq != seen_seq;
    seen_seq = seq;
    *pct = cur_pct;
    *muted = cur_mute;
    pthread_mutex_unlock(&mu);
    return ch;
}

void volmon_stop(void)
{
    if (!started) return;
    running = 0;
    pthread_join(thr, NULL);
    started = 0;
}
