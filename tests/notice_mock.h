#include "phrase_job.h"
#define vTaskDelay(ticks) ((void)0)
#define esp_random() 0
#define ui_language() 1
#define UI_LANG_RU 1
#define agent_pending() false
#define s_pair_code ""
#define face_emotion_from_name(name) 1
static int cache_hits,opens;
static bool play_ok=true;
static bool face_notice_tick(void *face,const char *text,int emotion,unsigned elapsed,unsigned duration) {
    (void)face;
    if (text) { g_face.notice_emotion=emotion; g_face.speech_chars=10; }
    g_face.speech_shown=duration ? 10 : 1+elapsed/70;
    return elapsed<2700;
}
bool phrase_file(phrase_file_t *f,unsigned slot,bool ru,const voice_config_t *v) {
    (void)f; (void)slot; (void)ru; (void)v;
    return true;
}
unsigned phrase_open(const phrase_file_t *f) { (void)f; opens++; return cache_hits ? 4800 : 0; }
void phrase_close(void) {}
bool phrase_play(unsigned bytes) {
    assert(bytes==4800 && !voice_cancelled());
    played=100;
    voice_playback_ready(100);
    return play_ok;
}
bool phrase_generating(void) { return false; }
static bool wifi_test_loss(void) { online=false; return true; }
static bool wifi_sta_connected(void) { return online; }
#define wifi_radio_started() true
#define wifi_polling() false
static bool auth_enabled;
bool phrase_auth_audio(void) { return auth_enabled; }
