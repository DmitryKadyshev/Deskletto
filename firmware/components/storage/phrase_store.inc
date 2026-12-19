// Included by storage_sd.c. All access to stream and vol requires the SD lease.
#include "phrase_store.h"
#include "mbedtls/sha256.h"
#define CACHE_DIR ROOT "/CACHE"
#define CACHE_ID CACHE_DIR "/OWNER.ID"
static const char cache_owner[]="Kubik KAC1";
enum { HEADER_SIZE=44 };
static uint8_t cache_buf[1024];

bool speech_key(uint8_t *key,const char *text,const char *language,const voice_config_t *v) {
    char speed[12];
    snprintf(speed,sizeof speed,"%d",v->speed);
    const char *fields[]={"KAC1",language,text,"openai-http",
                          v->tts.base,v->tts.model,v->voice,speed,"pcm16le/24000/1"};
    unsigned char data[1024];
    size_t used=0;
    for (unsigned i=0;i<sizeof fields/sizeof *fields;i++) {
        size_t len=strlen(fields[i]);
        if (used+2+len>sizeof data) return false;
        data[used++]=len;
        data[used++]=len>>8;
        memcpy(data+used,fields[i],len);
        used+=len;
    }
    return !mbedtls_sha256(data,used,key,0);
}

bool phrase_file(phrase_file_t *file,unsigned slot,ui_language_t locale,const voice_config_t *v) {
    char name[13];
    if (!phrase_name(slot,locale,name)) return false;
    snprintf(file->path,sizeof file->path,CACHE_DIR "/%s",name);
    return speech_key(file->key,phrase_text(slot,locale),ui_language_code(locale),v);
}

static bool exact_read(void *dst,UINT bytes) {
    UINT n;
    return f_read(&stream,dst,bytes,&n)==FR_OK && n==bytes;
}

static bool cache_owned(void) {
    char marker[sizeof cache_owner-1];
    if (f_open(&stream,CACHE_ID,FA_READ)!=FR_OK) return false;
    bool ok=f_size(&stream)==sizeof marker && exact_read(marker,sizeof marker)
        && !memcmp(marker,cache_owner,sizeof marker);
    return f_close(&stream)==FR_OK && ok;
}

static uint32_t get_le32(const uint8_t *p) {
    return p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
}

static unsigned validate_pcm(const uint8_t *key,bool *stale) {
    uint8_t h[HEADER_SIZE];
    if (!exact_read(h,sizeof h) || memcmp(h,"KAC1",4)) return 0;
    *stale=memcmp(h+4,key,32)!=0;
    unsigned len=get_le32(h+36);
    if (!len || (len&1) || len>STORAGE_AUDIO_MAX || f_size(&stream)!=len+sizeof h) return 0;
    uint32_t crc=0;
    for (unsigned left=len;left;) {
        unsigned n=left>sizeof cache_buf ? sizeof cache_buf : left;
        if (!exact_read(cache_buf,n)) return 0;
        crc=esp_crc32_le(crc,cache_buf,n);
        left-=n;
    }
    return crc==get_le32(h+40) && f_lseek(&stream,sizeof h)==FR_OK ? len : 0;
}

static unsigned cache_read(const char *path,const uint8_t *key,const char **reason) {
    if (f_open(&stream,path,FA_READ)!=FR_OK) return 0;
    opened=true;
    bool stale=false;
    remaining=validate_pcm(key,&stale);
    if (reason) *reason=!remaining ? "corrupt" : stale ? "outdated" : "ready";
    if (stale) remaining=0;
    if (!remaining) close_stream();
    return remaining;
}

static void alternate(char path[32],const phrase_file_t *file,const char *ext) {
    strcpy(path,file->path);
    strcpy(strrchr(path,'.')+1,ext);
}

static unsigned check_slot(const phrase_file_t *file,const char **reason) {
    *reason="unavailable";
    if (!claim()) return 0;
    if (!storage_reason(vol.mode,vol.writable,vol.error)) *reason="missing";
    if (!storage_reason(vol.mode,vol.writable,vol.error) && cache_owned()) {
        char backup[32];
        alternate(backup,file,"BAK");
        if (cache_read(file->path,file->key,reason) || cache_read(backup,file->key,reason)) return remaining;
    }
    release();
    return 0;
}

unsigned phrase_open(const phrase_file_t *file) {
    const char *reason;
    return check_slot(file,&reason);
}

const char *phrase_check(const phrase_file_t *file) {
    const char *reason;
    if (check_slot(file,&reason)) phrase_close();
    return reason;
}

void phrase_close(void) {
    if (!close_stream()) fail("cache_close");
    release();
}

static bool exact_write(const void *src,unsigned bytes) {
    UINT n;
    return f_write(&stream,src,bytes,&n)==FR_OK && n==bytes;
}

static bool ensure_owned(void) {
    FRESULT r=f_mkdir(CACHE_DIR);
    if (r==FR_EXIST) return cache_owned();
    if (r!=FR_OK || f_open(&stream,CACHE_ID,FA_WRITE|FA_CREATE_NEW)!=FR_OK) return false;
    bool ok=exact_write(cache_owner,sizeof cache_owner-1);
    return f_close(&stream)==FR_OK && ok && cache_owned();
}

static bool prepare_stage(const phrase_file_t *file) {
    char path[32];
    alternate(path,file,"NEW");
    if (!remove_temp(path) || f_open(&stream,path,FA_WRITE|FA_CREATE_NEW)!=FR_OK) return false;
    opened=true;
    size=remaining=checksum=0;
    uint8_t blank[HEADER_SIZE]={0};
    if (exact_write(blank,sizeof blank)) return true;
    close_stream();
    return false;
}

const char *phrase_begin(const phrase_file_t *file) {
    if (!claim()) return "busy";
    const char *why=storage_reason(vol.mode,vol.writable,vol.error);
    if (!why && (!space() || vol.available<2*STORAGE_AUDIO_MAX+1024*1024)) why="low_space";
    if (!why && !ensure_owned()) why="cache_owner";
    if (!why && !prepare_stage(file)) why="cache_write";
    if (why) release();
    return why;
}

static bool seal(const phrase_file_t *file) {
    uint8_t h[HEADER_SIZE]="KAC1";
    memcpy(h+4,file->key,32);
    for (unsigned i=0;i<4;i++) {
        h[36+i]=size>>(8*i);
        h[40+i]=checksum>>(8*i);
    }
    return size && !(size&1) && f_lseek(&stream,0)==FR_OK && exact_write(h,sizeof h);
}

static bool promote(const phrase_file_t *file,const char *stage) {
    char backup[32];
    alternate(backup,file,"BAK");
    FRESULT r=f_stat(file->path,NULL);
    if (r==FR_OK) {
        if (!remove_temp(backup) || f_rename(file->path,backup)!=FR_OK) return false;
    } else if (r!=FR_NO_FILE) return false;
    if (f_rename(stage,file->path)!=FR_OK) return false;
    return remove_temp(backup);
}

bool phrase_end(const phrase_file_t *file,bool commit) {
    char stage[32];
    alternate(stage,file,"NEW");
    bool ok=commit && seal(file);
    if (!close_stream()) ok=false;
    if (ok) ok=cache_read(stage,file->key,NULL) && close_stream();
    if (ok) ok=promote(file,stage);
    if (!ok) remove_temp(stage);
    if (vol.writable) space();
    release();
    return ok;
}

#include "reply_cache.inc"
