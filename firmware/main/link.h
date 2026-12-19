#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Shared UI and audio paths have no remote session in the standalone image.
static inline uint32_t link_session(void) { return 0; }
static inline bool link_send_json(const char *json) { (void)json; return false; }
static inline bool link_send_json_in_session(const char *json, uint32_t session) {
    (void)json; (void)session; return false;
}
static inline const char *link_via(void) { return "none"; }
