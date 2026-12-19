#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "profile.h"

typedef enum {
    EMO_NEUTRAL = 0,
    EMO_HAPPY,
    EMO_JOY,
    EMO_LOVE,
    EMO_SAD,
    EMO_ANGRY,
    EMO_SURPRISED,
    EMO_CONFUSED,
    EMO_SLEEPY,
    EMO_THINKING,
    EMO_WINK,
    EMO_SHY,
    EMO_PROUD,
    EMO_DIZZY,
    EMO_COUNT
} emotion_t;

typedef enum {
    MODE_BOOT = 0,
    MODE_IDLE,       // ready, living idle behaviour
    MODE_LISTENING,  // capture gate open (key held)
    MODE_THINKING,   // transcribing / agent working
    MODE_SPEAKING,   // speech is audible
    MODE_SLEEP,      // screen resting
    MODE_SETUP,      // Wi-Fi setup portal active
    MODE_OFFLINE,    // Wi-Fi connected, but no server welcome handshake
} face_mode_t;

typedef enum {
    FEV_TAP = 0,   // x,y = touch point
    FEV_PET,       // long touch / stroke
    FEV_SHAKE,
    FEV_PICKUP,
    FEV_NOTIFY,    // proactive message arriving
    FEV_NOT_HEARD, // empty transcript
    FEV_FAIL,      // agent/voice failure
    FEV_WAKE,
    FEV_VOLUME,    // x = level 0..1
    FEV_TALK_START,
} face_event_t;

typedef enum { PACK_FACE, PACK_FIGURE } pack_kind_t;
typedef struct {
    const char *id;
    pack_kind_t kind;
    uint32_t actions;
} character_pack_t;

// One frame of the character layer. Captions, status and menus stay with the UI.
typedef struct {
    emotion_t emotion;
    face_mode_t mode;
    bool external;
    int action, gaze;
    float phase, speech, microphone;
} character_frame_t;

// A missing or incompatible choice never changes the user's requested pack.
// False means the built-in fallback was selected.
bool character_pack_resolve(const identity_profile_t *profile, const character_pack_t **selected);
