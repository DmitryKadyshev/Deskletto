#include "voice_local.h"
#include "ima_adpcm.h"
#include <assert.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(p) assert(!(*(p))++)
#define portEXIT_CRITICAL(p) assert(!--(*(p)))
#define power_is_active(p) ((p)==0)
#define power_fire(...) do { if (s_power!=PWR_DARK_MANUAL) s_power=0; } while (0)
#define face_lock() ((void)0)
#define face_unlock() ((void)0)
static struct { bool speech_card, text_only,dark; float card_left; int card_n,notice_emotion,reset_step,owner_code; unsigned speech_shown,speech_chars; } g_face;
static bool face_text_tick(void *face,const char *text,unsigned elapsed) {
    assert(face==&g_face);
    if (text) { g_face.text_only=true; g_face.card_left=-1; }
    return elapsed<3000;
}
static unsigned played, captions;
#define face_card(...) (g_face.speech_card=false)
static unsigned audio_stream_played_ms(void) { return played; }
#define audio_sfx(id) ((void)0)
static void face_speech_card(void *face,const char *text,unsigned pos,unsigned duration) {
    assert(face==&g_face && text && pos==40 && duration==1000);
    g_face.speech_card=true;
    captions++;
}
#define bubble_raw(...) ((void)0)
#define disp_wake() ((void)0)
#define agent_input(...) ((void)0)
#define agent_full() false
static bool task_fail;
static const char *worker_error,*last_event;
#define xTaskCreate(fn,...) (task_fail ? 0 : (task=(fn), pdPASS))
#define vTaskDelete(p) ((void)0)
static bool audio_mic_gate(bool on,void (*fn)(const int16_t *,int,const uint8_t *)) { (void)on; (void)fn; return true; }
enum { pdPASS=1, PWR_DARK_MANUAL=2, LATCH_MS=500 };
static void (*task)(void *);
static int64_t clock_ms,s_last_activity;
static int s_menu,s_setup,s_power_off_at,s_power,done;
static struct { int volume; } g_settings={50};
static int64_t now_ms(void) { return clock_ms; }
static bool standalone_mcp_enabled(void) { return true; }
static bool online=true;
static bool standalone_web_ready(void) { return online; }
static bool standalone_mcp_listening(void) { return online; }
static void agent_speech_begin(void) {}
static void agent_speech_done(bool failed_op) { (void)failed_op; done++; }
void push_event(const char *type,unsigned seq) { last_event=type; (void)seq; }
bool device_speech_busy(void) { return false; }
static voice_config_t cfg={.stt.base="test",.tts.base="test"};
const voice_config_t *voice_config(void) {
    return &cfg;
}
const char *voice_request(const char *text,char *out,size_t cap,voice_diag_t *diag) {
    if (text) {
        assert(*text && cap);
        out[0]=0;
        *diag=(voice_diag_t){.stage=worker_error?"deadline":"done",.tts=true,
                             .socket_error=worker_error?113:0,.played_ms=worker_error?0:40};
        return worker_error;
    }
    if (!text) {
        int16_t pcm[320];
        for (int i=0;i<capture_frames();i++) assert(capture_decode(i,pcm));
    }
    return NULL;
}

#include "notice_mock.h"
static unsigned card_written,card_read;
static uint8_t card_data[244500];
static bool card_enabled;
static const char *storage_begin(void) { card_written=card_read=0; return card_enabled ? NULL : "ram"; }
static bool storage_write(const void *p,size_t n) { assert(card_written+n<=sizeof card_data); memcpy(card_data+card_written,p,n); card_written+=n; return true; }
static int storage_read(void *p,size_t n) { assert(card_read+n<=card_written); memcpy(p,card_data+card_read,n); card_read+=n; return n; }
static bool storage_verify(void *p,size_t n,bool (*stop)(void)) { return p && n && !stop(); }
static bool storage_finish(void) { return true; }
/* PRODUCTION_VOICE_LOCAL */

static void check(const char *phase_name,const char *engine_name,bool busy_expected) {
    char out[1152];
    voice_status(out,sizeof out);
    cJSON *j=cJSON_Parse(out);
    assert(j);
    assert(!strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j,"state")),phase_name));
    assert(!strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j,"engine_state")),engine_name));
    cJSON *b=cJSON_GetObjectItemCaseSensitive(j,"busy");
    assert(cJSON_IsBool(b) && cJSON_IsTrue(b)==busy_expected && voice_busy()==busy_expected);
    cJSON_Delete(j);
}

static void run_worker(void) {
    assert(task);
    void (*fn)(void *)=task;
    task=NULL;
    fn(NULL);
}

static void network_then_success(void) {
    worker_error="network_error";
    assert(voice_say("Test"));
    check("queued","prepared",true);
    assert(!strcmp(last_event,"queued") && !voice_say("Busy"));
    voice_tick();
    check("speaking","tts",true);
    run_worker();
    check("speaking","finished",true);
    voice_tick();
    check("network_error","idle",false);
    char out[1152];
    voice_status(out,sizeof out);
    assert(strstr(out,"\"errno\":113") && strstr(out,"\"stage\":\"deadline\""));
    worker_error=NULL;
    assert(voice_say("Retry"));
    check("queued","prepared",true);
    voice_status(out,sizeof out);
    assert(!strstr(out,"\"diag\""));
    voice_tick();
    run_worker();
    voice_tick();
    check("played","idle",false);
}

static void failures(void) {
    task_fail=true;
    assert(voice_say("No memory"));
    voice_tick();
    check("memory_error","idle",false);
    task_fail=false;
    assert(voice_say("Disconnect"));
    voice_tick();
    online=false;
    voice_tick();
    run_worker();
    voice_tick();
    check("cancelled","idle",false);
    online=true;
    assert(voice_say("Again"));
    voice_tick();
    run_worker();
    voice_tick();
    check("played","idle",false);
}

static void complete_task(void) {
    assert(task);
    task(NULL);
    task=NULL;
    assert(voice_busy() && !voice_cancel_request());
    voice_tick();
    assert(!voice_busy());
}

static void voice_lifetime(void) {
    check("idle","idle",false);
    assert(voice_claim_config() && !voice_cancel_request());
    check("idle","config",true);
    voice_release_config();
    assert(voice_say("expired"));
    clock_ms+=5000;
    voice_tick();
    assert(!task && !voice_busy() && done==1 && !strcmp(phase,"queue_lost"));
    assert(voice_key(true));
    int16_t pcm[960]={0};
    for (int i=0;i<3;i++) record(pcm,960,NULL);
    assert(voice_finish());
    clock_ms+=76000;
    voice_tick();
    assert(voice_transcribing() && blocks[0] && !voice_say("overlap"));
    assert(voice_cancel_request());
    complete_task();
    assert(!blocks[0] && !strcmp(phase,"cancelled"));
    assert(voice_say("long playback"));
    voice_tick();
    clock_ms+=90000;
    voice_tick();
    int64_t age;
    assert(!strcmp(voice_activity(&age),"speaking") && age==90000);
    assert(!voice_cancelled() && !voice_claim_config());
    complete_task();
    assert(!strcmp(phase,"played") && !voice_cancel_request());
}

static void caption_checks(void) {
    played=800;
    assert(voice_prepare("cancel"));
    voice_commit(true,false);
    voice_tick();
    voice_tick();
    assert(voice_cancel_request());
    complete_task();
    assert(!captions);
    assert(voice_prepare("visible"));
    voice_commit(true,false);
    voice_tick();
    played=0;
    voice_playback_ready(1000);
    voice_tick();
    assert(!captions);
    played=40;
    voice_tick();
    assert(captions==1 && g_face.speech_card);
    complete_task();
    assert(!g_face.speech_card);
}

static void silent_checks(void) {
    cfg.stt_off=1;
    assert(voice_key(true) && !voice_busy() && !strcmp(phase,"stt_disabled"));
    cfg.tts_off=1;
    g_settings.volume=0;
    assert(voice_say("silent"));
    voice_tick();
    check("displaying","text_only",true);
    assert(!task && state==TEXT_ONLY && !strcmp(phase,"displaying"));
    clock_ms+=3500;
    voice_tick();
    assert(!task && !voice_busy() && !strcmp(phase,"displayed"));
    assert(voice_say("stop"));
    voice_tick();
    assert(voice_key(true));
    voice_tick();
    assert(!voice_busy() && !strcmp(phase,"cancelled"));
}

static void notice_checks(void) {
    online=false;
    for (int i=0;i<5;i++) {
        g_settings.volume=i==0 ? 19 : 20;
        cfg.tts_off=i==1;
        cache_hits=i!=2;
        play_ok=i!=3;
        opens=0;
        assert(notice_begin(PH_WIFI_LOST,true));
        if (i>=2) {
            assert(task && state==NOTICE);
            check(phase,"notice",true);
            voice_tick();
            assert(!notice.shown);
            task(NULL);
            task=NULL;
        }
        voice_tick();
        assert(notice.shown && !voice_busy());
        assert(opens==(i<2 ? 0 : i==2 ? 2 : 1));
        clock_ms+=3500;
        voice_tick();
        assert(!notice.active);
    }
    s_power=PWR_DARK_MANUAL;
    assert(!notice_begin(PH_TOKEN,false));
    s_power=0;
    online=true;
    assert(notice_begin(PH_TOKEN,false));
    voice_tick();
    assert(voice_prepare("reply"));
    voice_tick();
    assert(!notice.active);
    voice_release_config();
    cfg.tts_off=1;
}

static void network_checks(void) {
    clock_ms+=60001; // prior direct notification tests have their own cooldown
    s_setup=1; voice_tick(); s_setup=0;
    online=false;
    clock_ms+=12000; voice_tick();
    assert(!notice.active);
    online=true; voice_tick();
    online=false; voice_tick();
    clock_ms+=9999; voice_tick();
    assert(!notice.active);
    clock_ms++; voice_tick();
    assert(notice.shown && notice.event==PH_WIFI_LOST);
    online=true; voice_tick();
    clock_ms+=4999; voice_tick();
    assert(!notice.active);
    clock_ms++; voice_tick();
    assert(notice.active && notice.event==PH_WIFI_BACK);
    clock_ms+=4000; voice_tick();
    online=false; voice_tick();
    clock_ms+=10001; voice_tick();
    assert(!notice.active);
    online=true; voice_tick();
    cfg.tts_off=0;
    phrase_signal(PH_PASSWORD); voice_tick();
    assert(notice.active && notice.event==PH_PASSWORD && !task);
    clock_ms+=59999; voice_tick();
    phrase_signal(PH_TOKEN); voice_tick();
    assert(!notice.active);
    clock_ms++; phrase_signal(PH_TOKEN); voice_tick();
    assert(notice.active && notice.event==PH_TOKEN && !task);
}

static void wake_checks(void) {
    clock_ms+=60001; voice_tick();
    int64_t last=link_notice.next_auth;
    s_power=PWR_DARK_MANUAL;
    phrase_signal(PH_PASSWORD); voice_tick();
    assert(!notice.active && s_power==PWR_DARK_MANUAL && last==link_notice.next_auth);
    assert(strstr(phrase_notice_result(PH_PASSWORD),"PWR"));
    s_power=1; g_face.dark=true;
    auth_enabled=true; play_ok=true; cache_hits=1; played=0;
    phrase_signal(PH_PASSWORD); voice_tick();
    assert(!s_power && !notice.active && last==link_notice.next_auth);
    g_face.dark=false; voice_tick();
    assert(task && !notice.shown && last==link_notice.next_auth);
    task(NULL); task=NULL; voice_tick();
    assert(notice.shown && link_notice.next_auth==clock_ms+60000);
    assert(!strcmp(phrase_notice_result(PH_PASSWORD),"Played"));
    clock_ms+=4000; voice_tick();
    s_power=1; phrase_signal(PH_TOKEN); voice_tick();
    assert(s_power && !notice.active && strstr(phrase_notice_result(PH_TOKEN),"cooldown"));
    auth_enabled=false; s_power=0;
}

static void busy_checks(void) {
    clock_ms+=60001; voice_tick();
    cfg.tts_off=true;
    s_menu=1;
    phrase_signal(PH_STT); phrase_signal(PH_PASSWORD); voice_tick();
    assert(!notice.active);
    s_menu=0; clock_ms+=100; voice_tick();
    assert(notice.shown && notice.event==PH_PASSWORD);
    clock_ms+=3000; voice_tick(); voice_tick();
    assert(notice.shown && notice.event==PH_STT);
    clock_ms+=3000; voice_tick();
    assert(voice_claim_config());
    phrase_signal(PH_EMPTY); voice_tick();
    clock_ms+=5001; voice_tick(); voice_release_config(); voice_tick();
    assert(!notice.active && strstr(phrase_notice_result(PH_EMPTY),"Busy"));
    online=false; voice_tick(); clock_ms+=10000; s_menu=1; voice_tick();
    assert(!notice.active);
    s_menu=0; clock_ms+=100; voice_tick();
    assert(notice.shown && notice.event==PH_WIFI_LOST);
    clock_ms+=3500; voice_tick(); online=true; voice_tick();
    s_power=1; clock_ms+=5000; voice_tick();
    assert(s_power && !notice.active && strstr(phrase_notice_result(PH_WIFI_BACK),"asleep"));
    s_power=0;
}

static void diagnostic_checks(void) {
    clock_ms+=70000; voice_tick();
    cfg.tts_off=false; cache_hits=0; opens=0; g_settings.volume=60;
    unsigned previous=notice.previous[PH_WIFI_LOST];
    assert(phrase_diagnostic(1) && !phrase_diagnostic(0));
    voice_tick();
    assert(task && notice.preview && notice.slot==1);
    task(NULL); task=NULL; voice_tick();
    assert(opens==1 && notice.slot==1 && notice.previous[PH_WIFI_LOST]==previous);
    clock_ms+=4000; voice_tick(); voice_tick();
    assert(!strcmp(phrase_diagnostic_status(),"text only"));
    assert(phrase_diagnostic(PH_COUNT)); voice_tick();
    clock_ms+=1499; voice_tick(); assert(online);
    clock_ms++; voice_tick(); assert(!online);
}

static void ram_limit(void) {
    online=true;
    cfg.stt_off=false;
    int16_t silence[960]={0};
    assert(voice_key(true) && voice_recording());
    for (int i=0;i<200;i++) record(silence,960,NULL);
    assert(complete && frames==200 && !capture_queue);
    assert(voice_cancel_request());
    capture_tick();
    assert(!voice_busy());
}

static void card_recovery(void) {
    int16_t silence[960]={0};
    card_enabled=true;
    assert(voice_key(true) && voice_recording());
    for (int i=0;i<=CAPTURE_QUEUE;i++) record(silence,960,NULL);
    capture_tick();
    assert(!voice_busy() && !capture_queue && !strcmp(phase,"capture_error"));
    assert(voice_key(true) && voice_key(false));
    int16_t pcm[960]={0};
    for (int i=0;i<960;i++) pcm[i]=800;
    for (int i=0;i<4;i++) { record(pcm,960,NULL); capture_tick(); }
    for (int i=0;i<20;i++) { record(silence,960,NULL); capture_tick(); }
    assert(voice_transcribing() && !strcmp(capture_end,"silence"));
    complete_task();
}

static void card_limit(void) {
    int16_t pcm[960]={0},silence[960]={0};
    for (int i=0;i<960;i++) pcm[i]=800;
    assert(voice_key(true) && voice_recording());
    for (int i=0;i<1500;i++) {
        assert(!complete);
        clock_ms+=40;
        record(i<4 ? pcm : silence,960,NULL);
        voice_tick();
    }
    assert(voice_transcribing() && frames==1500);
    run_worker();
    assert(pending_diag.capture_ms==60000 && !strcmp(pending_diag.capture_end,"limit"));
    assert(card_written==244500 && card_read==card_written && !capture_queue);
}

int main(void) {
    voice_lifetime();
    network_then_success();
    failures();
    caption_checks();
    silent_checks();
    notice_checks();
    network_checks();
    wake_checks();
    busy_checks();
    diagnostic_checks();
    ram_limit();
    card_recovery();
    card_limit();
    puts("Voice lifetime: queue expiry, worker ownership, cancellation and reuse passed");
}
