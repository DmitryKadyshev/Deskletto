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
static inline bool link_send_mic_in_session(uint8_t tag, const int16_t *pcm, size_t len,
                                            uint32_t session, const uint8_t *ima) {
    (void)tag; (void)pcm; (void)len; (void)session; (void)ima; return false;
}
static inline bool link_send_duplex_in_session(uint8_t turn, const uint8_t *ima, uint32_t session) {
    (void)turn; (void)ima; (void)session; return false;
}
static inline const char *link_via(void) { return "none"; }
