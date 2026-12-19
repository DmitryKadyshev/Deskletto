#include "mic_capture_task.h"
#include <assert.h>
#include <stdio.h>

#define ESP_LOGE(...) assert(0)
#define RTC_NOINIT_ATTR
#define ulTaskNotifyTake(...) return
#define vTaskDelay(...) ((void)0)

/* PRODUCTION_CAPTURE */

static int chunks, deliveries;
static uint32_t current_epoch = 1;

static bool requested(void *ctx) { (void)ctx; return deliveries == 0; }
static bool sync_capture(void *ctx, bool want) { (void)ctx; (void)want; return true; }
static uint32_t epoch(void *ctx) { (void)ctx; return current_epoch; }

static bool read_slots(void *ctx, bool permitted, void *buffer, size_t bytes, uint32_t timeout) {
    (void)ctx;
    assert(permitted && timeout == 20 && bytes == 4 * 240 * sizeof(int16_t));
    assert(++chunks <= 7);
    if (chunks == 2) current_epoch++; // Close and reopen while a DMA read is in flight.
    if (chunks == 3) return false;
    int16_t *raw = buffer;
    for (int i = 0; i < 240; i++) {
        raw[4*i] = (chunks - 4) * 240 + i;
        raw[4*i+1] = raw[4*i+2] = raw[4*i+3] = -1;
    }
    return true;
}

static void receive(void *ctx, int16_t *pcm, int32_t *dc, uint32_t frame_epoch) {
    (void)ctx;
    assert(*dc == 0 && frame_epoch == 2 && chunks == 7);
    for (int i = 0; i < 960; i++) assert(pcm[i] == i);
    deliveries++;
}

int main(void) {
    mic_task_config_t cfg = {
        .requested = requested, .sync = sync_capture, .read = read_slots, .epoch = epoch,
        .deliver = receive, .slots = 4, .chunk_samples = 240, .frame_samples = 960,
        .voice_slot = 0, .timeout_ms = 20,
    };
    mic_capture_task(&cfg);
    assert(deliveries == 1);
    puts("KEY capture: MIC1 only, stale chunks discarded across recordings, read retry passed");
}
