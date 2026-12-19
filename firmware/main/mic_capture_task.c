#include "mic_capture_task.h"

#include "esp_log.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "audio";

void mic_capture_task(void *arg) {
    const mic_task_config_t *cfg = arg;
    // CPU-only scratch is fully overwritten before delivery; preserve DMA RAM for Wi-Fi.
    static RTC_NOINIT_ATTR int16_t raw[4 * 240];
    static RTC_NOINIT_ATTR int16_t voice[960];
    int32_t dc = 0;
    int filled = 0;
    int failed_starts = 0;
    uint32_t frame_epoch = 0;
    while (1) {
        bool requested = cfg->requested(cfg->context);
        if (!cfg->sync(cfg->context, requested)) {
            if (requested && ++failed_starts >= 3) {
                ESP_LOGE(TAG, "microphone start failed; waiting for PTT retry");
                ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            } else vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        failed_starts = 0;
        if (!requested) {
            filled = 0;
            dc = 0;
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            continue;
        }
        uint32_t epoch = cfg->epoch(cfg->context);
        if (epoch != frame_epoch) { filled = 0; dc = 0; frame_epoch = epoch; }
        size_t bytes = cfg->slots * cfg->chunk_samples * sizeof(raw[0]);
        if (!cfg->read(cfg->context, true, raw, bytes, cfg->timeout_ms)) {
            vTaskDelay(1);
            continue;
        }
        if (!cfg->requested(cfg->context) || epoch != cfg->epoch(cfg->context)) { filled = 0; continue; }
        for (int i = 0; i < cfg->chunk_samples; i++)
            voice[filled + i] = raw[cfg->slots * i + cfg->voice_slot];
        filled += cfg->chunk_samples;
        if (filled == cfg->frame_samples) {
            cfg->deliver(cfg->context, voice, &dc, frame_epoch);
            filled = 0;
            // Bound DMA backlog draining; the single core must also run IDLE.
            vTaskDelay(1);
        }
    }
}
