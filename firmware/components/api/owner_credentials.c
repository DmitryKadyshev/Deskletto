// Owner password record: PBKDF2-HMAC-SHA256 with a unique random salt,
// version and parameters in NVS. Only a missing record allows first binding;
// damage or read errors keep the device locked until an explicit repair path.
#include "owner_credentials.h"
#include "owner_vault.h"

#include <stdatomic.h>
#include "mbedtls/constant_time.h"
#include <string.h>

#include "app_nvs.h"
#include "esp_random.h"
#include "mbedtls/pkcs5.h"
#include "mbedtls/platform_util.h"
#include "nvs.h"

#define OWNER_VERSION 2
#define OWNER_SALT_LEN 16
#define OWNER_HASH_LEN 32
#define OWNER_ITERATIONS 100000  // Provisional until timed on the C6.
#define OWNER_PASSWORD_MAX 128
#define OWNER_KEY "owner_v1"

typedef struct {
    uint8_t version;
    uint8_t salt[OWNER_SALT_LEN];
    uint8_t hash[OWNER_HASH_LEN];
    uint32_t iterations;
    owner_vault_t box;
} owner_record_t;

static _Atomic(owner_state_t) s_state = OWNER_STATE_CORRUPT;

owner_state_t owner_state(void) { return s_state; }

static esp_err_t derive(const char *password, const uint8_t salt[OWNER_SALT_LEN],
                        uint32_t iterations, uint8_t out[OWNER_HASH_LEN]) {
    if (!password) return ESP_ERR_INVALID_ARG;
    size_t length = strnlen(password, OWNER_PASSWORD_MAX + 1);
    if (!length || length > OWNER_PASSWORD_MAX) return ESP_ERR_INVALID_ARG;
    return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256, (const uint8_t *)password, length,
                                     salt, OWNER_SALT_LEN, iterations, OWNER_HASH_LEN, out);
}

static bool record_valid(const owner_record_t *r,size_t size) {
    if (size<offsetof(owner_record_t,box) || r->iterations!=OWNER_ITERATIONS) return false;
    if (r->version==1) return size==offsetof(owner_record_t,box);
    return size==sizeof *r && r->version==OWNER_VERSION && r->box.mode<=VAULT_SEALED;
}

static esp_err_t read_record(owner_record_t *record, owner_state_t *state) {
    memset(record,0,sizeof *record);
    *state = OWNER_STATE_IO;
    if (!app_nvs_ready_locked()) return ESP_ERR_INVALID_STATE;
    nvs_handle_t n;
    size_t size = sizeof *record;
    esp_err_t err = nvs_open("kubik", NVS_READONLY, &n);
    if (err == ESP_OK) {
        err = nvs_get_blob(n, OWNER_KEY, record, &size);
        nvs_close(n);
    }
    if (err == ESP_ERR_NVS_NOT_FOUND) *state = OWNER_STATE_MISSING;
    else if (err == ESP_ERR_NVS_INVALID_LENGTH || err == ESP_ERR_NVS_TYPE_MISMATCH)
        *state = OWNER_STATE_CORRUPT;
    else if (err != ESP_OK) return err;
    else *state = record_valid(record,size) ? OWNER_STATE_OK : OWNER_STATE_CORRUPT;
    return ESP_OK;
}

static esp_err_t legacy_write_locked(const char *token);

esp_err_t owner_load(void) {
    owner_record_t record;
    owner_state_t state = OWNER_STATE_IO;
    esp_err_t err = app_nvs_lock();
    if (err == ESP_OK) {
        err = read_record(&record, &state);
        // Power may have been lost after the verified v2 commit but before
        // removal of the obsolete plaintext key. Never load it over v2.
        if (state==OWNER_STATE_OK && record.version==OWNER_VERSION)
            legacy_write_locked(NULL);
        s_state = state;
        app_nvs_unlock();
    } else s_state = state;
    mbedtls_platform_zeroize(&record, sizeof record);
    return err;
}

static esp_err_t save_locked(const owner_record_t *record) {
    if (!app_nvs_ready_locked()) return ESP_ERR_INVALID_STATE;
    nvs_handle_t n;
    esp_err_t err = nvs_open("kubik", NVS_READWRITE, &n);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(n, OWNER_KEY, record, sizeof *record);
    if (err == ESP_OK) err = nvs_commit(n);
    nvs_close(n);
    if (err != ESP_OK) return err;
    owner_record_t copy;
    owner_state_t state;
    err = read_record(&copy, &state);
    if (err != ESP_OK || state != OWNER_STATE_OK || mbedtls_ct_memcmp(&copy, record, sizeof copy)) {
        s_state = OWNER_STATE_IO;
        err = ESP_FAIL;
    } else s_state = OWNER_STATE_OK;
    mbedtls_platform_zeroize(&copy, sizeof copy);
    return err;
}

// KDF and AES operations run outside the shared NVS lock. A USB update
// between the snapshot and commit must never be overwritten by HTTP.
static unsigned revision;
typedef struct {
    owner_record_t record;
    unsigned revision;
    char legacy[65];
} snapshot_t;

static esp_err_t read_legacy_locked(char out[65]) {
    nvs_handle_t n;
    esp_err_t err=nvs_open("kubik",NVS_READONLY,&n);
    if (err==ESP_OK) {
        size_t size=65;
        err=nvs_get_str(n,"mcp_token",out,&size);
        nvs_close(n);
    }
    if (err==ESP_ERR_NVS_NOT_FOUND) { out[0]=0; return ESP_OK; }
    return err;
}

static esp_err_t snapshot(snapshot_t *s) {
    memset(s,0,sizeof *s);
    esp_err_t err=app_nvs_lock();
    if (err!=ESP_OK) return err;
    owner_state_t state;
    err=read_record(&s->record,&state);
    s->revision=revision;
    if (err==ESP_OK && (state!=owner_state() || state==OWNER_STATE_CORRUPT))
        err=ESP_ERR_INVALID_STATE;
    if (err==ESP_OK && s->record.version<OWNER_VERSION) err=read_legacy_locked(s->legacy);
    app_nvs_unlock();
    return err;
}

static esp_err_t legacy_write_locked(const char *token) {
    nvs_handle_t n;
    esp_err_t err=nvs_open("kubik",NVS_READWRITE,&n);
    if (err!=ESP_OK) return err;
    err=token ? nvs_set_str(n,"mcp_token",token) : nvs_erase_key(n,"mcp_token");
    if (err==ESP_OK) err=nvs_commit(n);
    else if (!token && err==ESP_ERR_NVS_NOT_FOUND) err=ESP_OK;
    nvs_close(n);
    return err;
}

static esp_err_t persist(snapshot_t *s) {
    esp_err_t err=app_nvs_lock();
    if (err!=ESP_OK) return err;
    bool migrate=s->record.version<OWNER_VERSION;
    s->record.version=OWNER_VERSION;
    err=s->revision==revision ? save_locked(&s->record) : ESP_ERR_INVALID_STATE;
    if (err==ESP_OK) {
        revision++;
        // v2 is authoritative even if cleanup is interrupted.
        if (migrate && *s->legacy) legacy_write_locked(NULL);
    }
    app_nvs_unlock();
    return err;
}

static esp_err_t verify(const owner_record_t *r,const char *password) {
    uint8_t hash[OWNER_HASH_LEN];
    esp_err_t err=derive(password,r->salt,r->iterations,hash);
    if (!err && mbedtls_ct_memcmp(hash,r->hash,sizeof hash)) err=ESP_ERR_INVALID_RESPONSE;
    mbedtls_platform_zeroize(hash,sizeof hash);
    return err;
}

static esp_err_t authenticated(snapshot_t *s,const char *password) {
    esp_err_t err=snapshot(s);
    if (err!=ESP_OK) return err;
    if (owner_state()!=OWNER_STATE_OK) return ESP_ERR_INVALID_STATE;
    return verify(&s->record,password);
}

esp_err_t owner_check_password(const char *password) {
    snapshot_t s;
    esp_err_t err=authenticated(&s,password);
    if (!err && s.record.version==1) {
        if (*s.legacy && !vault_seal(&s.record.box,password,s.legacy)) err=ESP_FAIL;
        if (!err) err=persist(&s);
    }
    mbedtls_platform_zeroize(&s,sizeof s);
    return err;
}

static esp_err_t rewrap(snapshot_t *s,const char *old,const char *next) {
    owner_record_t *r=&s->record;
    if (r->box.mode==VAULT_SEALED && !vault_open(&r->box,old,s->legacy)) return ESP_FAIL;
    if (*s->legacy && !vault_seal(&r->box,next,s->legacy)) return ESP_FAIL;
    r->iterations=OWNER_ITERATIONS;
    esp_fill_random(r->salt,sizeof r->salt);
    esp_err_t err=derive(next,r->salt,r->iterations,r->hash);
    return err ? err : persist(s);
}

esp_err_t owner_change_password(const char *current,const char *next) {
    if (!next || !strcmp(next,"admin")) return ESP_ERR_INVALID_ARG;
    snapshot_t s;
    esp_err_t err=current ? authenticated(&s,current) : snapshot(&s);
    if (!err && !current && s.record.version) err=ESP_ERR_INVALID_STATE;
    if (!err) err=rewrap(&s,current,next);
    mbedtls_platform_zeroize(&s,sizeof s);
    return err;
}

esp_err_t owner_token_load(uint8_t digest[32],bool *present) {
    *present=false;
    snapshot_t s;
    esp_err_t err=snapshot(&s);
    if (!err && s.record.box.mode!=VAULT_EMPTY) {
        memcpy(digest,s.record.box.digest,32);
        *present=true;
    } else if (!err && *s.legacy) *present=vault_digest(s.legacy,digest);
    mbedtls_platform_zeroize(&s,sizeof s);
    return err;
}

esp_err_t owner_token_usb(const char *token) {
    snapshot_t s;
    esp_err_t err=snapshot(&s);
    if (!err && !s.record.version) {
        err=app_nvs_lock();
        if (!err) {
            err=s.revision==revision && app_nvs_ready_locked() ? legacy_write_locked(token) : ESP_ERR_INVALID_STATE;
            if (!err) revision++;
            app_nvs_unlock();
        }
    } else if (!err) {
        memset(&s.record.box,0,sizeof s.record.box);
        if (token) {
            if (!vault_digest(token,s.record.box.digest)) err=ESP_ERR_INVALID_ARG;
            s.record.box.mode=VAULT_USB;
        }
        if (!err) err=persist(&s);
    }
    mbedtls_platform_zeroize(&s,sizeof s);
    return err;
}

esp_err_t owner_token_store(const char *password,const char *token,bool replace) {
    snapshot_t s;
    esp_err_t err=authenticated(&s,password);
    bool exists=s.record.box.mode!=VAULT_EMPTY || *s.legacy;
    if (!err && exists!=replace) err=ESP_ERR_INVALID_STATE;
    if (!err && !vault_seal(&s.record.box,password,token)) err=ESP_FAIL;
    if (!err) err=persist(&s);
    mbedtls_platform_zeroize(&s,sizeof s);
    return err;
}

esp_err_t owner_token_read(const char *password,char token[65]) {
    snapshot_t s;
    esp_err_t err=authenticated(&s,password);
    if (!err && s.record.box.mode!=VAULT_SEALED) err=ESP_ERR_INVALID_STATE;
    if (!err && !vault_open(&s.record.box,password,token)) err=ESP_FAIL;
    if (err) mbedtls_platform_zeroize(token,65);
    mbedtls_platform_zeroize(&s,sizeof s);
    return err;
}
