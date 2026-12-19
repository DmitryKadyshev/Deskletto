#include "assets.h"

#include <string.h>
#include "esp_log.h"
#include "esp_partition.h"

// KAST stores a directory of 32-byte entries after the eight-byte header.
// Read the directory once at startup and keep only the model mapped.
typedef struct {
    char name[24];
    uint32_t offset, length;
} entry_t;

static const uint8_t *model;
static uint32_t model_size;

static bool map_model(const esp_partition_t *part, uint32_t count) {
    const uint32_t end = 8 + count * sizeof(entry_t);
    if (end > part->size) return false;
    for (uint32_t i = 0; i < count; ++i) {
        entry_t entry;
        if (esp_partition_read(part, 8 + i * sizeof(entry), &entry, sizeof(entry)) != ESP_OK) return false;
        if (strncmp(entry.name, "wake/tessa", sizeof(entry.name))) continue;
        if (entry.offset < end || entry.offset >= part->size || !entry.length ||
            entry.length > part->size - entry.offset || entry.offset % 4) return false;
        esp_partition_mmap_handle_t handle;
        const void *data;
        if (esp_partition_mmap(part, entry.offset, entry.length, ESP_PARTITION_MMAP_DATA, &data, &handle) != ESP_OK)
            return false;
        model = data;
        model_size = entry.length;
        return true;
    }
    return false;
}

bool assets_init(void) {
    if (model) return true;
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "assets");
    struct { char magic[4]; uint32_t count; } header;
    if (!part || esp_partition_read(part, 0, &header, sizeof(header)) != ESP_OK ||
        memcmp(header.magic, "KAST", 4) != 0 || !header.count || header.count > 1024) return false;
    if (!map_model(part, header.count)) {
        ESP_LOGW("assets", "Wake model unavailable");
    }
    return true;
}

const uint8_t *assets_data(const char *name, uint32_t *bytes) {
    bool found = name && !strcmp(name, "wake/tessa") && model;
    if (bytes) *bytes = found ? model_size : 0;
    return found ? model : NULL;
}
