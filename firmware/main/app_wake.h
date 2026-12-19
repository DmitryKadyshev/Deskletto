#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "app_voice.h"
void app_wake_init(void);
void app_wake_tick(void);
void app_wake_suspend(void);
void app_wake_transport_busy(bool busy);
void app_wake_configuration_busy(bool busy);
void app_wake_event(uint32_t epoch);
void app_wake_end_event(int turn, int reason);
void app_wake_abort(bool tell_server);
void app_wake_recording_stop(void);
uint32_t app_wake_session(void);
bool app_wake_recording(void);
bool app_wake_listening(void);
uint32_t app_wake_max_us(void);
uint8_t app_wake_probability(void);
uint8_t app_wake_peak_probability(void);
uint32_t app_wake_average_us(void);
