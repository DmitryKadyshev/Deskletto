#pragma once

#include <stdbool.h>
#include <stdint.h>

// Active recording only: 1200 ms queue separates DMA from the recording worker.
// NULL frame reports overflow once; callers must abort that turn, not accept gaps.
typedef void (*mic_delivery_frame_fn)(void *context, const int16_t *pcm, uint32_t epoch);

bool mic_delivery_start(mic_delivery_frame_fn deliver, void *context);
void mic_delivery_push(const int16_t *frame, uint32_t epoch);
// Capture must be stopped first. Drains accepted frames and joins before returning.
void mic_delivery_stop(void);
