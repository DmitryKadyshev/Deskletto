#pragma once
#include <stddef.h>
#include <stdint.h>
#define MBEDTLS_MD_SHA256 8
int mbedtls_pkcs5_pbkdf2_hmac_ext(int md_type, const unsigned char *password, size_t password_length,
                              const unsigned char *salt, size_t salt_length,
                              uint32_t iterations, uint32_t key_length, unsigned char *output);
