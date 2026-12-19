#include "voice_local.h"
#include "app_internal.h"

#include <stdio.h>

#include "audio.h"
#include "board.h"
#include "esp_log.h"
#include "esp_random.h"
#include "freertos/task.h"
#include "ui_text.h"
#include "wifi.h"
#include "tls_mem.h"
#include "tess.h"

static const char *TAG = "app";

bool app_offline_play_button(void) {
    if (s_online || s_setup || s_pair_code[0]) return false;
    face_lock();
    if (g_face.mascot_skin) { face_unlock(); return false; }
    bool sky_ended = tess_games_end_sky(&g_face);
    if (!sky_ended) {
        s_offline_play = !s_offline_play;
        face_card(&g_face, NULL);
    }
    face_unlock();
    if (s_offline_play && !sky_ended) bubble_raw(BUB_OK, "Offline play  |  BOOT to leave", 3.f);
    return true;
}

static bool fallen_character(void) {
    face_lock();
    bool fallen = (!g_face.mascot_skin && g_face.tess_fallen) || g_face.mode == MODE_OFFLINE;
    face_unlock();
    return fallen;
}

void ptt_down(void) {
    ESP_LOGI(TAG, "key down");
    s_last_touch_or_key = now_ms();
    wake(false);
    if (g_settings.toy_mode) { face_emo(EMO_HAPPY,1.5f); audio_sfx(SFX_TAP); return; }
    if (s_setup || s_pair_code[0]) {  // no talking during setup: the screen says what to do
        audio_sfx(SFX_TAP);
        return;
    }
    if (s_menu) menu_close(false);  // PTT always leaves settings before it starts a turn.
    face_lock();
    face_card(&g_face, NULL);  // talking again: the old card goes
    if (!s_online) tess_games_end_sky(&g_face);
    face_unlock();
    if (!voice_key(true)) {
        audio_sfx(SFX_TAP);
        face_emo(EMO_HAPPY, 1.5f);
    }
}

void ptt_up(void) {
    if (voice_key(false)) return;
    s_last_touch_or_key = now_ms();
}

void volume_bubble(int level) {
    char text[32];
    snprintf(text, sizeof text, "%s %d%%", str(STR_VOLUME), level);
    bubble_raw(BUB_VOLUME, text, 1.8f);
}

static void touch_tap(const app_ev_t *e) {
    ESP_LOGI(TAG, "tap at %d,%d", (int)e->a, (int)e->b);
    s_last_touch_or_key = now_ms();
    if (!power_is_active(s_power)) {
        wake(true);
        return;
    }
    wake(false);
    face_lock();
    tess_games_set_available(&g_face, app_games_available());
    face_unlock();
    if (voice_finish()) return;
    if (s_talk == TALK_LATCHED) {
        finish_turn(TE_TAP);
        return;
    }
    face_lock();
    int page = g_face.card_page;
    bool card = face_card_tap(&g_face);
    bool turned = g_face.card_page != page;
    face_unlock();
    if (card) {
        audio_sfx(turned ? SFX_PAGE : SFX_DISMISS);
        return;
    }
    if (fallen_character()) return;
    if (s_gen >= 0 || audio_stream_playing()) {
        audio_sfx(SFX_DISMISS);
        stop_speech(true);
        face_ev(FEV_TAP, e->a, e->b);
        bubble(BUB_STOP, STR_STOPPED, 1.8f);
        return;
    }
    face_lock();
    bool playing = tess_games_active(&g_face);
    face_event(&g_face, FEV_TAP, e->a, e->b);
    playing = playing || tess_games_active(&g_face);
    face_unlock();
    if (playing) return;
    audio_sfx((esp_random() & 3) == 0 ? SFX_GIGGLE : SFX_TAP);
}

static void touch_pet(const app_ev_t *e) {
    s_last_touch_or_key = now_ms();
    wake(false);
    face_ev(FEV_PET, e->a, e->b);
    audio_sfx(SFX_PET);
}

static void touch_shake(void) {
    wake(false);
    face_ev(FEV_SHAKE, 0, 0);
    audio_sfx(SFX_DIZZY);
}

static void touch_pickup(const app_ev_t *e) {
    if (now_ms() - s_last_touch_or_key < 1500) return;
    if (e->a >= PICKUP_LONG_S && !talk_is_listening(s_talk) && s_gen < 0) {
        wake(false);
        face_ev(FEV_PICKUP, 1, 0);
        audio_sfx(SFX_SURPRISE);
        s_pickup_sfx_at = now_ms() + 850;
        return;
    }
    wake(true);
    face_ev(FEV_PICKUP, 0, 0);
    audio_sfx(SFX_SURPRISE);
}

void app_touch_event(const app_ev_t *e) {
    if (fallen_character()) {
        if (e->type == EV_TAP) touch_tap(e);
        else wake(false);
        return;
    }
    if (e->type == EV_TAP || e->type == EV_PET) audio_tess_gesture(e->a, e->b);
    switch (e->type) {
    case EV_TAP: touch_tap(e); break;
    case EV_PET: touch_pet(e); break;
    case EV_SHAKE: touch_shake(); break;
    case EV_PICKUP: touch_pickup(e); break;
    default: break;
    }
}

// All credentials, device identity and preferences are erased. Restart into first-run setup; the new key needs pairing again.
esp_err_t factory_reset(void) {
    esp_err_t err = settings_factory_reset();
    ESP_LOGW(TAG, "factory reset: %s", esp_err_to_name(err));
    if (err == ESP_OK) {
        // Reboot is queued. The app's next flush must not restore erased wins.
        face_lock();
        tess_games_restore(&g_face, 0);
        tess_games_set_available(&g_face, false);
        face_unlock();
        app_post(EV_BOOT_LONG, 1, 0);  // the restart path of "reboot"
    }
    return err;
}

// PWR held 2 s: Kubik shows "Turning off", the screen fades, then the PMIC cuts the rails.
// Only another PWR hold of about 2 s turns them on. A 4 s hold is the hardware fallback if this hangs.
void power_off_begin(void) {
    if (s_power_off_at) return;
    ESP_LOGI(TAG, "PWR held: powering off");
    if (talk_is_listening(s_talk)) audio_mic_gate(false, NULL);
    talk_fire(TE_ABORT);
    stop_speech(true);
    wake(false);
    power_fire(PE_GOODBYE, false);  // the character dozes off
    face_emo(EMO_SLEEPY, -1);
    bubble(BUB_POWER, STR_TURNING_OFF, -1);
    s_status_icon = BUB_NONE;
    audio_sfx(SFX_POWER_OFF);
    s_power_off_at = now_ms() + 1700;
}
