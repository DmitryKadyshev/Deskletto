#pragma once
#include <stdint.h>

// In-memory identity only. Network hostnames, voices and language preferences
// have their own owners. Never serialize the raw struct as an NVS record.
enum { PROFILE_SCHEMA = 1 };
typedef enum { GENDER_NEUTRAL, GENDER_FEMALE, GENDER_MALE } profile_gender_t;
typedef struct {
    uint8_t schema;
    profile_gender_t gender;
    char display_name[49]; // Empty means no personal name.
    char pack_id[33];      // Empty means the built-in appearance.
} identity_profile_t;

extern const identity_profile_t default_profile;
