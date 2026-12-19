#include "link_mic.h"
#include "ima_adpcm.h"
#include <string.h>

static uint8_t frame[2 + 2 * (IMA_HEADER_BYTES + 960 / 2)];

const uint8_t *link_mic_duplex_preroll(const int16_t *pcm) {
    ima_state_t encoder = {0};
    ima_encode(&encoder, pcm, 960, frame + 2);
    memset(frame + 2 + IMA_HEADER_BYTES + 960 / 2, 0, IMA_HEADER_BYTES + 960 / 2);
    return frame + 2;
}
