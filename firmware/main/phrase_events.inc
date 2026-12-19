// HTTP tasks only set bits. The app task coalesces duplicates without extending
// the five-second wait for a busy speaker or a face that is still waking up.
static atomic_uint events;
static int64_t pending_until[PH_EVENTS];
void phrase_signal(phrase_event_t event) {
    if ((unsigned)event<PH_EVENTS) atomic_fetch_or(&events,1u<<event);
}

static struct {
    bool linked,online,attempted,lost_shown;
    int64_t since,next_loss,next_back,next_auth;
} link_notice;

static bool auth_event(phrase_event_t event) {
    return event==PH_PASSWORD || event==PH_TOKEN;
}

// Commit the throttle on the first rendered frame, never at admission.
static void notice_presented(phrase_event_t event) {
    int64_t next=now_ms()+60000;
    if (auth_event(event)) link_notice.next_auth=next;
    if (event==PH_WIFI_LOST) {
        link_notice.lost_shown=true;
        link_notice.next_loss=next;
    }
    if (event==PH_WIFI_BACK) {
        link_notice.lost_shown=false;
        link_notice.next_back=next;
    }
}

static void queue_event(phrase_event_t event,int64_t now) {
    if (!pending_until[event]) pending_until[event]=now+5000;
}

static void network_event(bool online,int64_t now) {
    if (s_setup || !wifi_radio_started() || wifi_polling()) {
        link_notice.linked=link_notice.lost_shown=false;
        pending_until[PH_WIFI_LOST]=pending_until[PH_WIFI_BACK]=0;
        return;
    }
    if (!link_notice.linked && !online) return;
    if (!link_notice.linked || online!=link_notice.online) {
        link_notice.linked=true;
        link_notice.online=online;
        link_notice.since=now;
        link_notice.attempted=false;
        pending_until[PH_WIFI_LOST]=pending_until[PH_WIFI_BACK]=0;
    }
    if (link_notice.attempted || now-link_notice.since<(online ? 5000 : 10000)) return;
    link_notice.attempted=true;
    if (online==link_notice.lost_shown) queue_event(online ? PH_WIFI_BACK : PH_WIFI_LOST,now);
}

static const char *blocked_notice(phrase_event_t event,int64_t now) {
    if (s_power==PWR_DARK_MANUAL) return "Screen off (PWR)";
    if (s_setup || s_power_off_at || s_pair_code[0]) return "Setup or shutdown";
    if (auth_event(event)) return now<link_notice.next_auth ? "Sign-in cooldown (60 s)" : NULL;
    if (!power_is_active(s_power)) return "Screen asleep";
    if (event==PH_WIFI_LOST && now<link_notice.next_loss) return "Loss cooldown (60 s)";
    if (event==PH_WIFI_BACK && now<link_notice.next_back) return "Recovery cooldown (60 s)";
    return NULL;
}

static void dispatch_notice(phrase_event_t event,int64_t now) {
    if (!pending_until[event]) return;
    const char *reason=blocked_notice(event,now);
    if (!reason && now>=pending_until[event]) reason="Busy for 5 s";
    if (!reason) {
        if (auth_event(event) && !power_is_active(s_power) && !s_menu)
            power_fire(PE_WAKE,false);
        if (!notice_begin(event,!auth_event(event) || phrase_auth_audio())) return;
    } else {
        notice_results[event]=reason;
        if (event==PH_WIFI_BACK) link_notice.lost_shown=false;
    }
    pending_until[event]=0;
}

static void event_tick(void) {
    int64_t now=now_ms();
    unsigned pending=atomic_exchange(&events,0);
    bool online=wifi_sta_connected();
    network_event(online,now);
    if (pending&(1u<<PH_PASSWORD)) pending&=~(1u<<PH_TOKEN);
    for (unsigned i=PH_TOKEN;i<PH_EVENTS;i++) {
        if (pending&(1u<<i)) queue_event(i,now);
        if (!online && pending_until[i]) {
            notice_results[i]="Offline";
            pending_until[i]=0;
        }
    }
    for (unsigned i=0;i<PH_EVENTS;i++) dispatch_notice(i,now);
}
