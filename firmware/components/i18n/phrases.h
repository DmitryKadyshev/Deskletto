#pragma once
#include "ui_text.h"
#include <stdbool.h>
#include <stdint.h>
typedef enum {
    PH_WIFI_LOST, PH_WIFI_BACK, PH_TOKEN, PH_PASSWORD, PH_EMPTY, PH_STT,
    PH_EVENTS
} phrase_event_t;
enum { PH_COUNT=PH_EVENTS*2, PH_ALL=(1u<<PH_COUNT)-1 };
typedef struct {
    const char *code, *emotion;
} phrase_entry_t;

const phrase_entry_t *phrase_entry(unsigned slot);
const char *phrase_text(unsigned slot,ui_language_t language);
bool phrase_name(unsigned slot,ui_language_t language,char name[13]);
int phrase_choose(phrase_event_t event,unsigned ready,int previous,unsigned random);
