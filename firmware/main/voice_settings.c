#include "voice_local.h"

bool voice_save(const cJSON *args) {
    if (!voice_claim_config()) return false;
    bool ok = voice_config_store(args);
    voice_release_config();
    return ok;
}
