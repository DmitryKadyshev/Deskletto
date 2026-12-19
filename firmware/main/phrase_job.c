#include "voice_local.h"
#include "phrase_job.h"
#include "storage_sd.h"
#include "ui_text.h"
#include "standalone_mcp.h"
#include "agent_io.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <string.h>

// The HTTP server is the sole producer. The worker never writes the profile.
static struct {
    unsigned mask;
    bool scan,rebuild;
    ui_language_t locale;
    uint8_t profile[32];
} batch;
static atomic_bool running,stopping;
static _Atomic(const char *) outcome,items[PH_COUNT];

static bool same_profile(void) {
    phrase_file_t current;
    return batch.locale==ui_language() &&
           phrase_file(&current,0,batch.locale,voice_config()) &&
           !memcmp(current.key,batch.profile,32);
}

static const char *process_file(unsigned i) {
    if (!same_profile()) return "profile_changed";
    phrase_file_t f;
    if (!phrase_file(&f,i,batch.locale,voice_config())) return "key_error";
    if (!batch.rebuild) {
        const char *status=phrase_check(&f);
        items[i]=status;
        if (batch.scan || !strcmp(status,"ready")) return NULL;
    }
    if (stopping) return "stopped";
    if (voice_config()->tts_off || !voice_config()->tts.base[0]) return "tts_unavailable";
    if (!standalone_web_ready()) return "offline";
    items[i]="generating";
    const char *err=phrase_download(&f,phrase_text(i,batch.locale));
    if (!err) items[i]="ready";
    return err;
}

static const char *run_item(unsigned i) {
    for (unsigned attempt=0;attempt<120;attempt++) {
        if (stopping) return "stopped";
        if (!agent_pending() && !device_speech_busy() && voice_claim_config()) {
            const char *err=process_file(i);
            voice_release_config();
            return err;
        }
        items[i]="waiting";
        vTaskDelay(pdMS_TO_TICKS(250));
    }
    return "busy";
}

static void generate(void *unused) {
    (void)unused;
    const char *error=NULL;
    for (unsigned i=0;i<PH_COUNT;i++) {
        if (!(batch.mask&(1u<<i))) continue;
        error=run_item(i);
        if (error) { items[i]=error; break; }
        if (stopping) { error="stopped"; break; }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    for (unsigned i=0;i<PH_COUNT;i++) {
        const char *value=items[i];
        if (value && !strcmp(value,"queued")) items[i]="skipped";
    }
    outcome=error ? error : "complete";
    running=false;
    vTaskDelete(NULL);
}

bool phrase_generating(void) { return running; }
void phrase_stop(void) { stopping=true; }

bool phrase_start(unsigned mask,bool scan,bool rebuild) {
    if (!mask || (mask&~PH_ALL) || running || !voice_claim_config()) return false;
    batch.locale=ui_language();
    phrase_file_t f;
    bool ok=phrase_file(&f,0,batch.locale,voice_config());
    voice_release_config();
    if (!ok) return false;
    bool changed=memcmp(batch.profile,f.key,32)!=0;
    memcpy(batch.profile,f.key,32);
    batch.mask=mask;
    batch.scan=scan;
    batch.rebuild=rebuild;
    for (unsigned i=0;i<PH_COUNT;i++) {
        if (mask&(1u<<i)) items[i]="queued";
        else if (changed) items[i]=NULL;
    }
    stopping=false;
    running=true;
    outcome="running";
    if (xTaskCreate(generate,"phrase_cache",9216,NULL,3,NULL)==pdPASS) return true;
    outcome="no_memory";
    running=false;
    return false;
}

static bool describe_items(cJSON *j,ui_language_t locale,bool current) {
    cJSON *list=cJSON_AddArrayToObject(j,"items");
    if (!list) return false;
    for (unsigned i=0;i<PH_COUNT;i++) {
        cJSON *item=cJSON_CreateObject();
        if (!item || !cJSON_AddItemToArray(list,item)) { cJSON_Delete(item); return false; }
        const char *value=current ? atomic_load(&items[i]) : NULL;
        const char *result=phrase_notice_result(i/2);
        if (!(i%2) && *result && !cJSON_AddStringToObject(item,"notice",result)) return false;
        if (!cJSON_AddStringToObject(item,"text",phrase_text(i,locale)) ||
            !cJSON_AddStringToObject(item,"state",value ? value : "unchecked")) return false;
    }
    return true;
}

static bool describe_profile(cJSON *j,ui_language_t locale) {
    const voice_config_t *v=voice_config();
    return j && cJSON_AddBoolToObject(j,"running",running) &&
        cJSON_AddBoolToObject(j,"reply_cache",reply_enabled()) &&
        cJSON_AddBoolToObject(j,"auth_audio",phrase_auth_audio()) &&
        cJSON_AddBoolToObject(j,"enabled",!v->tts_off && v->tts.base[0]) &&
        cJSON_AddStringToObject(j,"language",ui_language_code(locale)) &&
        cJSON_AddStringToObject(j,"model",v->tts.model) &&
        cJSON_AddStringToObject(j,"voice",v->voice) &&
        cJSON_AddNumberToObject(j,"speed",v->speed);
}

char *phrase_report(void) {
    ui_language_t locale=ui_language();
    char sd[512];
    sd_card_info(sd,sizeof sd);
    cJSON *j=cJSON_Parse(sd);
    const char *result=outcome;
    bool current=same_profile();
    bool ok=describe_profile(j,locale) &&
        cJSON_AddStringToObject(j,"diagnostic",phrase_diagnostic_status()) &&
        cJSON_AddStringToObject(j,"result",result ? result : "idle") &&
        describe_items(j,locale,current);
    char *body=ok ? cJSON_PrintUnformatted(j) : NULL;
    cJSON_Delete(j);
    return body;
}
