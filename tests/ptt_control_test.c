#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#define ESP_LOGI(...)
enum { EMO_HAPPY, SFX_TAP };
static struct { bool toy_mode; } g_settings;
static int g_face, s_last_touch_or_key, starts, releases, taps, reactions, cleared;
static bool s_setup, s_menu, s_online, ready, locked;
static char s_pair_code[2];

static int now_ms(void) { return 100; }
static void wake(bool sound) { assert(!sound); }
static void menu_close(bool sound) { assert(!sound); s_menu = false; }
static void face_lock(void) { assert(!locked); locked = true; }
static void face_unlock(void) { assert(locked); locked = false; }
static void face_card(int *face, void *card) { assert(locked && face == &g_face && !card); cleared++; }
static void tess_games_end_sky(int *face) { assert(locked && face == &g_face); }
static void face_emo(int emo, float duration) { assert(emo == EMO_HAPPY && duration > 0); reactions++; }
static void audio_sfx(int sound) { assert(sound == SFX_TAP); taps++; }
static bool voice_key(bool down) {
    assert(!locked && !s_menu);
    if (down) starts++;
    else releases++;
    return ready;
}

/* PRODUCTION_PTT */

int main(void) {
    ready = true;
    s_setup = true;
    ptt_down();
    s_setup = false;
    s_pair_code[0] = '1';
    ptt_down();
    s_pair_code[0] = 0;
    g_settings.toy_mode = true;
    ptt_down();
    assert(starts == 0 && taps == 3 && reactions == 1 && cleared == 0);

    g_settings.toy_mode = false;
    s_menu = true;
    ptt_down();
    ptt_up();
    assert(!s_online && !s_menu && starts == 1 && releases == 1 && cleared == 1);
    assert(taps == 3 && reactions == 1 && s_last_touch_or_key == 100);

    ready = false;
    ptt_down();
    ptt_up();
    assert(starts == 2 && releases == 2 && taps == 4 && reactions == 2);
    puts("KEY: local voice without server, settings exit, blocked and unavailable input passed");
}
