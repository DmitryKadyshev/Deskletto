#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

// Owner credential record in NVS namespace "kubik", key "owner_v1".
// Missing means first binding is allowed; damaged or unreadable never is.
typedef enum {
    OWNER_STATE_MISSING = 0,  // No record: first physical binding may create one.
    OWNER_STATE_OK,           // Record present and verifiable.
    OWNER_STATE_CORRUPT,      // Record damaged, wrong version or too short.
    OWNER_STATE_IO,           // NVS or crypto failure; state stays unknown.
} owner_state_t;

owner_state_t owner_state(void);
esp_err_t owner_load(void);
esp_err_t owner_check_password(const char *password);
esp_err_t owner_change_password(const char *current,const char *next);
esp_err_t owner_token_load(uint8_t digest[32],bool *present);
esp_err_t owner_token_usb(const char *token);
esp_err_t owner_token_store(const char *password,const char *token,bool replace);
esp_err_t owner_token_read(const char *password,char token[65]);
