#include "face_internal.h"

_Static_assert(ML_COUNT_ACTION < 32, "Action mask exhausted");
static const character_pack_t builtin = {
    .id = "mascot", .kind = PACK_FACE, .actions = (1u << ML_COUNT_ACTION) - 1
};

bool character_pack_resolve(const identity_profile_t *profile, const character_pack_t **selected) {
    // Pack IDs never turn into paths. Only compiled assets are available today.
    if (!selected) return false;
    *selected = &builtin;
    if (!profile || profile->schema != PROFILE_SCHEMA) return false;
    return !profile->pack_id[0] || !strncmp(profile->pack_id, builtin.id, sizeof profile->pack_id);
}

static bool show_overlay(const face_t *f) {
    bool visible=f->mode==MODE_IDLE || f->mode==MODE_OFFLINE || f->mode==MODE_SPEAKING;
    return f->mascot_overlay.active && visible && !f->rub_in.down && (!f->card_n || f->speech_card);
}

static int available_action(const character_pack_t *pack, int action) {
    if (!pack || (unsigned)action >= ML_COUNT_ACTION) return ML_NONE;
    return (pack->actions & (1u << action)) ? action : ML_NONE;
}

character_frame_t character_frame(const face_t *f) {
    const mascot_overlay_t *o = &f->mascot_overlay;
    bool external = show_overlay(f);
    return (character_frame_t) {
        .mode = f->mode,
        .external = external,
        .emotion = external && (unsigned)o->emotion < EMO_COUNT ? (emotion_t)o->emotion : f->emotion,
        .action = external ? available_action(f->pack, o->action) : ML_NONE,
        .gaze = external ? o->gaze : -1,
        .phase = external ? clampf(o->phase, 0, 1) : 0,
        .speech = clampf(f->talk_open, 0, 1),
        .microphone = clampf(f->listen_lvl, 0, 1),
    };
}

bool character_react(face_t *f, face_event_t ev) {
    if (!f->life.initialized) ml_init(&f->life,f->rng);
    if (ev==FEV_TAP) {
        float gap=f->life.tap_gap;
        ml_event(&f->life,ML_TAP);
        if(f->life.taps>12) { face_set_emotion(f,EMO_ANGRY,2.f); return true; }
        if(gap<.35f && f->life.taps>=2 && f->life.taps<5) { face_set_emotion(f,EMO_SURPRISED,1.f); return true; }
    } else if(ev==FEV_PET) ml_event(&f->life,ML_PET);
    else if(ev==FEV_SHAKE) ml_event(&f->life,ML_SHAKE);
    else if(ev==FEV_PICKUP) ml_event(&f->life,ML_PICKUP);
    return false;
}
