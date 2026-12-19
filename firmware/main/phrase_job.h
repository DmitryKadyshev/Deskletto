#pragma once
#include "phrase_store.h"
const char *phrase_download(const phrase_file_t *file,const char *text);
bool phrase_play(unsigned bytes);
bool phrase_start(unsigned mask,bool scan,bool rebuild);
void phrase_stop(void);
bool phrase_diagnostic(int slot);
const char *phrase_diagnostic_status(void);
const char *phrase_notice_result(unsigned event);
bool phrase_generating(void);
char *phrase_report(void);
bool notice_begin(phrase_event_t event,bool sound);
void phrase_signal(phrase_event_t event);
