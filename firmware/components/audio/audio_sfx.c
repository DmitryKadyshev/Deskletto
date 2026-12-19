#include "audio.h"
#include "audio_sfx.h"
#include "audio_levels.h"
#include <assert.h>
#include "tess_sound.h"
#include "esp_heap_caps.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
static SemaphoreHandle_t s_sfx_mtx;
static tess_sound_t *s_tess;
static float s_tess_position, s_tess_energy;

static bool lock_audible(void) {
    if (!s_sfx_mtx) return false;
    xSemaphoreTake(s_sfx_mtx, portMAX_DELAY);
    if (audio_levels_interface_enabled()) return true;
    xSemaphoreGive(s_sfx_mtx);
    return false;
}

void audio_sfx_quiet(void) {
    if (!s_sfx_mtx) return;
    xSemaphoreTake(s_sfx_mtx, portMAX_DELAY);
    if (s_tess) tess_sound_reset(s_tess);
    xSemaphoreGive(s_sfx_mtx);
}
void audio_tess_gesture(float x, float y) {
    s_tess_position = (x - 240) / 240;
    s_tess_energy = 1 - y / 480;
}
static void tess_event(sfx_t id, int index) {
    if (tess_sound_event_is_utterance(id) && (audio_mic_is_open() || audio_stream_playing())) return;
    if (!lock_audible()) return;
    if (s_tess) {
        tess_sound_event(s_tess, id, index, s_tess_position, s_tess_energy);
    }
    xSemaphoreGive(s_sfx_mtx);
    audio_kick();
}
void audio_tess_cue(tess_cue_t cue, float strength, float position) {
    if (!s_sfx_mtx) return;
    // The words of a mood (TC_CURIOUS on) are never said over the microphone or a spoken reply.
    if ((cue >= TC_CURIOUS || tess_sound_cue_is_utterance(cue)) && (audio_mic_is_open() || audio_stream_playing())) return;
    if (!lock_audible()) return;
    bool played = false;
    if (s_tess) {
        played = tess_sound_cue(s_tess, cue, strength, position);
    }
    xSemaphoreGive(s_sfx_mtx);
    if (played) audio_kick();
}

void audio_tess_tone(const tess_tone_t *tone) {
    if (!s_sfx_mtx || audio_mic_is_open() || audio_stream_playing()) return;
    if (!lock_audible()) return;
    bool played = s_tess && tess_sound_tone(s_tess, tone);
    xSemaphoreGive(s_sfx_mtx);
    if (played) audio_kick();
}

void audio_sfx(sfx_t id) {
    if ((unsigned)id < SFX_COUNT) tess_event(id, -1);
}

void audio_sfx_level(sfx_t id, int index) {
    if ((unsigned)id < SFX_COUNT) tess_event(id, index);
}

void audio_sfx_volume(int level) { audio_sfx_level(SFX_VOLUME, level - 1); }

bool audio_sfx_playing(void) {
    if (!lock_audible()) return false;
    bool active = s_tess && tess_sound_active(s_tess);
    xSemaphoreGive(s_sfx_mtx);
    return active;
}

static volatile int64_t s_self_until;  // us: own sounds audible until then
bool audio_self_audible(void) { return esp_timer_get_time() < s_self_until; }

// Mixes the SFX voices into acc.
void audio_sfx_mix(int32_t *acc, int n) {
    if (!lock_audible()) return;
    tess_sound_mix(s_tess, acc, n);
    xSemaphoreGive(s_sfx_mtx);

}

void audio_sfx_note_output(bool audible) {
    // Include queued DMA frames and room decay; muted frames never extend microphone suppression.
    if (audible) s_self_until = esp_timer_get_time() + 20000 + 60000 + 80000;
}


void audio_sfx_init(void) {
    s_sfx_mtx = xSemaphoreCreateMutex();
    s_tess = heap_caps_calloc(1, sizeof(*s_tess), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    assert(s_tess);
    tess_sound_reset(s_tess);
    tess_sound_seed(s_tess, esp_random());
}
