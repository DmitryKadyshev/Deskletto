// The storage lease protects the temporary PCM and every cache slot.
#include <time.h>
#define REPLIES ROOT "/REPLIES"
#define REPLY_ID REPLIES "/OWNER.ID"
enum { REPLY_SLOTS=16, REPLY_TTL=7*86400 };
static const char reply_owner[]="Kubik replies v1";

typedef struct {
    uint8_t key[32];
    uint32_t length, crc, used, check;
} reply_meta_t;

bool reply_enabled(void) { return keep_replies; }

static bool reply_directory(bool create) {
    if (create && f_mkdir(REPLIES)==FR_OK) {
        if (f_open(&stream,REPLY_ID,FA_WRITE|FA_CREATE_NEW)!=FR_OK) return false;
        bool ok=exact_write(reply_owner,sizeof reply_owner);
        return f_close(&stream)==FR_OK && ok;
    }
    char id[sizeof reply_owner];
    if (f_open(&stream,REPLY_ID,FA_READ)!=FR_OK) return false;
    bool ok=f_size(&stream)==sizeof id && exact_read(id,sizeof id) && !memcmp(id,reply_owner,sizeof id);
    return f_close(&stream)==FR_OK && ok;
}

static void reply_path(char path[32],unsigned slot,const char *ext) {
    snprintf(path,32,REPLIES "/R%02u.%s",slot,ext);
}

static bool discard_reply(unsigned slot) {
    char path[32];
    reply_path(path,slot,"IDX");
    bool ok=remove_temp(path);
    reply_path(path,slot,"PCM");
    return remove_temp(path) && ok;
}

static int clear_replies(void) {
    if (!card || !vol.mounted) return 409;
    if (!reply_directory(false)) return f_stat(REPLIES,NULL)==FR_NO_FILE ? 200 : 500;
    for (unsigned i=0;i<REPLY_SLOTS;i++) if (!discard_reply(i)) return 500;
    space();
    return 200;
}

int reply_setting(const cJSON *args) {
    const cJSON *enabled=cJSON_GetObjectItemCaseSensitive(args,"enabled");
    const cJSON *clear=cJSON_GetObjectItemCaseSensitive(args,"clear");
    if (cJSON_GetArraySize(args)!=2 || (!cJSON_IsBool(enabled) && !cJSON_IsTrue(clear))) return 400;
    if (!claim()) return 409;
    int code=200;
    if (enabled) {
        uint8_t value=cJSON_IsTrue(enabled);
        if (persist("reply_cache",true,&value)) keep_replies=value;
        else code=500;
    } else code=clear_replies();
    release();
    return code;
}

static uint32_t reply_time(void) {
    time_t now=time(NULL);
    return now>=1704067200 ? (uint32_t)now : 0;
}

static uint32_t reply_check(const reply_meta_t *meta) {
    return esp_crc32_le(0,(const uint8_t *)meta,sizeof *meta-sizeof meta->check);
}

static bool load_meta(unsigned slot,reply_meta_t *meta) {
    char path[32];
    reply_path(path,slot,"IDX");
    if (f_open(&stream,path,FA_READ)!=FR_OK) return false;
    bool ok=f_size(&stream)==sizeof *meta && exact_read(meta,sizeof *meta);
    return f_close(&stream)==FR_OK && ok && meta->check==reply_check(meta) &&
           meta->length && !(meta->length&1) && meta->length<=STORAGE_AUDIO_MAX;
}

static bool save_meta(unsigned slot,reply_meta_t *meta) {
    char path[32];
    reply_path(path,slot,"IDX");
    if (!remove_temp(path) || f_open(&stream,path,FA_CREATE_NEW|FA_WRITE)!=FR_OK) return false;
    meta->check=reply_check(meta);
    bool ok=exact_write(meta,sizeof *meta);
    return f_close(&stream)==FR_OK && ok;
}

static bool valid_reply(unsigned slot,const reply_meta_t *meta) {
    char path[32];
    reply_path(path,slot,"PCM");
    if (f_open(&stream,path,FA_READ)!=FR_OK) return false;
    opened=true;
    uint32_t crc=0;
    for (unsigned left=meta->length;left;) {
        unsigned n=left>sizeof cache_buf ? sizeof cache_buf : left;
        if (!exact_read(cache_buf,n)) return false;
        crc=esp_crc32_le(crc,cache_buf,n);
        left-=n;
    }
    return f_size(&stream)==meta->length && crc==meta->crc && f_lseek(&stream,0)==FR_OK;
}

static bool expired_reply(const reply_meta_t *meta,uint32_t now) {
    return now>meta->used && meta->used && now-meta->used>=REPLY_TTL;
}

unsigned reply_open(const uint8_t *key) {
    if (!keep_replies || !claim()) return 0;
    if (!keep_replies || storage_reason(vol.mode,vol.writable,vol.error) || !reply_directory(false)) {
        release();
        return 0;
    }
    uint32_t now=reply_time();
    for (unsigned i=0;i<REPLY_SLOTS;i++) {
        reply_meta_t meta;
        if (!load_meta(i,&meta)) continue;
        if (expired_reply(&meta,now)) { discard_reply(i); continue; }
        if (memcmp(meta.key,key,32)) continue;
        if (now && now!=meta.used) { meta.used=now; save_meta(i,&meta); }
        if (valid_reply(i,&meta)) return remaining=meta.length;
        close_stream();
        discard_reply(i);
    }
    release();
    return 0;
}

static unsigned eviction_slot(uint32_t now,bool need_space) {
    unsigned candidate=REPLY_SLOTS;
    uint32_t oldest=UINT32_MAX;
    for (unsigned i=0;i<REPLY_SLOTS;i++) {
        reply_meta_t meta;
        if (!load_meta(i,&meta)) {
            if (!need_space) return i;
            continue;
        }
        if (expired_reply(&meta,now)) return i;
        if (meta.used<oldest) { oldest=meta.used; candidate=i; }
    }
    return candidate;
}

// Called after successful playback, while storage_begin still owns AUDIO.
void reply_save(const uint8_t *key) {
    if (!keep_replies || voice_cancelled() || !close_stream() || !reply_directory(true)) return;
    reply_meta_t meta={.length=size,.crc=checksum,.used=reply_time()};
    memcpy(meta.key,key,32);
    bool low=vol.available<2*STORAGE_AUDIO_MAX+1024*1024;
    unsigned slot=eviction_slot(meta.used,low);
    if (slot==REPLY_SLOTS) return;
    if (low) {
        if (!discard_reply(slot) || !space() || vol.available<STORAGE_AUDIO_MAX+1024*1024) return;
    }
    char path[32];
    reply_path(path,slot,"PCM");
    if (!discard_reply(slot) || f_rename(AUDIO,path)!=FR_OK) return;
    if (!save_meta(slot,&meta)) discard_reply(slot);
}
