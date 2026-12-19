#pragma once
// Exercise the firmware's authenticated encryption calls using host OpenSSL.
#include <assert.h>
#include <openssl/evp.h>
#include <string.h>
#define MBEDTLS_CIPHER_ID_AES 1
#define MBEDTLS_GCM_ENCRYPT 1
typedef struct { unsigned char key[32]; } mbedtls_gcm_context;
static inline void mbedtls_gcm_init(mbedtls_gcm_context *c) { memset(c,0,sizeof *c); }
static inline void mbedtls_gcm_free(mbedtls_gcm_context *c) { OPENSSL_cleanse(c,sizeof *c); }
static inline int mbedtls_gcm_setkey(mbedtls_gcm_context *c,int cipher,const unsigned char *key,int bits) {
    assert(cipher==MBEDTLS_CIPHER_ID_AES && bits==256);
    memcpy(c->key,key,32);
    return 0;
}
static inline int mbedtls_gcm_crypt_and_tag(mbedtls_gcm_context *c,int mode,size_t n,
        const unsigned char *iv,size_t iv_n,const unsigned char *aad,size_t aad_n,
        const unsigned char *input,unsigned char *out,size_t tag_n,unsigned char *tag) {
    assert(mode==MBEDTLS_GCM_ENCRYPT && iv_n==12 && tag_n==16);
    EVP_CIPHER_CTX *ctx=EVP_CIPHER_CTX_new();
    int len;
    assert(ctx && EVP_EncryptInit_ex(ctx,EVP_aes_256_gcm(),NULL,c->key,iv));
    assert(EVP_EncryptUpdate(ctx,NULL,&len,aad,aad_n));
    assert(EVP_EncryptUpdate(ctx,out,&len,input,n));
    assert(EVP_EncryptFinal_ex(ctx,out+len,&len));
    assert(EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_GET_TAG,tag_n,tag));
    EVP_CIPHER_CTX_free(ctx);
    return 0;
}
static inline int mbedtls_gcm_auth_decrypt(mbedtls_gcm_context *c,size_t n,
        const unsigned char *iv,size_t iv_n,const unsigned char *aad,size_t aad_n,
        const unsigned char *tag,size_t tag_n,const unsigned char *input,unsigned char *out) {
    assert(iv_n==12 && tag_n==16);
    EVP_CIPHER_CTX *ctx=EVP_CIPHER_CTX_new();
    int len;
    assert(ctx && EVP_DecryptInit_ex(ctx,EVP_aes_256_gcm(),NULL,c->key,iv));
    assert(EVP_DecryptUpdate(ctx,NULL,&len,aad,aad_n));
    assert(EVP_DecryptUpdate(ctx,out,&len,input,n));
    assert(EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_SET_TAG,tag_n,(void *)tag));
    int ok=EVP_DecryptFinal_ex(ctx,out+len,&len);
    EVP_CIPHER_CTX_free(ctx);
    return ok==1 ? 0 : -1;
}
