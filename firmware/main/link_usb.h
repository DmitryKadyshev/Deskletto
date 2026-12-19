#pragma once

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// USB configuration accepts bounded JSON only.
#define LINK_USB_REQUEST_MAX 4096
#define LINK_USB_CONFIG_REPLY_CAP 6144

enum {
    F_LOG = 0x10,
    F_CONFIG = 0x21,
    F_CONFIG_REPLY = 0x22,
};

typedef void (*usb_config_handler_t)(const char *json, size_t len, char *reply, size_t cap);
bool link_usb_host_present(void);
void link_usb_start(usb_config_handler_t handler);
uint8_t link_usb_crc8(uint8_t crc, const uint8_t *data, size_t len);
bool link_usb_frame(uint8_t type, const void *first, size_t first_len,
                    const void *second, size_t second_len);
// Log output: framed while a bridge listens, plain text for a serial monitor.
int link_usb_log_vprintf(const char *fmt, va_list ap);
