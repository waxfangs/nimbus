/* SKIFF - renders screens to PPM files so the layout can be checked on a PC.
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
    remove("/tmp/skiff-shot-patches.txt");
    patch_init("/tmp/skiff-shot-patches.txt");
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
    u.battery = 76; u.charging = 0;
    u.sel_slot = 2; u.sel_param = 1;
    u.mode = M_CHAIN;
    screen_draw(fb, &u); save("1-chain", fb);
    u.mode = M_MENU; u.menu_sel = MENU_MOVE;
    screen_draw(fb, &u); save("2-menu", fb);
    u.menu_sel = MENU_REMOVE; u.remove_confirm = 1;
    screen_draw(fb, &u); save("3-remove", fb);
    u.remove_confirm = 0;
    u.mode = M_SETTINGS;
    screen_draw(fb, &u); save("4-settings", fb);
    u.mode = M_MOVE; u.sel_slot = 1;
    screen_draw(fb, &u); save("5-move", fb);

    engine_load(patch_get(4)->slot);
    u.mode = M_CHAIN; u.sel_slot = 0; u.patch = 4; u.patch_name = patch_get(4)->name;
    screen_draw(fb, &u); save("6-freeze-chain", fb);
    u.sel_slot = 3;
    screen_draw(fb, &u); save("7-empty", fb);

    u.sel_slot = 0;
    u.mode = M_PICKER; u.pick_cat = CAT_DELAY; u.pick_item = 3;
    screen_draw(fb, &u); save("8-picker", fb);
    u.mode = M_PATCHES; u.patch_sel = 34;
    screen_draw(fb, &u); save("9-patches", fb);
    u.mode = M_NAME; u.name_title = "SAVE TO 34 (REPLACES SLOW WAH)"; u.name_text = "MISTY HARB"; u.key_row = 1; u.key_col = 4;
    screen_draw(fb, &u); save("11-name", fb);
    u.key_row = 4; u.key_col = 8;
    screen_draw(fb, &u); save("12-name-done", fb);
    u.mode = M_CHAIN; u.scratch = 1; u.patch_name = "AMBER LANTERN"; u.battery = 12;
    screen_draw(fb, &u); save("13-surprise", fb);
    u.scratch = 0; u.battery = 76;
    u.mode = M_CHAIN; u.help = 1;
    screen_draw(fb, &u); save("10-help", fb);
    /* the Raspberry Pi box: no battery, the chip's health instead, Pi names in the guide */
    u.is_pi = 1; u.battery = -1; u.temp_c = 52.f;
    screen_draw(fb, &u); save("30-pi-help", fb);
    u.help = 0;
    screen_draw(fb, &u); save("31-pi-chain", fb);
    u.temp_c = 81.f; u.slowed = 1;
    screen_draw(fb, &u); save("32-pi-hot", fb);
    u.slowed = 0; u.low_power = 1;
    screen_draw(fb, &u); save("33-pi-low-power", fb);
    u.is_pi = 0; u.low_power = 0; u.temp_c = -1; u.battery = 76; u.help = 1;
    /* WARP's pad over the rack, and the button setup */
    u.help = 0;
    screen_draw(fb, &u); screen_warp(fb, -0.6f, 0.45f, "TAPE", "0.55X", "", 1.f); save("34-warp", fb);
    screen_draw(fb, &u); screen_warp(fb, 0.8f, -0.7f, "STUTTER", "45MS", "LOOP", 1.f); save("35-warp-held", fb);
    screen_learn(fb, "PRESS A", 5, 20, 0, ""); save("36-learn", fb);
    u.help = 1; u.sticks = 1;
    screen_draw(fb, &u); save("38-help-sticks", fb);
    u.sticks = 0; u.help = 0;
    u.mode = M_PICKER; u.stock = 1; u.pick_cat = CAT_STRANGE; u.pick_item = 9;
    screen_draw(fb, &u); save("39-picker-pro", fb);
    u.mode = M_CHAIN; u.stock = 0; u.help = 1;
    screen_learn(fb, "RIGHT STICK: PUSH RIGHT", 18, 20, 5, "GOT IT - NOW LET GO"); save("37-learn-stick", fb);
    u.help = 1;
    u.help = 0; u.mode = M_PICKER; u.pick_cat = CAT_STRANGE; u.pick_item = 9;
    screen_draw(fb, &u); save("14-picker-scroll", fb);
    u.mode = M_CHAIN; u.sel_slot = 1;

    static const char *LONG[NSLOTS] = { "sub_octave", "pitch_echo", "vinyl", "compressor", "ping_pong", "resonator" };
    for (int i = 0; i < NSLOTS; i++) engine_set_fx(i, fx_find(LONG[i]));
    u.t = 12.3; u.sel_slot = 2;
    screen_draw(fb, &u); save("20-long-names", fb);
    static const char *NEWFX[NSLOTS] = { "drone_bed", "freq_shift", "sample_hold", "duck_echo", "cathedral", "ocean" };
    for (int i = 0; i < NSLOTS; i++) engine_set_fx(i, fx_find(NEWFX[i]));
    u.sel_slot = 1; u.mode = M_SETTINGS; u.sel_param = 1;
    screen_draw(fb, &u); save("21-new-fx", fb);
    u.mode = M_PICKER; u.pick_cat = CAT_STRANGE; u.pick_item = 14;
    screen_draw(fb, &u); save("22-strange-end", fb);
    u.mode = M_CHAIN; u.line_out = 1; u.m.out_l = u.m.out_r = 0.4f;
    screen_draw(fb, &u); screen_draw(fb, &u); save("23-line-out", fb);
    static const double ST[4] = { 0.35, 0.8, 1.15, 2.1 };
    for (int k = 0; k < 4; k++) { char nm[32]; snprintf(nm, sizeof nm, "24-splash-%d", k); screen_splash(fb, ST[k], "LISTENING FOR THE ADAPTER", 2); save(nm, fb); }
    free(fb);
    return 0;
}
