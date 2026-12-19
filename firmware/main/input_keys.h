#pragma once
// Included by the physical input task after input_state_t is defined.
static void update_ptt_key(input_state_t *s,bool pressed) {
    if (pressed != s->key) {
        if (++s->key_count >= 2) {
            s->key = pressed;
            s->key_count = 0;
            app_post(s->key ? EV_PTT_DOWN : EV_PTT_UP, 0, 0);
        }
    } else s->key_count = 0;
}

static void update_boot_key(input_state_t *s,bool pressed,int64_t now_ms) {
    if (pressed != s->boot) {
        if (++s->boot_count >= 3) {
            s->boot = pressed;
            s->boot_count = 0;
            if (s->boot) {
                s->boot_started_ms = now_ms;
                s->boot_long_sent = false;
            } else {
                if (!s->boot_long_sent) app_post(EV_BOOT_SHORT, 0, 0);
                s->boot_long_sent=false;
            }
        }
    } else s->boot_count = 0;
    if (s->boot && !s->boot_long_sent && now_ms - s->boot_started_ms > 800) {
        s->boot_long_sent = true;
        app_post(EV_BOOT_LONG, 0, 0);
    }
}

static void update_keys(input_state_t *s,int64_t now) {
    bool boot=!gpio_get_level(PIN_BOOT),key=!gpio_get_level(PIN_KEY);
    bool allowed=!s_dark && !s_menu_view && !s->key && !s->boot_long_sent;
    int prior=atomic_load(&reset_signal);
    s->reset.step=prior;
    int next=reset_sample(&s->reset,boot,key,allowed,now);
    if (next!=prior) atomic_compare_exchange_strong(&reset_signal,&prior,next);
    if (prior!=RESET_IDLE || next!=RESET_IDLE) {
        owner_pair_cancel();
        s->key_count=s->boot_count=0;
        s->boot=false;
        return;
    }
    if (owner_pair_buttons(boot,key,allowed && !s->boot,now)) {
        s->key_count=s->boot_count=0;
        return;
    }
    update_ptt_key(s,key);
    update_boot_key(s,boot,now);
}
