#pragma once
#include "phrases.h"
#include "voice_config.h"

typedef struct {
    char path[32];
    uint8_t key[32];
} phrase_file_t;

bool phrase_file(phrase_file_t *file,unsigned slot,ui_language_t locale,const voice_config_t *v);
// Successful open owns the SD lease until phrase_close.
unsigned phrase_open(const phrase_file_t *file);
void phrase_close(void);
const char *phrase_begin(const phrase_file_t *file);
bool phrase_end(const phrase_file_t *file,bool commit);
bool phrase_auth_audio(void);
bool phrase_set_auth_audio(bool enabled);
const char *phrase_check(const phrase_file_t *file);

bool speech_key(uint8_t *key,const char *text,const char *language,const voice_config_t *v);
bool reply_enabled(void);
int reply_setting(const cJSON *args);
unsigned reply_open(const uint8_t *key);
void reply_save(const uint8_t *key);
