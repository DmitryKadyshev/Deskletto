#include "wifi.h"
#include "storage_sd.h"
#include "phrase_job.h"
#include "esp_random.h"
#include "ui_text.h"
#include "agent_io.h"
#include "voice_local.h"
#include "app_internal.h"
#include "standalone_mcp.h"
#include "device_api.h"
#include "audio.h"
#include "ima_adpcm.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

enum { IDLE, CONFIG, PREPARED, RECORD, STT, TTS, FINISHED, TEXT_ONLY, NOTICE };
static atomic_int state;
static atomic_bool cancel, complete, failed;
static int64_t started;
static char phrase[481], result[TRANSCRIPT_CAP];
static const char *failure;
static portMUX_TYPE status_lock = portMUX_INITIALIZER_UNLOCKED;
static char last[TRANSCRIPT_CAP];
static int64_t state_changed;
static const char *phase = "idle";
static unsigned revision;
static voice_diag_t pending_diag, last_diag;
static uint8_t *blocks[10];
enum { CAPTURE_QUEUE = 16, FRAME_BYTES = 163 };
static uint8_t (*capture_queue)[FRAME_BYTES];
static atomic_int produced, consumed;
static int frames, voiced, quiet;
static atomic_bool latched;
static const char *capture_end;

#include "voice_capture.inc"
static ima_state_t encoder;
static int16_t downsampled[320];

static void transition(int next) {
    portENTER_CRITICAL(&status_lock);
    state_changed=now_ms();
    state=next;
    portEXIT_CRITICAL(&status_lock);
}

static bool claim(int desired) {
    portENTER_CRITICAL(&status_lock);
    bool ok=state==IDLE;
    if (ok) {
        cancel=false;
        state_changed=now_ms();
        state=desired;
    }
    portEXIT_CRITICAL(&status_lock);
    return ok;
}
bool voice_claim_config(void) { return claim(CONFIG); }
void voice_release_config(void) { transition(IDLE); }
bool voice_busy(void) { return state != IDLE; }
const char *voice_activity(int64_t *age) {
    static const char *const names[]={NULL,"config","queued","recording","transcribing","speaking","finishing","displaying","notice"};
    portENTER_CRITICAL(&status_lock);
    int current=state;
    *age=current==IDLE ? 0 : now_ms()-state_changed;
    portEXIT_CRITICAL(&status_lock);
    return names[current];
}
bool voice_cancel_request(void) {
    portENTER_CRITICAL(&status_lock);
    int current=state;
    bool ok=current==PREPARED || current==RECORD || current==STT || current==TTS || current==TEXT_ONLY || current==NOTICE;
    if (ok) cancel=true;
    portEXIT_CRITICAL(&status_lock);
    return ok;
}
bool voice_recording(void) { return state == RECORD; }
bool voice_transcribing(void) { return state == STT; }
bool voice_cancelled(void) {
    if (state==CONFIG) return !standalone_web_ready();
    return cancel || (state!=NOTICE && !standalone_mcp_listening());
}
int capture_frames(void) { return frames; }

static void publish(const char *name,const char *text) {
    portENTER_CRITICAL(&status_lock);
    if (state==FINISHED) last_diag=pending_diag;
    else last_diag=(voice_diag_t){0};
    phase = name;
    revision++;
    if (text) memcpy(last,text,sizeof last);
    portEXIT_CRITICAL(&status_lock);
    push_event(name,0);
}

static bool add_capture(cJSON *v,const voice_diag_t *d) {
    return !d->capture_end ||
        (cJSON_AddStringToObject(v,"storage",d->sd?"sd":"ram") &&
         cJSON_AddNumberToObject(v,"capture_ms",d->capture_ms) &&
         cJSON_AddStringToObject(v,"capture_end",d->capture_end));
}

static bool add_storage(cJSON *v,const voice_diag_t *d) {
    if (!d->tts) return add_capture(v,d);
    return cJSON_AddStringToObject(v,"storage",d->sd?"sd":"ram") &&
        cJSON_AddStringToObject(v,"playback_mode",d->sd?"preload":"adaptive") &&
        cJSON_AddNumberToObject(v,"download_ms",d->download_ms) &&
        cJSON_AddNumberToObject(v,"file_bytes",d->file_bytes) &&
        cJSON_AddNumberToObject(v,"playback_start_ms",d->playback_start_ms) &&
        (!d->fallback || cJSON_AddStringToObject(v,"fallback",d->fallback));
}

static bool add_network(cJSON *v,const voice_diag_t *d) {
    return cJSON_AddStringToObject(v,"stage",d->stage) &&
        cJSON_AddNumberToObject(v,"http",d->http) && cJSON_AddNumberToObject(v,"tls",d->tls) &&
        cJSON_AddNumberToObject(v,"errno",d->socket_error);
}

static bool add_diagnostics(cJSON *j,const voice_diag_t *d) {
    if (!d->stage) return true;
    cJSON *v=cJSON_AddObjectToObject(j,"diag");
    if (!v) return false;
    return add_storage(v,d) && add_network(v,d) &&
        cJSON_AddNumberToObject(v,"first_ms",d->first_ms) &&
        cJSON_AddNumberToObject(v,"window_ms",d->window_ms) && cJSON_AddNumberToObject(v,"played_ms",d->played_ms) &&
        cJSON_AddNumberToObject(v,"gaps",d->gaps) && cJSON_AddNumberToObject(v,"gap_ms",d->gap_ms) &&
        cJSON_AddNumberToObject(v,"total_ms",d->total_ms) && cJSON_AddNumberToObject(v,"retries",d->retries);
}

void voice_status(char *out,size_t cap) {
    char *text=malloc(sizeof last);
    if (!text) { snprintf(out,cap,"{\"state\":\"unavailable\"}"); return; }
    portENTER_CRITICAL(&status_lock);
    memcpy(text,last,sizeof last);
    const char *name = phase;
    unsigned seq = revision;
    int engine = atomic_load(&state);
    voice_diag_t diag=last_diag;
    portEXIT_CRITICAL(&status_lock);
    static const char *const engines[] = {"idle","config","prepared","record","stt","tts","finished","text_only","notice"};
    _Static_assert(sizeof engines/sizeof engines[0]==NOTICE+1,"Missing engine state");
    cJSON *j = cJSON_CreateObject();
    if (!j || !cJSON_AddStringToObject(j,"state",name) || !cJSON_AddNumberToObject(j,"revision",seq) ||
        !cJSON_AddBoolToObject(j,"busy",engine!=IDLE) ||
        !cJSON_AddStringToObject(j,"engine_state",engines[engine]) ||
        !cJSON_AddStringToObject(j,"transcript",text) || !add_diagnostics(j,&diag) || !cJSON_PrintPreallocated(j,out,cap,false))
        snprintf(out,cap,"{\"state\":\"unavailable\"}");
    free(text);
    cJSON_Delete(j);
}

static void release_capture(void) {
    if (capture_queue) { storage_finish(); free(capture_queue); capture_queue=NULL; }
    for (unsigned i=0;i<10;i++) { free(blocks[i]); blocks[i]=NULL; }
}

// Store independent 40 ms frames at 8 kHz, 4-bit IMA. Expand to PCM WAV on upload.
static uint8_t *slot(int frame) { return blocks[frame/20] + (frame%20)*163; }
bool capture_decode(int frame,int16_t *pcm) {
    ima_state_t decoder;
    uint8_t data[FRAME_BYTES];
    if (capture_queue && storage_read(data,sizeof data)!=sizeof data) return false;
    uint8_t *input=capture_queue ? data : slot(frame);
    ima_read_header(input,&decoder);
    ima_decode(&decoder,input+3,160,pcm);
    return true;
}

static uint8_t *next_frame(void) {
    if (capture_queue) return produced-consumed<CAPTURE_QUEUE ? capture_queue[produced%CAPTURE_QUEUE] : NULL;
    if (frames%20==0) blocks[frames/20]=malloc(20*163);
    return blocks[frames/20] ? slot(frames) : NULL;
}

static void check_capture_end(int energy) {
    if (energy>320*300) { voiced++; quiet=0; } else quiet++;
    if (frames==(capture_queue ? 1500 : 200)) capture_end="limit";
    else if (latched && voiced>=4 && quiet>=20) capture_end="silence";
    if (capture_end) complete=true;
}

static void record(const int16_t *pcm,int n,const uint8_t *ima) {
    (void)ima;
    if (complete) return;
    if (!pcm || n!=960) { failed=true; complete=true; return; }
    uint8_t *target=next_frame();
    if (!target) { failed=true; complete=true; return; }
    int energy=0;
    for (int i=0;i<320;i++) {
        downsampled[i]=(pcm[3*i]+pcm[3*i+1]+pcm[3*i+2])/3;
        energy+=abs(downsampled[i]);
    }
    ima_encode(&encoder,downsampled,320,target);
    frames++;
    if (capture_queue) produced++;
    check_capture_end(energy);
}

static void worker(void *unused) {
    (void)unused;
    result[0]=0;
    pending_diag=(voice_diag_t){0};
    if (state==STT && !prepare_upload()) failure="capture_error";
    else failure=voice_request(state==TTS ? phrase : NULL,result,sizeof result,&pending_diag);
    if (state==STT) {
        pending_diag.sd=capture_queue!=NULL;
        pending_diag.capture_ms=frames*40;
        pending_diag.capture_end=capture_end ? capture_end : "manual";
        if (!pending_diag.stage) pending_diag.stage="capture";
    }
    release_capture();
    transition(FINISHED);
    vTaskDelete(NULL);
}

static bool start(int operation) {
    transition(operation);
    publish(operation==TTS ? "speaking" : "transcribing",NULL);
    if (xTaskCreate(worker,"voice_http",8192,NULL,5,NULL)==pdPASS) return true;
    release_capture();
    agent_speech_done(true);
    publish("memory_error",NULL);
    transition(IDLE);
    return false;
}

static bool available(void) {
    return standalone_mcp_listening() && !s_menu && !s_setup && !s_power_off_at && power_is_active(s_power);
}

static void interrupt_notice(void) {
    if (state!=NOTICE) return;
    cancel=true;
    for (int i=0;i<30 && state==NOTICE;i++) vTaskDelay(pdMS_TO_TICKS(10));
}

bool voice_prepare(const char *text) {
    if (!standalone_mcp_listening() || s_menu || s_setup || s_power_off_at || s_power==PWR_DARK_MANUAL) return false;
    interrupt_notice();
    if (device_speech_busy() || !claim(CONFIG)) return false;
    if (!voice_config()->tts_off && (g_settings.volume<20 || !voice_config()->tts.base[0])) { transition(IDLE); return false; }
    strcpy(phrase,text);
    return true;
}

static bool caption_requested, caption_started, notify_requested;
// -1 until audio_tts_begin has reset the previous stream's playback counter.
static atomic_int duration_ms;

void voice_playback_ready(unsigned duration) { duration_ms=(int)duration; }

void voice_commit(bool show_card,bool notify) {
    caption_requested=show_card;
    caption_started=false;
    notify_requested=notify;
    duration_ms=-1;
    agent_speech_begin();
    publish("queued",NULL);
    transition(PREPARED);
}

static void caption_tick(void) {
    int duration=duration_ms;
    if (!caption_requested || duration<0 || cancel) return;
    unsigned played=audio_stream_played_ms();
    if (!played) return;
    face_lock();
    face_speech_card(&g_face,caption_started ? NULL : phrase,played,duration);
    face_unlock();
    caption_started=true;
}

bool voice_say(const char *text) {
    if (!available() || !voice_prepare(text)) return false;
    voice_commit(false,false);
    return true;
}

static void display_tick(void) {
    face_lock();
    if (caption_started && (!g_face.text_only || g_face.card_left>=0)) cancel=true;
    bool active=!cancel && face_text_tick(&g_face,caption_started ? NULL : phrase,now_ms()-started);
    if (!active && g_face.text_only) face_card(&g_face,NULL);
    face_unlock();
    caption_started=true;
    if (active) return;
    caption_started=false;
    agent_speech_done(cancel);
    publish(cancel ? "cancelled" : "displayed",NULL);
    transition(IDLE);
}

static void begin_speech(void) {
    if (!cancel && !s_menu && !s_setup && s_power!=PWR_DARK_MANUAL && !s_power_off_at)
        power_fire(PE_WAKE,false);
    if (cancel || !available()) {
        agent_speech_done(true);
        publish(cancel ? "cancelled" : "unavailable",NULL);
        transition(IDLE);
        return;
    }
    if (voice_config()->tts_off) {
        started=now_ms();
        transition(TEXT_ONLY);
        publish("displaying",NULL);
        display_tick();
        return;
    }
    face_lock();
    face_card(&g_face,NULL);
    face_unlock();
    if (notify_requested) audio_sfx(SFX_NOTIFY);
    start(TTS);
}

bool voice_finish(void) {
    if (!voice_recording()) return false;
    audio_mic_gate(false,NULL);
    if (!capture_end && now_ms()-started>=(capture_queue ? 60500 : 8500)) capture_end="timeout";
    if (cancel || failed || frames<3) {
        release_capture();
        publish(cancel ? "cancelled" : "capture_error",NULL);
        transition(IDLE);
    } else start(STT);
    return true;
}

static bool start_recording(void) {
    if (!standalone_mcp_enabled() || device_speech_busy() || !claim(RECORD)) return false;
    if (voice_config()->stt_off) {
        bubble_raw(BUB_STOP,ui_local("STT is off","STT выключено"),3.f);
        publish("stt_disabled",NULL);
        transition(IDLE);
        return true;
    }
    if (!available() || !voice_config()->stt.base[0]) { transition(IDLE); return false; }
    if (agent_full()) {
        publish("queue_full",NULL);
        bubble_raw(BUB_ERROR,"Voice inbox full",3.f);
        transition(IDLE);
        return true;
    }
    select_capture_storage();
    complete=false; failed=false;
    latched=false;
    capture_end=NULL;
    frames=voiced=quiet=0;
    encoder=(ima_state_t){0};
    started=now_ms();
    if (!audio_mic_gate(true,record)) { failed=true; voice_finish(); return true; }
    publish("recording",NULL);
    disp_wake();
    return true;
}

bool voice_key(bool down) {
    if (voice_recording()) {
        if (down || now_ms()-started>=LATCH_MS) voice_finish();
        else latched=true;
        return true;
    }
    if (!down) return false;
    interrupt_notice();
    if (voice_busy()) { voice_cancel_request(); return true; }
    return start_recording();
}

static void finish_result(void) {
    if (caption_started) {
        face_lock();
        if (g_face.speech_card) face_card(&g_face,NULL);
        face_unlock();
        caption_started=false;
    }
    agent_speech_done(cancel || failure!=NULL);
    if (cancel) publish("cancelled",NULL);
    else if (failure) {
        publish(failure,NULL);
        if (!pending_diag.tts && wifi_sta_connected())
            phrase_signal(!strcmp(failure,"transcript_empty") ? PH_EMPTY : PH_STT);
        if (pending_diag.tts) bubble_raw(BUB_ERROR,"Voice request failed",3.f);
    } else if (result[0]) {
        agent_input(result,voice_config()->language);
        publish("transcript",result);
        face_lock(); face_card(&g_face,result); face_unlock();
        disp_wake();
    } else publish("played",NULL);
    transition(IDLE);
}

static void prepared_tick(void) {
    int64_t age;
    voice_activity(&age);
    if (age<5000) { begin_speech(); return; }
    agent_speech_done(true);
    publish(cancel ? "cancelled" : "queue_lost",NULL);
    transition(IDLE);
}

// Only the worker may release capture and storage during STT/TTS. Network,
// SD verification and playback each enforce their own deadline.
#include "phrase_notice.inc"
#include "phrase_events.inc"

// HTTP only reserves a request. The app task owns the face and the radio test.
static atomic_int diagnostic=-1;
static _Atomic(const char *) diagnostic_result="idle";
static int64_t diagnostic_at,keep_awake_until;

bool phrase_diagnostic(int slot) {
    int empty=-1;
    return slot>=0 && slot<=PH_COUNT && !phrase_generating() && !voice_busy() &&
        atomic_compare_exchange_strong(&diagnostic,&empty,slot);
}
const char *phrase_diagnostic_status(void) {
    int slot=diagnostic;
    if (slot==PH_COUNT) return "disconnecting";
    return slot>=0 ? "playing" : diagnostic_result;
}
static void diagnostic_end(const char *result) {
    diagnostic_result=result;
    diagnostic_at=0;
    diagnostic=-1;
}
static void test_network(int64_t now) {
    if (!diagnostic_at) diagnostic_at=now+1500; // let HTTP finish before disconnect
    if (now<diagnostic_at) return;
    if (!notice_allowed() || now<link_notice.next_loss || !wifi_test_loss()) {
        diagnostic_end("Wi-Fi test unavailable. Wait a minute and retry on Home.");
        return;
    }
    keep_awake_until=now+45000;
    diagnostic_end("Wi-Fi test started");
}
static bool diagnostic_blocked(void) {
    return s_power==PWR_DARK_MANUAL || s_menu || s_setup || phrase_generating() || voice_busy();
}
static void diagnostic_tick(void) {
    int64_t now=now_ms();
    if (now<keep_awake_until) s_last_activity=now;
    int slot=diagnostic;
    if (slot<0) return;
    if (diagnostic_at && slot!=PH_COUNT) {
        if (notice.done && !notice.active) diagnostic_end(notice.success ? "played" : "text only");
        return;
    }
    if (diagnostic_blocked()) {
        diagnostic_end("Busy. Open Home and retry.");
        return;
    }
    if (!power_is_active(s_power)) power_fire(PE_WAKE,false);
    s_last_activity=now;
    if (slot==PH_COUNT) { test_network(now); return; }
    if (begin_slot(slot/2,true,slot)) diagnostic_at=now+1;
    else diagnostic_end("Busy. Open Home and retry.");
}

static void update_notices(void) {
    if (state==FINISHED) {
        if (!available()) cancel=true;
        finish_result();
    }
    diagnostic_tick();
    event_tick();
    notice_tick();
    if (notice.active) s_last_activity=now_ms();
}

static void capture_tick(void) {
    if (capture_queue && !failed && !flush_capture()) failed=complete=true;
    if (cancel || complete) voice_finish();
    else if (now_ms()-started>=(capture_queue ? 60500 : 8500)) {
        voice_finish();
    }
}

void voice_tick(void) {
    update_notices();
    if (state==NOTICE) return;
    int current=state;
    if (current==IDLE || current==CONFIG) return;
    if (current==PREPARED) { prepared_tick(); return; }
    if (!available()) cancel=true;
    if (current==FINISHED) return;
    if (current==TEXT_ONLY) { display_tick(); return; }
    if (current==TTS) caption_tick();
    s_last_activity=now_ms();
    if (current==RECORD) capture_tick();
}
