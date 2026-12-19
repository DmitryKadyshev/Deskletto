#pragma once
#include "voice_config.h"
#define TRANSCRIPT_CAP 1921
bool voice_save(const cJSON *args);
bool voice_busy(void);
const char *voice_activity(int64_t *age);
bool voice_cancel_request(void);
bool voice_recording(void);
bool voice_transcribing(void);
bool voice_key(bool down);
bool voice_finish(void);
void voice_tick(void);
bool voice_say(const char *text);
void voice_status(char *out, size_t cap);
bool voice_cancelled(void);
typedef struct {
    const char *stage, *fallback;
    bool tts, sd;
    uint32_t file_bytes, download_ms, playback_start_ms;
    int http, tls, socket_error;
    uint32_t first_ms, window_ms, played_ms, gaps, gap_ms, total_ms;
    unsigned retries;
    const char *capture_end;
    uint32_t capture_ms;
} voice_diag_t;
const char *voice_request(const char *text, char *transcript, size_t cap, voice_diag_t *diag);
int capture_frames(void);
bool capture_decode(int frame, int16_t *pcm);
void push_event(const char *type, unsigned seq);
bool voice_claim_config(void);
void voice_release_config(void);
bool device_speech_busy(void);
bool voice_prepare(const char *text);
void voice_commit(bool show_card,bool notify);
void voice_playback_ready(unsigned duration_ms);
