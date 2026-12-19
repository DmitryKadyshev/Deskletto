// Adaptive Mascot layout; geometry only, no additional framebuffer.
#include "face_internal.h"
#include "ui_kit.h"

static bool overlay_header(const face_t *f) {
    return f->mascot_overlay.active && f->mascot_overlay.text[0] && (!f->card_n || f->speech_card) &&
        (f->mode==MODE_IDLE || f->mode==MODE_OFFLINE || f->mode==MODE_SPEAKING);
}

static bool header_active(const face_t *f) {
    return overlay_header(f) || (f->bub_icon && f->bub_icon != BUB_NO_WIFI && f->bub_icon != BUB_NO_SERVER) || f->live_active || f->cron_k>.01f ||
           f->charging || f->battery_low;
}

void mascot_layout_update(face_t *f, float dt) {
    // All face primitives fit in design y=16..366, including the dizzy and
    // offline poses. Leave a permanent margin for the rounded display.
    float top=header_active(f)?96.f:16.f;
    float bottom=380.f;
    if(f->card_n) bottom=fminf(bottom,mascot_card_top(f)-12.f);
    else if(f->live_active) bottom=388.f;
    if(f->journal.overlay && f->journal.count && !f->card_n)
        bottom=fminf(bottom,f->live_active?272.f:358.f);
    float scale=clampf((bottom-top)/350.f,.18f,1.f);
    float y=(top+bottom)*.5f;
    if(f->mascot_scale<=0){
        f->mascot_scale=scale;
        f->mascot_y=y;
        return;
    }
    // A fast eased transition; ~300 ms to settle. Shrink before the card
    // becomes opaque, expand smoothly after the card disappears.
    float k=1.f-expf(-dt*12.f);
    f->mascot_scale+=(scale-f->mascot_scale)*k;
    f->mascot_y+=(y-f->mascot_y)*k;
}

void mascot_layout_draw(face_t *f, scene_t *s) {
    if(f->mascot_scale<=0) mascot_layout_update(f,0);
    scene_xform(s,240,191,240,f->mascot_y,f->mascot_scale,0);
    character_frame_t frame = character_frame(f);
    face_mascot_draw(f,s,&frame);
    scene_xform_off(s);
}

static void status_pill(scene_t *s,int icon,const char *text,float t,float a) {
    char line[sizeof ((mascot_overlay_t *)0)->text+4];
    const text_role_t role=TXT_CHOICE;
    ui_fit(line,sizeof line,text,role,248.f);
    float tw=label_width(role,line);
    // 56 px for the icon and gap, 16 px after the label. Keep side indicators clear.
    float hw=tw>0 ? (tw+72.f)*.5f : 28.f;
    float x=240-hw+28;
    uint32_t bg=0x352841;
    if(icon==BUB_OK) bg=0x293832;
    else if(icon==BUB_ERROR) bg=0x422B3B;
    else if(icon==BUB_NOT_HEARD || icon==BUB_BUSY) bg=0x40313C;
    sc_rbox(s,240,48,hw,28,28,0,bg,a);
    draw_mascot_bubble_icon(s,icon,x,48,19,t,a);
    if(tw>0) sc_label(s,role,line,260,48,0,0xF3EDF9,a);
}

void mascot_status_draw(face_t *f, scene_t *s) {
    if (f->bub_icon && f->bub_icon!=BUB_NO_WIFI && f->bub_icon!=BUB_NO_SERVER) {
        float a=clampf(f->bub_t/.2f,0,1);
        if (f->bub_left>0) a*=clampf(f->bub_left/.35f,0,1);
        if (a>=.01f) {
            status_pill(s,f->bub_icon,f->bub_text,f->bub_t,a);
            return;
        }
    }
    if (!overlay_header(f)) return;
    static const int icons[]={BUB_TALK,BUB_THINK,BUB_BUILD,BUB_CODE,BUB_TOOL,BUB_BUSY,BUB_OK,BUB_ERROR};
    const mascot_overlay_t *o=&f->mascot_overlay;
    unsigned index=o->agent_status;
    int icon=index<sizeof icons/sizeof *icons ? icons[index] : BUB_TALK;
    status_pill(s,icon,o->text,f->t,1);
}
