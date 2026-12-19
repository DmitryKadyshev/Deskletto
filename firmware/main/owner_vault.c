#include "owner_vault.h"
#include "mcp_http.h"
#include "esp_random.h"
#include "mbedtls/constant_time.h"
#include "mbedtls/gcm.h"
#include "mbedtls/pkcs5.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/sha256.h"
#include <string.h>

bool vault_digest(const char *token,uint8_t digest[32]) {
    return mcp_token_valid(token) &&
        mbedtls_sha256((const unsigned char *)token,MCP_TOKEN_LEN,digest,0)==0;
}

static bool setup(mbedtls_gcm_context *ctx,const owner_vault_t *box,const char *password) {
    if (!password || !*password || strlen(password)>128) return false;
    // Domain separation from the stored login verifier, even if salts collide.
    unsigned char salt[32]="kubik-token-v1";
    memcpy(salt+16,box->salt,16);
    unsigned char key[32];
    int err=mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256,(const unsigned char *)password,
        strlen(password),salt,sizeof salt,100000,sizeof key,key);
    if (!err) err=mbedtls_gcm_setkey(ctx,MBEDTLS_CIPHER_ID_AES,key,256);
    mbedtls_platform_zeroize(key,sizeof key);
    return err==0;
}

bool vault_seal(owner_vault_t *box,const char *password,const char *token) {
    if (!vault_digest(token,box->digest)) return false;
    esp_fill_random(box->salt,sizeof box->salt);
    esp_fill_random(box->iv,sizeof box->iv);
    mbedtls_gcm_context ctx;
    mbedtls_gcm_init(&ctx);
    bool ok=setup(&ctx,box,password) &&
        !mbedtls_gcm_crypt_and_tag(&ctx,MBEDTLS_GCM_ENCRYPT,MCP_TOKEN_LEN,box->iv,sizeof box->iv,
            box->digest,sizeof box->digest,(const unsigned char *)token,box->ciphertext,sizeof box->tag,box->tag);
    mbedtls_gcm_free(&ctx);
    if (ok) box->mode=VAULT_SEALED;
    return ok;
}

bool vault_open(const owner_vault_t *box,const char *password,char token[65]) {
    mbedtls_gcm_context ctx;
    mbedtls_gcm_init(&ctx);
    token[MCP_TOKEN_LEN]=0;
    uint8_t digest[32];
    bool ok=box->mode==VAULT_SEALED && setup(&ctx,box,password) &&
        !mbedtls_gcm_auth_decrypt(&ctx,MCP_TOKEN_LEN,box->iv,sizeof box->iv,box->digest,sizeof box->digest,
            box->tag,sizeof box->tag,box->ciphertext,(unsigned char *)token) &&
        vault_digest(token,digest) && !mbedtls_ct_memcmp(digest,box->digest,sizeof digest);
    mbedtls_gcm_free(&ctx);
    if (!ok) mbedtls_platform_zeroize(token,65);
    return ok;
}
