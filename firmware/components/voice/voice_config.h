#pragma once
#include "cJSON.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char base[129], model[65], key[257];
} provider_t;
typedef struct {
    provider_t stt, tts;
    char language[3], voice[49];
    int speed;
    // Appended to the existing blob. Zero keeps voice enabled on upgrade.
    uint8_t stt_off, tts_off;
} voice_config_t;

void voice_load(void);
// Caller holds the voice operation slot until the write completes.
bool voice_config_store(const cJSON *args);
char *voice_public_config(void);
const voice_config_t *voice_config(void);
