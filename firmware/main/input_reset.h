#pragma once
#include <stdbool.h>
#include <stdint.h>

// Only physical samples enter this recognizer. Never treat a synthetic PTT
// or BOOT event as authorization to erase user data.
typedef enum {
    RESET_IDLE, RESET_ONE, RESET_TWO, RESET_THREE, RESET_FOUR, RESET_FIVE,
    RESET_RELEASE, RESET_READY, RESET_CONFIRM, RESET_ERASE, RESET_DRAIN
} reset_step_t;

typedef struct {
    reset_step_t step;
    int64_t since, deadline, released;
} reset_keys_t;

static inline reset_step_t reset_confirmation(reset_keys_t *r,bool boot,bool key,int64_t now) {
    if (now>=r->deadline) return RESET_DRAIN;
    if (r->step==RESET_RELEASE) {
        if (boot || key) r->released=0;
        else if (!r->released) r->released=now;
        else if (now-r->released>=100) return RESET_READY;
        return RESET_RELEASE;
    }
    if (boot) return RESET_DRAIN;
    if (r->step==RESET_READY) {
        if (!key) return RESET_READY;
        r->since=now;
        return RESET_CONFIRM;
    }
    if (!key) return RESET_DRAIN;
    return now-r->since>=2000 ? RESET_ERASE : RESET_CONFIRM;
}

static inline reset_step_t reset_sample(reset_keys_t *r,bool boot,bool key,bool allowed,int64_t now) {
    if (r->step==RESET_IDLE) {
        if (!allowed || !boot || !key) return RESET_IDLE;
        r->since=now;
    }
    if (!allowed || r->step==RESET_DRAIN)
        return boot || key ? RESET_DRAIN : RESET_IDLE;
    if (r->step>=RESET_RELEASE) return reset_confirmation(r,boot,key,now);
    if (!boot || !key) return RESET_DRAIN;
    int64_t elapsed=now-r->since;
    if (elapsed<5000) return (reset_step_t)(RESET_FIVE-elapsed/1000);
    r->deadline=now+15000;
    r->released=0;
    return RESET_RELEASE;
}
