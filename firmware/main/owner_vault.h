#pragma once
#include <stdint.h>
#include <stdbool.h>

// The verifier authenticates an agent without unlocking the encrypted copy.
// USB can install a verifier without knowing the owner's password.
enum { VAULT_EMPTY, VAULT_USB, VAULT_SEALED };
typedef struct {
    uint8_t mode, digest[32], salt[16], iv[12], tag[16], ciphertext[64];
} owner_vault_t;

bool vault_digest(const char *token,uint8_t digest[32]);
bool vault_seal(owner_vault_t *box,const char *password,const char *token);
bool vault_open(const owner_vault_t *box,const char *password,char token[65]);
