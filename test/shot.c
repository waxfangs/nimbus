/* Nimbus - renders screens to PPM files so the layout can be checked on a PC.
 * make shots  (writes PPM images into the shots folder) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../screen.h"
#include "../patch.h"

/* stand-in for the real device list (audio.c needs SDL) */
int audio_outputs(OutChoice *o, int max)
{
    if (max < 2) return 0;
    snprintf(o[0].key, sizeof(o[0].key), "alsa:audiocodec"); snprintf(o[0].label, sizeof(o[0].label), "BRICK"); snprintf(o[0].name, sizeof(o[0].name), "audiocodec");
    snprintf(o[1].key, sizeof(o[1].key), "alsa:Device"); snprintf(o[1].label, sizeof(o[1].label), "ADAPTER"); snprintf(o[1].name, sizeof(o[1].name), "USB Audio Device");
    return 2;
}

static void save(const char *name, const uint32_t *fb)
{
    char path[128];
    snprintf(path, sizeof(path), "shots/%s.ppm", name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6 %d %d 255\n", SCR_W, SCR_H);
    for (int i = 0; i < SCR_W * SCR_H; i++) {
        unsigned char c[3] = { (fb[i] >> 16) & 255, (fb[i] >> 8) & 255, fb[i] & 255 };
        fwrite(c, 1, 3, f);
    }
    fclose(f);
}

int main(void)
{
    engine_init(48000);
    remove("/tmp/nimbus-shot-patches.txt");
    patch_init("/tmp/nimbus-shot-patches.txt");
    engine_load(patch_get(0)->slot);
    screen_init();
    uint32_t *fb = malloc(SCR_W * SCR_H * 4);
    UiState u;
    memset(&u, 0, sizeof(u));
    u.t = 12.3; u.dt = 0.033f;
    u.patch = 0; u.patch_name = patch_get(0)->name;
    u.m.in_l = u.m.in_r = 0.35f; u.m.out_l = 0.5f; u.m.out_r = 0.45f;
    u.m.slot[0] = 0.2f; u.m.slot[1] = 0.12f; u.m.slot[2] = 0.3f;
    u.m.input_used = INPUT_LEFT;
    u.a.in_ok = u.a.out_ok = 1; u.a.load = 0.11f; u.a.latency_ms = 16;
    snprintf(u.a.out_label, sizeof(u.a.out_label), "ADAPTER");
    snprintf(u.a.out_name, sizeof(u.a.out_name), "USB Audio Device");
    snprintf(u.a.in_name, sizeof(u.a.in_name), "USB Audio Device, USB Audio");
    snprintf(u.a.driver, sizeof(u.a.driver), "alsa");
    u.brightness = 2;
    u.sel_slot = 2; u.sel_param = 1;
    screen_draw(fb, &u); save("1-main", fb);

    engine_set_on(1, 0);
    u.sel_slot = 1; u.sel_param = 0; u.edited = 1; u.toast = "TAPE ECHO OFF"; u.toast_a = 1;
    screen_draw(fb, &u); save("2-echo-off", fb);

    engine_load(patch_get(4)->slot);
    engine_action(0);
    u.sel_slot = 0; u.toast = NULL; u.edited = 0; u.patch = 4; u.patch_name = patch_get(4)->name;
    screen_draw(fb, &u); save("3-freeze", fb);

    u.sel_slot = 3; u.moving = 0;
    screen_draw(fb, &u); save("4-empty", fb);

    engine_load(patch_get(5)->slot);
    u.sel_slot = 0; u.sel_param = 2; u.patch = 5; u.patch_name = patch_get(5)->name;
    screen_draw(fb, &u); save("5-resonator", fb);

    u.picker = 1; u.pick_cat = CAT_DELAY; u.pick_item = 1;
    screen_draw(fb, &u); save("6-picker", fb);
    u.picker = 0;

    u.patches = 1; u.patch_sel = 6;
    screen_draw(fb, &u); save("7-patches", fb);
    u.patches = 0;

    u.help = 1;
    screen_draw(fb, &u); save("8-help", fb);
    u.help = 0;

    u.a.in_ok = 0; u.muted = 1;
    screen_draw(fb, &u); save("9-noinput-muted", fb);
    free(fb);
    return 0;
}
