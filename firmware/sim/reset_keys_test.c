#include <assert.h>
#include <stdatomic.h>
#include <stdio.h>
#include "input_reset.h"
#include "owner_pair.h"
enum { PIN_BOOT, PIN_KEY, EV_PTT_DOWN, EV_PTT_UP, EV_BOOT_SHORT, EV_BOOT_LONG, ESP_OK=0 };
typedef struct {
    bool key,boot,boot_long_sent;
    int key_count,boot_count;
    int64_t boot_started_ms;
    reset_keys_t reset;
} input_state_t;
static bool pins[2],s_dark,s_menu_view,busy,paused,drained=true;
static int events[6],erases,errors,result;
static int gpio_get_level(int pin) { return !pins[pin]; }
static void app_post(int event,int a,int b) { assert(!a&&!b); events[event]++; }
/* SIGNAL */
#include "input_keys.h"
static int s_power=1,s_setup,s_menu,s_power_off_at;
static char s_pair_code[1];
static int64_t s_last_activity;
static struct { int reset_step; } g_face;
#define power_is_active(x) (x)
#define voice_busy() busy
#define device_speech_busy() false
#define audio_mic_is_open() false
#define storage_bus_requested() false
#define face_lock()
#define face_unlock()
#define disp_wake()
#define bubble_raw(...) (++errors)
static bool standalone_mcp_pause(bool pause) { paused=pause; return drained; }
static int factory_reset(void) { assert(paused); erases++; return result; }
/* RESET_TICK */
static int64_t now;
static void sample(int ms,bool boot,bool key) {
    static input_state_t state;
    pins[0]=boot; pins[1]=key;
    now+=ms;
    update_keys(&state,now);
    tick_reset(now);
}
static void prompt(void) {
    sample(50,0,0);
    sample(10,1,0);
    sample(20,1,1);
    assert(g_face.reset_step==RESET_FIVE);
    sample(4999,1,1);
    assert(g_face.reset_step==RESET_ONE && !paused);
    sample(1,1,1);
    assert(g_face.reset_step==RESET_RELEASE && paused);
    sample(2500,0,1);
    assert(g_face.reset_step==RESET_RELEASE);
    sample(20,0,0);
    sample(100,0,0);
    assert(g_face.reset_step==RESET_READY);
}
int main(void) {
    sample(10,1,1); sample(6000,1,1);
    assert(!g_face.reset_step);
    sample(10,0,0);
    sample(20,1,1); sample(4999,1,0);
    assert(!g_face.reset_step);
    prompt(); sample(10,1,0); assert(!paused);
    prompt(); sample(15000,0,0); assert(!paused);
    prompt(); sample(10,0,1); sample(1999,0,0); assert(!paused);
    prompt(); busy=true; sample(10,0,1); assert(!paused); busy=false;
    prompt(); drained=false; sample(10,0,1); sample(2000,0,1); sample(10,0,0);
    assert(!paused && !erases); drained=true;
    prompt(); result=1; sample(10,0,1); sample(2000,0,1);
    assert(!paused && errors==1 && erases==1);
    prompt(); result=0; sample(10,0,1); sample(1999,0,1);
    assert(erases==1); sample(1,0,1); sample(500,0,1);
    assert(erases==2 && paused && !g_face.reset_step);
    for (int i=0;i<6;i++) assert(!events[i]);
    sample(10,0,0); sample(10,0,1); sample(10,0,1);
    sample(10,0,0); sample(10,0,0);
    assert(events[EV_PTT_DOWN]==1 && events[EV_PTT_UP]==1);
    assert(owner_pair_begin(123456,now));
    owner_pair_visible(123456);
    sample(1,0,1); sample(2000,0,1);
    assert(!owner_pair_take(123456,now));
    sample(1,0,0); sample(500,0,0); sample(1,0,1); sample(999,0,1);
    assert(!owner_pair_take(123456,now));
    sample(1,0,1); sample(10,0,0);
    assert(!owner_pair_take(123455,now));
    assert(owner_pair_take(123456,now) && !owner_pair_take(123456,now));
    assert(events[EV_PTT_DOWN]==1 && events[EV_PTT_UP]==1);
    assert(owner_pair_begin(654321,now) && !owner_pair_begin(123456,now));
    sample(5,1,0); sample(20,0,0); assert(!owner_pair_current(now));
    assert(owner_pair_begin(654321,now)); sample(60000,0,0); assert(!owner_pair_current(now));
    assert(owner_pair_begin(567890,now));
    sample(1,0,0); sample(500,0,0); sample(1,0,1); sample(1500,0,1);
    assert(!owner_pair_take(567890,now)); // screen never rendered
    sample(10,0,0); sample(1,1,1);
    assert(!owner_pair_current(now) && g_face.reset_step==RESET_FIVE);
    sample(10,0,0); sample(10,0,0);
    assert(events[EV_PTT_DOWN]==1 && events[EV_PTT_UP]==1);
    assert(owner_pair_begin(567890,now));
    s_dark=true; sample(10,0,0); assert(!owner_pair_current(now));
    puts("Reset and owner pairing gesture, release, cancellation and timeout OK");
}
