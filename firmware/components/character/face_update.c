#include "face_internal.h"

// ---------------------------------------------------------------- update

static void spring_step(face_t *f, float dt) {
    // Semi-implicit Euler is unstable for the stiffest facial springs at a
    // 100ms display stall. Integrate the full elapsed interval in bounded steps.
    int steps = (int)ceilf(dt * 120.f);
    if (steps < 1) steps = 1;
    float step = dt / steps;
    for (int i = 0; i < FACE_NP; i++) {
        float w = 17.f, z = 0.6f;
        if (i == P_LOOKX || i == P_LOOKY) {
            w = 24.f;
            z = 0.8f;
        } else if (i >= P_CR && i <= P_CB) {
            w = 7.f;
            z = 1.f;
        } else if (i == P_LTL || i == P_LTR) {
            w = 26.f;
            z = 0.85f;
        } else if (i == P_HEART || i == P_SLEEPEYE || i == P_DIM) {
            w = 10.f;
            z = 1.f;
        }
        float x = f->cur.v[i], v = f->vel.v[i];
        for (int n = 0; n < steps; n++) {
            float a = w * w * (f->target.v[i] - x) - 2.f * z * w * v;
            v += a * step;
            x += v * step;
        }
        f->cur.v[i] = x;
        f->vel.v[i] = v;
    }
}

static float advance_face_clock(face_t *f, float dt) {
    f->qr_t += dt;
    if (dt > 0.1f) dt = 0.1f;
    f->t += dt;
    f->mode_t += dt;
    f->idle_t += dt;
    return dt;
}

static void decay_positive(float *value, float dt) {
    if (*value > 0) *value -= dt;
}

static void update_mode_timers(face_t *f, float dt) {
    if (f->mode == MODE_BOOT) {
        f->boot_t += dt;
        if (f->boot_t > 1.2f) face_set_mode(f, MODE_IDLE);
    }
    if (f->emotion_left > 0) {
        f->emotion_left -= dt;
        if (f->emotion_left <= 0) {
            f->emotion = EMO_NEUTRAL;
            f->emotion_left = -1;
        }
    }
}

static void update_short_timers(face_t *f, float dt) {
    for (int i = 0; i < 2; i++)
        decay_positive(&f->poke_eye_t[i], dt);
    decay_positive(&f->notify_t, dt);
    if (f->bub_icon) {
        f->bub_t += dt;
        if (f->bub_left > 0 && (f->bub_left -= dt) <= 0) f->bub_icon = BUB_NONE;
    }
    decay_positive(&f->dizzy_t, dt);
    decay_positive(&f->power_reaction_t, dt);
    if (f->mode == MODE_SPEAKING || f->mode == MODE_LISTENING || f->mode == MODE_THINKING) f->power_reaction_t=0;
    decay_positive(&f->volume_show, dt);
    card_update(f, dt);
    f->menu.k = clampf(f->menu.k + (f->menu.open ? dt : -dt) / 0.5f, 0, 1);
    f->menu.pressed_t += dt;
    f->agent.view_elapsed = fminf(1.f, f->agent.view_elapsed + dt);
    agent_menu_tick(&f->agent, dt);
    f->status.enter = fminf(1.f, f->status.enter + dt);
    f->journal.enter = fminf(1.f, f->journal.enter + dt);
    if (f->agent.open && f->agent.view == AGENT_VIEW_GUIDE && f->agent.guide_elapsed < 1.f)
        f->agent.guide_elapsed = fminf(1.f, f->agent.guide_elapsed + dt);
}

static void update_corner_indicators(face_t *f, float dt) {
    if (f->cron_due >= 0 && f->cron_due < f->t - 5) f->cron_due = -1;  // due and gone: the server tells what is next
    bool cron_on = (f->cron_running > 0 || f->cron_due >= 0) && !f->menu.open && f->mode != MODE_SETUP;
    bool offline_on = f->offline_icon && !f->menu.open && f->mode != MODE_SETUP;
    f->offline_k = clampf(f->offline_k + (offline_on ? dt : -dt) / 0.3f, 0, 1);
    if (offline_on) cron_on = false;  // the corner is the connection's now (cron news is stale anyway)
    f->cron_k = clampf(f->cron_k + (cron_on ? dt : -dt) / 0.3f, 0, 1);
}

static void update_blink(face_t *f, float dt) {
    // Blinking: 2.5-6 s apart, sometimes double. Suppressed while asleep.
    if (f->mode != MODE_SLEEP && f->mode != MODE_BOOT) {
        f->next_blink -= dt;
        if (f->blink_phase == 0 && f->next_blink <= 0) {
            f->blink_phase = 1;
            f->blink_t = 0;
        }
    }
    if (f->blink_phase) {
        f->blink_t += dt;
        const float close = 0.07f, hold = 0.03f, open = 0.1f;
        float b;
        if (f->blink_t < close) b = f->blink_t / close;
        else if (f->blink_t < close + hold) b = 1;
        else b = 1 - (f->blink_t - close - hold) / open;
        f->blink = clampf(b, 0, 1);
        if (f->blink_t > close + hold + open) {
            f->blink = 0;
            f->blink_phase = 0;
            bool twice = frand(f) < 0.18f;
            f->next_blink = twice ? 0.12f : frange(f, 2.5f, 6.f) * (f->mode == MODE_LISTENING ? 1.6f : 1.f);
        }
    }
}

static void update_saccade(face_t *f, float dt) {
    // Saccades: small gaze shifts, calmer while listening/speaking.
    f->next_saccade -= dt;
    if (f->next_saccade <= 0) {
        float rx = 24, ry = 14;
        if (f->mode == MODE_LISTENING || f->mode == MODE_SPEAKING) {
            rx = 7;
            ry = 5;
        }
        if (f->mode == MODE_THINKING) {
            f->look_tx = frange(f, -10, 16);
            f->look_ty = frange(f, -10, 2);
        } else if (frand(f) < 0.3f) {
            f->look_tx = f->look_ty = 0;
        } else {
            f->look_tx = frange(f, -rx, rx);
            f->look_ty = frange(f, -ry, ry);
        }
        f->next_saccade = frange(f, 1.2f, 3.6f);
    }
}

static void update_micro_action(face_t *f, float dt) {
    // Idle micro-actions.
    if (f->mode == MODE_IDLE && f->emotion == EMO_NEUTRAL) {
        if (f->micro_left > 0) {
            f->micro_left -= dt;
        } else {
            f->next_micro -= dt;
            if (f->next_micro <= 0) {
                int n = f->idle_t > 45 ? 4 : 3;
                f->micro = (int)(frand(f) * n);
                if (f->idle_t > 45 && frand(f) < 0.5f) f->micro = 3;
                f->micro_left = f->micro == 0 ? 2.2f : 1.6f;
                f->next_micro = frange(f, 10, 22);
            }
        }
    }
}

static void update_speech_mouth(face_t *f, float dt, face_params_t *target) {
    if (f->mode == MODE_SPEAKING) {
        // Mouth follows what is actually audible; small hops on syllable onsets.
        float lvl = clampf(f->spk_level * 1.6f, 0, 1);
        f->talk_open += (lvl - f->talk_open) * clampf(dt * 22, 0, 1);
        if (lvl - f->talk_prev > 0.28f) f->hop_v -= 40 * lvl;
        f->talk_prev = lvl;
        target->v[P_MOPEN] = fmaxf(target->v[P_MOPEN], f->talk_open);
    } else {
        f->talk_open = 0;
    }
}

static void update_microphone(face_t *f, float dt) {
    if (f->mode == MODE_LISTENING) {
        memmove(&f->mic_hist[1], &f->mic_hist[0], sizeof(float) * 7);
        f->mic_hist[0] = clampf(f->mic_level, 0, 1);
    }
    float lv = f->mode == MODE_LISTENING ? clampf(f->mic_level * 1.3f, 0, 1) : 0.f;
    f->listen_lvl += (lv - f->listen_lvl) * (1 - expf(-dt * (lv > f->listen_lvl ? 20.f : 4.f)));
}

static void update_pickup(face_t *f, float dt) {
    if (f->sent_t >= 0 && (f->sent_t += dt) > 0.8f) f->sent_t = -1;
    if (f->pickup_t >= 0) {
        float was = f->pickup_t;
        f->pickup_t += dt;
        if (f->mode == MODE_LISTENING || f->mode == MODE_SPEAKING || f->mode == MODE_THINKING) {
            f->pickup_t = -1;  // busy with the user or with OpenClaw: no show over it
        } else if (was < 0.85f && f->pickup_t >= 0.85f) {
            face_set_emotion(f, EMO_LOVE, 2.8f);
            f->hop_v -= 110;
            for (int i = 0; i < 4; i++) face_spawn(f, 0, frange(f, 140, 340), frange(f, 300, 380));
            f->pickup_t = -1;
        }
    }
}

static void update_hop(face_t *f, float dt) {
    int steps = (int)ceilf(dt * 120.f);
    if (steps < 1) steps = 1;
    float step = dt / steps;
    for (int n = 0; n < steps; n++) {
        float a = -170.f * f->hop - 15.f * f->hop_v;
        f->hop_v += a * step;
        f->hop += f->hop_v * step;
    }
}

static void update_particles(face_t *f, float dt) {
    f->spawn_t -= dt;
    if (f->spawn_t <= 0) {
        f->spawn_t = 0.45f;
        if (f->emotion == EMO_LOVE) face_spawn(f, 0, frange(f, 120, 360), frange(f, 340, 400));
        if (f->emotion == EMO_JOY || f->emotion == EMO_PROUD) face_spawn(f, 1, frange(f, 90, 390), frange(f, 90, 360));
        if (f->mode == MODE_SLEEP && frand(f) < 0.45f) {
            face_spawn(f, 2, 330, 150);
        }
    }
    for (int i = 0; i < FACE_MAX_PARTICLES; i++) {
        particle_t *p = &f->parts[i];
        if (p->life <= 0) continue;
        p->life -= dt;
        p->x += p->vx * dt + (p->kind == 2 ? sinf(f->t * 3 + i) * 12 * dt : 0);
        p->y += p->vy * dt;
    }
}

static void update_mascot_life(face_t *f, float dt) {
    mascot_layout_update(f, dt);
    if (!f->life.initialized) ml_init(&f->life,f->rng);
    bool active=f->mode==MODE_IDLE && !f->dark && !f->menu.open && !f->live_active && !f->card_n && f->power_reaction_t<=0 && f->dizzy_t<=0;
    float scale=fmaxf(.18f,f->mascot_scale);
    ml_step(&f->life,dt,active,f->rub_in.down,240+(f->rub_in.x-240)/scale,191+(f->rub_in.y-f->mascot_y)/scale,f->tilt_x,f->tilt_y,f->battery_low);
}


static void update_rub(face_t *f, float dt) {
    if (tess_games_active(f)) { f->rub_in.path = f->rub_in.turns = 0; }
    else if (f->mascot_skin || (f->mode != MODE_OFFLINE && !f->tess_fallen)) face_rub_update(f, dt);
}

void face_update(face_t *f, float dt) {
    dt = advance_face_clock(f, dt);
    update_mode_timers(f, dt);
    update_short_timers(f, dt);
    if (f->mascot_skin) update_mascot_life(f, dt);
    update_corner_indicators(f, dt);
    if (!f->mascot_skin) tess_games_update(f, dt);

    // Skip simulation behind the menu or setup screen. On a dark panel the
    // character holds still and carries on from the same state when it lights up (dt is capped above).
    if (f->menu.k >= 0.45f || f->mode == MODE_SETUP || f->dark) { f->jolt_dvx = f->jolt_dvy = 0; return; }
    update_rub(f, dt);
    if (!f->mascot_skin) {
        tess_update(f, dt);
        return;
    }
    f->jolt_dvx = f->jolt_dvy = 0;

    update_blink(f, dt);
    update_saccade(f, dt);
    if (!f->mascot_skin) update_micro_action(f, dt);

    compute_target(f);
    face_params_t *t = &f->target;
    t->v[P_LOOKX] += f->look_tx + f->tilt_x * 26;
    t->v[P_LOOKY] += f->look_ty + f->tilt_y * 18;
    update_speech_mouth(f, dt, t);
    update_microphone(f, dt);
    update_pickup(f, dt);
    spring_step(f, dt);

    update_hop(f, dt);
    update_particles(f, dt);
}
