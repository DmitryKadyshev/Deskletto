#pragma once
#include <stdint.h>
#include <stdbool.h>

// One HTTP worker creates attempts. Only the GPIO task confirms them.
bool owner_pair_begin(int code, uint32_t now);
int owner_pair_current(uint32_t now);
void owner_pair_cancel(void);
void owner_pair_visible(int code);
bool owner_pair_buttons(bool boot, bool key, bool available, uint32_t now);
bool owner_pair_take(int code, uint32_t now);
