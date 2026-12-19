// Run the real worker synchronously at join so queue capacity and overflow are deterministic.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mic_delivery.h"
#include "ima_adpcm.h"

typedef int StackType_t, StaticTask_t, StaticSemaphore_t;
typedef int *TaskHandle_t, *SemaphoreHandle_t;
static void (*worker)(void *);
static bool busy, no_stack, leased;
static unsigned delays;
static void *workspace;
static size_t size;
static void *tls_mem_capture_take(size_t bytes) {
    if (busy) return NULL;
    assert(!leased);
    leased = true;
    size = bytes;
    return workspace = malloc(bytes);
}
static void tls_mem_capture_release(void) {
    assert(leased);
    for (size_t i = 0; i < size; i++) assert(!((unsigned char *)workspace)[i]);
    free(workspace);
    leased = false;
}
static void join(int *done) {
    assert(!*done && worker);
    worker(NULL);
    assert(*done);
}
#define heap_caps_malloc(bytes,flags) (no_stack ? NULL : malloc(bytes))
#define heap_caps_free free
#define xTaskCreateStatic(fn,name,bytes,arg,priority,stack,storage) (worker = fn, storage)
#define xSemaphoreCreateBinaryStatic(storage) (*(storage) = 0, storage)
#define xSemaphoreTake(done,timeout) join(done)
#define xSemaphoreGive(done) (*(done) = 1)
#define ulTaskNotifyTake(...) abort()
#define xTaskNotifyGive(task) assert(task)
#define vTaskDelete(task) assert(task)
#define vTaskDelay(...) delays++
#define vTaskSuspend(task) ((void)0)
#define ESP_LOGI(...) ((void)0)

/* PRODUCTION_DELIVERY */

static unsigned received, errors;
static void sink(void *context, const int16_t *pcm, uint32_t epoch) {
    assert(context == &received);
    if (!pcm) {
        assert(epoch == 31);
        errors++;
        return;
    }
    assert(epoch == ++received);
    assert(abs(pcm[959] - (int)epoch * 100) < 10);
}
static bool start(void) { return mic_delivery_start(sink, &received); }
static void push(unsigned count) {
    int16_t pcm[960];
    for (unsigned i = 1; i <= count; i++) {
        for (int j = 0; j < 960; j++) pcm[j] = (int16_t)(100 * i);
        mic_delivery_push(pcm, i);
    }
}
int main(void) {
    busy = true;
    assert(!start() && delays == 10 && !leased);
    busy = false;
    no_stack = true;
    assert(!start() && !leased);
    no_stack = false;
    assert(start() && !start());
    push(30);
    mic_delivery_stop();
    assert(received == 30 && !errors && !leased);
    assert(start());
    push(32);
    mic_delivery_stop();
    assert(received == 30 && errors == 1 && !leased);
    received = 0;
    assert(start());
    push(1);
    mic_delivery_stop();
    assert(received == 1 && errors == 1 && !leased);
    puts("KEY queue: bounded allocation, ordered drain, overflow and reuse passed");
}
