// Real production source, NVS fixture and host PBKDF2 implementation.
#include "owner_credentials.h"
#include "nvs.h"
#include "mbedtls/pkcs5.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <openssl/evp.h>

static bool fail_crypto, locked;
void esp_fill_random(void *out, size_t len) {
    static unsigned salt=0xa4;
    memset(out, ++salt, len);
}
void mbedtls_platform_zeroize(void *out, size_t len) { OPENSSL_cleanse(out, len); }
int mbedtls_ct_memcmp(const void *a,const void *b,size_t n) { return CRYPTO_memcmp(a,b,n); }
int mbedtls_pkcs5_pbkdf2_hmac_ext(int md, const unsigned char *pw, size_t n,
                                  const unsigned char *salt, size_t size,
                                  uint32_t rounds, uint32_t len, unsigned char *out) {
    assert(!locked && md == MBEDTLS_MD_SHA256);
    if (fail_crypto) return ESP_FAIL;
    return PKCS5_PBKDF2_HMAC((const char *)pw,n,salt,size,rounds,EVP_sha256(),len,out) ? 0 : -1;
}

typedef struct { uint8_t data[512]; size_t size; } nvs_blob_t;

static bool ready = true, fail_open, fail_commit, erase_after_write;
static nvs_blob_t saved, pending_blob;
static bool saved_present, pending_valid;

esp_err_t app_nvs_lock(void) { assert(!locked); locked = true; return ESP_OK; }
void app_nvs_unlock(void) { assert(locked); locked = false; }
bool app_nvs_ready_locked(void) { return locked && ready; }
esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *out) {
    (void)mode; assert(locked && !strcmp(ns, "kubik"));
    if (fail_open) return ESP_ERR_NVS_OPEN_FAILED;
    *out = 1; return ESP_OK;
}
void nvs_close(nvs_handle_t h) { assert(h == 1 && locked); }
esp_err_t nvs_get_blob(nvs_handle_t h, const char *key, void *data, size_t *size) {
    assert(h == 1 && locked && !strcmp(key, "owner_v1"));
    if (!saved_present) return ESP_ERR_NVS_NOT_FOUND;
    if (*size < saved.size) return ESP_ERR_NVS_INVALID_LENGTH;
    memcpy(data, saved.data, saved.size); *size = saved.size; return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t h, const char *key, const void *data, size_t size) {
    assert(h == 1 && locked && !strcmp(key, "owner_v1"));
    // This fixture models staged writes: writes land in a staging area until commit succeeds.
    memcpy(pending_blob.data, data, size); pending_blob.size = size; pending_valid = true;
    return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t h) {
    assert(h == 1 && locked);
    if (fail_commit) { pending_valid=false; return ESP_ERR_NVS_READ; }
    if (!pending_valid) return ESP_OK;
    pending_valid=false;
    saved = pending_blob; saved_present = true;
    if (erase_after_write) saved_present = false;
    return ESP_OK;
}




static char saved_token[65];
esp_err_t nvs_get_str(nvs_handle_t n,const char *key,char *out,size_t *len) {
    assert(locked && n==1 && !strcmp(key,"mcp_token") && *len>=65);
    if (!*saved_token) return ESP_ERR_NVS_NOT_FOUND;
    strcpy(out,saved_token);
    return ESP_OK;
}
esp_err_t nvs_set_str(nvs_handle_t n,const char *key,const char *in) {
    assert(locked && n==1 && !strcmp(key,"mcp_token"));
    strcpy(saved_token,in);
    return ESP_OK;
}
esp_err_t nvs_erase_key(nvs_handle_t n,const char *key) {
    return nvs_set_str(n,key,"");
}
int mbedtls_sha256(const unsigned char *input,size_t length,unsigned char out[32],int is224) {
    assert(!is224);
    return EVP_Digest(input,length,out,NULL,EVP_sha256(),NULL)==1 ? 0 : -1;
}
