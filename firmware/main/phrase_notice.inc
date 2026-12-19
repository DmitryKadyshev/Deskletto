// Display state belongs to the app task. The audio worker publishes the chosen
// slot before the first frame and releases the voice lease only after SD close.
static void notice_presented(phrase_event_t event);
static _Atomic(const char *) notice_results[PH_EVENTS];
const char *phrase_notice_result(unsigned event) {
    const char *result=event<PH_EVENTS ? atomic_load(&notice_results[event]) : NULL;
    return result ? result : "";
}

static struct {
    bool active,shown,silent,preview;
    ui_language_t locale;
    phrase_event_t event;
    unsigned previous[PH_EVENTS];
    int64_t since;
    atomic_int slot;
    atomic_bool done,success;
} notice;

static void report_notice(const char *result) {
    if (!notice.preview) notice_results[notice.event]=result;
}

static unsigned open_variant(int slot) {
    phrase_file_t file;
    if (!phrase_file(&file,slot,notice.locale,voice_config())) return 0;
    return phrase_open(&file);
}

static void play_notice(void *unused) {
    (void)unused;
    int slot=notice.slot;
    unsigned bytes=open_variant(slot);
    if (!bytes && !cancel && !notice.preview) {
        slot^=1;
        bytes=open_variant(slot);
    }
    if (bytes) {
        notice.slot=slot;
        notice.success=!cancel && phrase_play(bytes);
        phrase_close();
        report_notice(notice.success ? "Played" : "Playback interrupted");
    } else report_notice(cancel ? "Cancelled" : "No readable cached recording");
    notice.done=true;
    transition(IDLE);
    vTaskDelete(NULL);
}

static bool notice_allowed(void) {
    return !s_menu && !s_setup && !s_power_off_at && !s_pair_code[0] &&
        power_is_active(s_power) && !device_speech_busy() && !agent_pending();
}

static const char *silent_reason(bool sound) {
    const voice_config_t *v=voice_config();
    if (!sound) return "Sign-in audio off";
    if (v->tts_off) return "TTS off";
    if (!v->tts.base[0]) return "TTS not configured";
    if (g_settings.volume<20) return "Speech below 20";
    return NULL;
}

static bool begin_slot(phrase_event_t event,bool sound,int slot) {
    if (notice.active || !notice_allowed() || !claim(NOTICE)) return false;
    face_lock();
    bool occupied=g_face.card_n || g_face.dark || g_face.reset_step || g_face.owner_code;
    face_unlock();
    if (occupied) { transition(IDLE); return false; }
    notice.active=true;
    notice.event=event;
    notice.locale=ui_language();
    notice.shown=notice.silent=notice.success=notice.done=false;
    notice.preview=slot>=0;
    notice.slot=notice.preview ? slot : phrase_choose(event,0,(int)notice.previous[event]-1,esp_random());
    duration_ms=-1;
    const char *why=silent_reason(sound);
    report_notice("Opening recording");
    if (!why && xTaskCreate(play_notice,"local_pcm",6144,NULL,5,NULL)==pdPASS) return true;
    report_notice(why ? why : "Audio worker unavailable");
    notice.done=true;
    transition(IDLE);
    return true;
}

bool notice_begin(phrase_event_t event,bool sound) {
    return begin_slot(event,sound,-1);
}

static bool display_notice(unsigned elapsed,int duration,bool done) {
    int slot=notice.slot;
    const char *text=notice.shown ? NULL : phrase_text(slot,notice.locale);
    int emotion=face_emotion_from_name(phrase_entry(slot)->emotion);
    if (!face_notice_tick(&g_face,text,emotion,elapsed,duration)) return false;
    if (!notice.shown && !notice.preview) notice_presented(notice.event);
    notice.shown=true;
    if (!notice.preview) notice.previous[notice.event]=slot+1;
    if (done && !notice.silent) {
        notice.since=now_ms()-70*g_face.speech_chars;
        notice.silent=true;
    }
    return true;
}

static bool notice_frame(void) {
    bool done=notice.done;
    int duration=duration_ms;
    unsigned elapsed=duration>0 ? audio_stream_played_ms() : 0;
    if (!done && !elapsed) return true;
    if (done && !notice.silent) {
        if (notice.success) elapsed=duration;
        else {
            unsigned shown=notice.shown ? g_face.speech_shown : 0;
            notice.since=now_ms()-(shown ? 70*(shown-1) : 0);
            notice.silent=true;
        }
    }
    if (notice.silent) {
        elapsed=now_ms()-notice.since;
        duration=0;
    }
    return display_notice(elapsed,duration,done);
}

static void notice_tick(void) {
    if (!notice.active) return;
    bool ok=notice_allowed() && !cancel && (state==NOTICE || state==IDLE);
    face_lock();
    if (!ok || (!notice.shown && g_face.card_n) || !notice_frame()) {
        if (g_face.notice_emotion) face_card(&g_face,NULL);
        if (state==NOTICE) cancel=true;
        notice.active=false;
    }
    face_unlock();
}
