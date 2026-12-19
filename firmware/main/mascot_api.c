#include "voice_local.h"
#include "agent_io.h"
#include "mascot_api.h"
#include "standalone_mcp.h"
#include "app_internal.h"
#include "audio.h"
#include "esp_timer.h"
#include "freertos/semphr.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

#define COUNT 4
typedef struct { char id[33]; mascot_overlay_t view; int duration, ttl, sound, policy; int64_t accepted, started; uint32_t session; } job_t;
static job_t jobs[COUNT];
static unsigned count;
static SemaphoreHandle_t lock;
static const char *emotions[]={"neutral","happy","joy","love","sad","angry","surprised","confused","sleepy","thinking","wink","shy","proud","dizzy"};
static const char *actions[]={"none","wink","yawn","look","roll","sneeze","hiccup","puff","smile"};
static const char *gazes[]={"center","left","right","up","down"};
static const char *sounds[]={"none","success","error","notify"};
static const char *policies[]={"queue","immediate","drop_if_busy"};
static const char *strval(cJSON *j,const char *k){return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j,k));}
static int lookup(const char *s,const char *const *a,int n){if(!s)return -1;for(int i=0;i<n;i++)if(!strcmp(s,a[i]))return i;return -1;}
static bool integer(cJSON *j,const char *k,int *v,int lo,int hi){cJSON *p=cJSON_GetObjectItemCaseSensitive(j,k);if(!p)return true;if(!cJSON_IsNumber(p)||!isfinite(p->valuedouble)||p->valuedouble<lo||p->valuedouble>hi||p->valuedouble!=p->valueint)return false;*v=p->valueint;return true;}
static bool valid_id(const char *s){if(!s||!s[0]||strlen(s)>32)return false;for(;*s;s++)if(!((*s>='a'&&*s<='z')||(*s>='A'&&*s<='Z')||(*s>='0'&&*s<='9')||*s=='-'||*s=='_'))return false;return true;}
static void reply_json(char *out,size_t cap,const char *id,const char *status){snprintf(out,cap,"{\"t\":\"mascot.ack\",\"id\":\"%s\",\"status\":\"%s\"}",id,status);}
static void ack(job_t *j,const char *status){if(j->session){char out[128];reply_json(out,sizeof out,j->id,status);link_send_json_in_session(out,j->session);}}
void mascot_api_init(void){lock=xSemaphoreCreateMutex();}
static bool option(cJSON *j,const char *name,int *dest,const char *const *values,int n) {
    const char *value=strval(j,name);
    if (!value) return true;
    *dest=lookup(value,values,n);
    return *dest>=0;
}

static bool has_effect(const job_t *job) {
    const mascot_overlay_t *v=&job->view;
    return v->emotion>=0 || v->action || v->gaze>=0 || v->progress>=0 || v->text[0] || job->sound;
}

static bool parse_job(cJSON *j,job_t *job) {
    const char *text=strval(j,"text");
    if (text && strlen(text)>96) return false;
    if (text) strcpy(job->view.text,text);
    return option(j,"emotion",&job->view.emotion,emotions,EMO_COUNT) &&
        option(j,"animation",&job->view.action,actions,9) &&
        option(j,"gaze",&job->view.gaze,gazes,5) &&
        option(j,"sound",&job->sound,sounds,4) &&
        option(j,"policy",&job->policy,policies,3) &&
        integer(j,"duration_ms",&job->duration,250,60000) &&
        integer(j,"ttl_ms",&job->ttl,250,120000) &&
        integer(j,"progress",&job->view.progress,0,100) && has_effect(job);
}

static job_t *find_job(const char *id,uint32_t session) {
    for (unsigned i=0;i<count;i++)
        if (!strcmp(jobs[i].id,id) && jobs[i].session==session) return &jobs[i];
    return NULL;
}

static const char *enqueue(const job_t *job) {
    if (find_job(job->id,job->session)) return "duplicate";
    if (count==COUNT || (job->policy && count)) return "busy";
    jobs[count++]=*job;
    return "queued";
}

void mascot_api_command(cJSON *j,const char *type,uint32_t session,char *reply,size_t cap){
    const char *id=strval(j,"id");
    if(!strcmp(type,"mascot.capabilities")){snprintf(reply,cap,"{\"t\":\"mascot.capabilities\",\"version\":1,\"queue\":4,\"max_ms\":60000,\"actions\":[\"wink\",\"yawn\",\"look\",\"roll\",\"sneeze\",\"hiccup\",\"puff\",\"smile\"],\"features\":[\"emotion\",\"gaze\",\"text\",\"progress\",\"sound\",\"cancel\",\"status\",\"storage\"]}");return;}
    if(!lock){reply_json(reply,cap,"","unavailable");return;}
    if(!strcmp(type,"mascot.status")){xSemaphoreTake(lock,portMAX_DELAY);snprintf(reply,cap,"{\"t\":\"mascot.status\",\"queued\":%u,\"active\":\"%s\"}",count,count&&jobs[0].started?jobs[0].id:"");xSemaphoreGive(lock);return;}
    if(!valid_id(id)){reply_json(reply,cap,"","invalid");return;}
    if (!strcmp(type,"mascot.cancel")) {
        xSemaphoreTake(lock,portMAX_DELAY);
        job_t *job=find_job(id,session);
        if (job) job->ttl=0;
        xSemaphoreGive(lock);
        reply_json(reply,cap,id,job ? "cancel_requested" : "not_found");
        return;
    }
    if(strcmp(type,"mascot.animate")){reply_json(reply,cap,id,"unsupported");return;}
    job_t n={.view={.emotion=-1,.gaze=-1,.progress=-1},.duration=3000,.ttl=30000,.accepted=esp_timer_get_time()/1000,.session=session};
    strcpy(n.id,id);
    if (!parse_job(j,&n)) { reply_json(reply,cap,id,"invalid"); return; }
    xSemaphoreTake(lock,portMAX_DELAY);
    const char *result=enqueue(&n);
    xSemaphoreGive(lock);
    reply_json(reply,cap,id,result);
}
static bool input_busy(void) {
    return s_setup || s_menu || s_pair_code[0] || s_power_off_at || !power_is_active(s_power) ||
        s_talk!=TALK_IDLE || s_srv!=SS_IDLE || s_act_own || s_gen>=0 || audio_mic_is_open() || voice_recording();
}

static void apply_overlay(bool playing) {
    agent_overlay(&g_face.mascot_overlay,playing || g_face.text_only);
    if (g_face.notice_emotion && g_face.card_left<0)
        g_face.mascot_overlay=(mascot_overlay_t){.active=1,.emotion=g_face.notice_emotion-1,.gaze=-1,.progress=-1};
}

static bool face_busy(void) {
    return !g_face.mascot_skin || g_face.dark || g_face.menu.k>.01f || (g_face.card_n && !g_face.speech_card) ||
        g_face.power_reaction_t>0 || g_face.rub_in.down || g_face.mode==MODE_BOOT || g_face.mode==MODE_SETUP;
}

static const char *end_reason(const job_t *job,int64_t now,bool busy) {
    if (!job->ttl) return "cancelled";
    if (job->session && job->session!=link_session()) return "disconnected";
    if (job->started) {
        if (busy) return "interrupted";
        return now-job->started>=job->duration ? "completed" : NULL;
    }
    if (busy && job->policy) return "busy";
    return now-job->accepted>=job->ttl ? "expired" : NULL;
}

static const char *advance_queue(int64_t now,bool busy,job_t *event,int *sound) {
    if (!count) return NULL;
    job_t *j=&jobs[0];
    const char *status=end_reason(j,now,busy);
    if (status) {
        *event=*j;
        memmove(jobs,jobs+1,(--count)*sizeof *jobs);
    } else if (!busy) {
        if (!j->started) {
            j->started=now;
            *event=*j;
            status="started";
            *sound=j->sound;
        }
        g_face.mascot_overlay=j->view;
        g_face.mascot_overlay.active=1;
        g_face.mascot_overlay.phase=(float)(now-j->started)/j->duration;
        s_last_activity=now;
    }
    return status;
}

static void play_job_sound(int sound) {
    if (sound) audio_sfx(sound==1 ? SFX_SETUP_OK : sound==2 ? SFX_ERROR : SFX_NOTIFY);
}

void mascot_api_tick(void){
    if(!lock)return;
    int64_t now=esp_timer_get_time()/1000;
    job_t event={0}; const char *status=NULL;int sound=0;
    bool playing=audio_stream_playing();
    bool blocked=input_busy();
    bool busy=blocked || playing;
    xSemaphoreTake(lock,portMAX_DELAY);
    if(count && standalone_mcp_enabled() && !busy && power_is_active(s_power)) wake(false);
    face_lock();
    blocked=blocked || face_busy();
    busy=blocked || playing || g_face.text_only;
    g_face.mascot_overlay.active=0;
    status=advance_queue(now,busy,&event,&sound);
    if (!blocked) apply_overlay(playing);
    face_unlock();xSemaphoreGive(lock);
    play_job_sound(sound);
    if(status){disp_wake();ack(&event,status);}
}
