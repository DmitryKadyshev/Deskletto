#include "mic_delivery.h"

#include <stdatomic.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "tls_mem.h"
#include "ima_adpcm.h"

#define FRAMES 30
#define SAMPLES 960
#define STACK_BYTES 4096
typedef struct { uint32_t epoch; uint8_t ima[IMA_HEADER_BYTES + SAMPLES / 2]; } frame_t;
#define WORKSPACE_BYTES (FRAMES * sizeof(frame_t) + SAMPLES * sizeof(int16_t))
static frame_t *s_frames;
static int16_t *s_pcm;
static ima_state_t s_encoder;
// Only the active sender stack leases LP SRAM. The packed queue and its decode
// scratch share the existing TLS workspace and release it before playback.
static StackType_t *s_stack;
static StaticTask_t s_task_storage;
static TaskHandle_t s_task;
static StaticSemaphore_t s_done_storage;
static SemaphoreHandle_t s_done;
static atomic_uint s_read, s_write;
static atomic_bool s_stopping, s_failed;
static uint32_t s_failed_epoch, s_peak;
static mic_delivery_frame_fn s_deliver;
static void *s_context;

static void delivery_task(void *unused) {
    (void)unused;
    bool reported = false;
    for (;;) {
        unsigned read = atomic_load(&s_read), write = atomic_load(&s_write);
        if (atomic_load(&s_failed)) {
            if (!reported) { s_deliver(s_context, NULL, s_failed_epoch); reported = true; }
            atomic_store(&s_read, write);
        } else if (read != write) {
            frame_t *frame = &s_frames[read % FRAMES];
            ima_state_t decoder;
            ima_read_header(frame->ima, &decoder);
            ima_decode(&decoder, frame->ima + IMA_HEADER_BYTES, SAMPLES / 2, s_pcm);
            s_deliver(s_context, s_pcm, frame->epoch);
            atomic_store(&s_read, read + 1);
            continue;
        }
        if (atomic_load(&s_stopping)) {
            if (atomic_load(&s_read) == atomic_load(&s_write)) break;
            continue;
        }
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
    xSemaphoreGive(s_done);
    vTaskSuspend(NULL); // Owner deletes and frees the static stack after the join.
}

static void release_buffers(void) {
    // Called only after the worker joined, or before it could start.
    if (s_frames) {
        memset(s_frames, 0, WORKSPACE_BYTES);
        tls_mem_capture_release();
    }
    s_frames = NULL; s_pcm = NULL;
    heap_caps_free(s_stack); s_stack = NULL;
}

static bool reserve_queue(void) {
    // A previous TLS operation may briefly own the workspace.
    for (int retry = 0; retry < 10 && !s_frames; retry++) {
        s_frames = tls_mem_capture_take(WORKSPACE_BYTES);
        if (!s_frames) vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (!s_frames) return false;
    s_pcm = (int16_t *)(s_frames + FRAMES);
    return true;
}

bool mic_delivery_start(mic_delivery_frame_fn deliver, void *context) {
    if (s_task) return false;
    if (!reserve_queue()) return false;
    s_encoder = (ima_state_t){0};
    s_stack = heap_caps_malloc(STACK_BYTES, MALLOC_CAP_RTCRAM | MALLOC_CAP_8BIT);
    if (!s_stack) { release_buffers(); return false; }
    atomic_store(&s_read, 0); atomic_store(&s_write, 0);
    atomic_store(&s_stopping, false); atomic_store(&s_failed, false);
    s_deliver = deliver; s_context = context; s_peak = 0;
    s_done = xSemaphoreCreateBinaryStatic(&s_done_storage);
    s_task = xTaskCreateStatic(delivery_task, "mic_send", STACK_BYTES, NULL, 7, s_stack, &s_task_storage);
    if (!s_task) { release_buffers(); return false; }
    return true;
}

void mic_delivery_push(const int16_t *pcm, uint32_t epoch) {
    if (!s_task || atomic_load(&s_stopping) || atomic_load(&s_failed)) return;
    unsigned write = atomic_load(&s_write), read = atomic_load(&s_read);
    if (!pcm || write - read == FRAMES) {
        s_failed_epoch = epoch;
        atomic_store(&s_failed, true);
    } else {
        frame_t *frame = &s_frames[write % FRAMES];
        frame->epoch = epoch;
        ima_encode(&s_encoder, pcm, SAMPLES, frame->ima);
        atomic_store(&s_write, write + 1);
        if (write + 1 - read > s_peak) s_peak = write + 1 - read;
    }
    xTaskNotifyGive(s_task);
}

void mic_delivery_stop(void) {
    if (!s_task) return;
    atomic_store(&s_stopping, true);
    xTaskNotifyGive(s_task);
    xSemaphoreTake(s_done, portMAX_DELAY);
    ESP_LOGI("audio", "mic delivery peak=%ums stack-free=%u", (unsigned)(s_peak * 40),
             (unsigned)uxTaskGetStackHighWaterMark(s_task));
    vTaskDelete(s_task); s_task = NULL;
    release_buffers();
}
