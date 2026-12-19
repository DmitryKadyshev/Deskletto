#include "owner_pair.h"
#include <stdatomic.h>

// A positive code is pending, a negative one confirmed. The browser also
// needs its private nonce, kept solely by the server's HTTP task.
static atomic_int attempt, visible;
static atomic_uint deadline;

void owner_pair_cancel(void) {
    atomic_store(&attempt,0);
    atomic_store(&visible,0);
}

int owner_pair_current(uint32_t now) {
    int code=atomic_load(&attempt);
    if (code && (int32_t)(now-atomic_load(&deadline))>=0) {
        atomic_compare_exchange_strong(&attempt,&code,0);
        return 0;
    }
    return code;
}

bool owner_pair_begin(int code,uint32_t now) {
    if (code<100000 || code>999999 || owner_pair_current(now)) return false;
    atomic_store(&visible,0);
    atomic_store(&deadline,now+60000);
    atomic_store(&attempt,code);
    return true;
}

void owner_pair_visible(int code) { atomic_store(&visible,code); }

bool owner_pair_take(int code,uint32_t now) {
    if (code<=0 || owner_pair_current(now)!=-code) return false;
    int expected=-code;
    return atomic_compare_exchange_strong(&attempt,&expected,0);
}

// GPIO task only. A key held before the comparison screen cannot confirm.
static int seen;
static uint32_t since;
static bool ready, holding, drain;

static void sample_key(int code,bool key,uint32_t now) {
    if (seen!=code || atomic_load(&visible)!=code) {
        seen=code;
        since=now;
        ready=holding=false;
        return;
    }
    if (!ready) {
        if (key) since=now;
        else if (now-since>=400) ready=true;
    } else if (!key) holding=false;
    else if (!holding) { holding=true; since=now; }
    else if (now-since>=1000) {
        int confirmed=-code;
        atomic_compare_exchange_strong(&attempt,&code,confirmed);
        drain=true;
    }
}

bool owner_pair_buttons(bool boot,bool key,bool available,uint32_t now) {
    int code=owner_pair_current(now);
    if (drain) {
        seen=0;
        drain=boot || key;
        return true;
    }
    if (code<=0) {
        drain=seen && (boot || key);
        seen=0;
        return drain;
    }
    if (!available || boot) {
        owner_pair_cancel();
        drain=available && (boot || key);
        return available;
    }
    sample_key(code,key,now);
    return true;
}
