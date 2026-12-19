#include "owner_store_stubs.h"
#include "owner_vault.h"

static void expect_state(owner_state_t expected) { assert(owner_state() == expected); }

static void check_reprovisioning(const char *original) {
    char value[65];
    uint8_t digest[32];
    bool present;
    assert(owner_token_usb(NULL)==ESP_OK && owner_token_load(digest,&present)==ESP_OK && !present);
    assert(owner_token_usb(original)==ESP_OK && owner_token_load(digest,&present)==ESP_OK && present);
    assert(!*saved_token && owner_token_read("new-password",value)==ESP_ERR_INVALID_STATE);
    // Previous owner_v1 layout. Successful login migrates the existing USB token.
    saved.data[0]=1;
    saved.size=56;
    strcpy(saved_token,original);
    assert(owner_load()==ESP_OK && owner_state()==OWNER_STATE_OK);
    assert(owner_check_password("bad")!=ESP_OK && *saved_token);
    assert(owner_check_password("new-password")==ESP_OK && !*saved_token);
    assert(owner_token_read("new-password",value)==ESP_OK && !strcmp(value,original));
}

static void encrypted_tokens(void) {
    char original[65], value[65];
    uint8_t digest[32], expected[32];
    bool present;
    memset(original,'b',64);
    original[64]=0;
    assert(owner_token_usb(original)==ESP_OK);
    assert(owner_change_password(NULL,"first-pass")==ESP_OK);
    assert(!*saved_token && owner_load()==ESP_OK);
    memset(saved_token,'c',64); // interrupted cleanup, obsolete USB key
    assert(owner_load()==ESP_OK && !*saved_token);
    assert(owner_token_load(digest,&present)==ESP_OK && present);
    assert(vault_digest(original,expected) && !memcmp(digest,expected,32));
    for (size_t i=0;i+64<=saved.size;i++) assert(memcmp(saved.data+i,original,64));
    assert(owner_token_read("wrong-pass",value)!=ESP_OK && !value[0]);
    assert(owner_token_read("first-pass",value)==ESP_OK && !strcmp(original,value));
    assert(owner_change_password("first-pass","new-password")==ESP_OK);
    assert(owner_token_read("first-pass",value)!=ESP_OK && !value[0]);
    assert(owner_token_read("new-password",value)==ESP_OK && !strcmp(original,value));
    saved.data[saved.size-4]^=1;
    assert(owner_token_read("new-password",value)!=ESP_OK && !value[0]);
    assert(owner_change_password("new-password","third-pass")!=ESP_OK);
    saved.data[saved.size-4]^=1;
    check_reprovisioning(original);
}

int main(void) {
    // Clean memory: missing record allows first binding.
    expect_state(OWNER_STATE_CORRUPT);
    assert(owner_load() == ESP_OK && owner_state() == OWNER_STATE_MISSING);

    // Wrong inputs never create a record.
    assert(owner_check_password("x") == ESP_ERR_INVALID_STATE);
    assert(owner_change_password(NULL,"") == ESP_ERR_INVALID_ARG);
    char long_password[200];
    memset(long_password, 'a', sizeof long_password - 1); long_password[sizeof long_password - 1] = 0;
    assert(owner_change_password(NULL,long_password) == ESP_ERR_INVALID_ARG);
    assert(!saved_present && owner_state() == OWNER_STATE_MISSING);

    // First write, reload and verification.
    assert(owner_change_password(NULL,"correct horse") == ESP_OK);
    assert(saved_present && owner_state() == OWNER_STATE_OK);
    assert(owner_load() == ESP_OK && owner_state() == OWNER_STATE_OK);
    assert(owner_check_password("correct horse") == ESP_OK);
    assert(owner_check_password("Correct horse") == ESP_ERR_INVALID_RESPONSE);
    assert(owner_check_password("correct hor") == ESP_ERR_INVALID_RESPONSE);

    assert(owner_change_password(NULL,"admin") == ESP_ERR_INVALID_ARG);
    assert(owner_check_password(NULL) == ESP_ERR_INVALID_ARG);
    fail_crypto = true;
    assert(owner_check_password("correct horse") == ESP_FAIL);
    assert(owner_change_password("correct horse","another") == ESP_FAIL);
    fail_crypto = false;
    // Unique salt: two writes with the same password derive different hashes.
    nvs_blob_t first = saved;
    assert(owner_change_password("correct horse","correct horse") == ESP_OK);
    assert(memcmp(first.data, saved.data, saved.size));

    // Interrupted write: RAM keeps the previous record and the store is intact.
    nvs_blob_t before = saved;
    fail_commit = true;
    assert(owner_change_password("correct horse","new password") != ESP_OK);
    fail_commit = false;
    assert(owner_state() == OWNER_STATE_OK);
    assert(!memcmp(before.data, saved.data, saved.size) && before.size == saved.size);
    assert(owner_check_password("correct horse") == ESP_OK);
    assert(owner_check_password("new password") == ESP_ERR_INVALID_RESPONSE);

    // Damage and read errors are distinct from missing.
    saved.data[0] ^= 0xFF;  // wrong version byte
    assert(owner_load() == ESP_OK && owner_state() == OWNER_STATE_CORRUPT);
    assert(owner_check_password("correct horse") == ESP_ERR_INVALID_STATE);
    saved.data[0] = 1; saved.size = 8;  // truncated record
    assert(owner_load() == ESP_OK && owner_state() == OWNER_STATE_CORRUPT);
    saved.size = 511; saved.data[0] = 1;  // oversized buffer is still damaged
    assert(owner_load() == ESP_OK && owner_state() == OWNER_STATE_CORRUPT);

    saved_present = false; saved.size = 0;
    fail_open = true;
    assert(owner_load() == ESP_ERR_NVS_OPEN_FAILED && owner_state() == OWNER_STATE_IO);
    fail_open = false; ready = false;
    assert(owner_load() == ESP_ERR_INVALID_STATE && owner_state() == OWNER_STATE_IO);
    ready = true;
    assert(owner_load() == ESP_OK && owner_state() == OWNER_STATE_MISSING);

    // Erase-while-writing double: commit reports success but the record
    // vanishes; report failure before acknowledging the change.
    erase_after_write = true;
    assert(owner_change_password(NULL,"ghost") != ESP_OK);
    expect_state(OWNER_STATE_IO);
    erase_after_write = false;
    assert(owner_load() == ESP_OK && owner_state() == OWNER_STATE_MISSING);

    encrypted_tokens();
    puts("Owner credentials: missing, salt, wrong password, interrupted write, damage, IO passed");
    return 0;
}
