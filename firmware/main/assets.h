#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
bool assets_init(void);
const uint8_t *assets_data(const char *name, uint32_t *bytes);

#ifdef __cplusplus
}
#endif
