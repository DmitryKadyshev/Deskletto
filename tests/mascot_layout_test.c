#include "input_reset.h"
#include "face_internal.h"
#include <assert.h>
#include "ui_text.h"
#include "power_reaction.h"

static void adaptive_caption(face_t *f,scene_t *s) {
    const char *captions[]={"Код","Пишу код","Проверяю очень длинную подпись для плашки"};
    int previous=0;
    for (unsigned i=0;i<3;i++) {
        strcpy(f->mascot_overlay.text,captions[i]);
        scene_begin(s,0);
        mascot_status_draw(f,s);
        const prim_t *pill=&s->p[0],*label=&s->p[s->n-1];
        int width=2*pill->a; // Q4, raster bounds are not populated yet
        assert(width>previous && width<=320*16);
        assert(pill->cx==240*16);
        assert(label->kind==PK_TEXT && label->r==FONT_TITLE);
        assert(label->bx1*16<pill->cx+pill->a && label->bx0*16>pill->cx-pill->a+45*16);
        if (i==2) assert(s->text[s->text_n-1]==font_glyph(&g_fonts[FONT_TITLE],'.'));
        previous=width;
    }
    assert(label_width(TXT_CHOICE,"Проверяю код")<=248);
    assert(label_width(TXT_CHOICE,"using_tools")<=248);
}

static void agent_header(void) {
    static face_t f;
    static scene_t s;
    face_init(&f);
    f.mascot_skin=true;
    f.mode=MODE_IDLE;
    f.mascot_overlay=(mascot_overlay_t){.active=1,.agent_status=3,.text="Coding"};
    mascot_layout_update(&f,0);
    assert(f.mascot_y-175*f.mascot_scale>=95);
    for (int i=1;i<=7;i++) {
        f.mascot_overlay.agent_status=i;
        scene_begin(&s,0);
        mascot_status_draw(&f,&s);
        assert(s.n>=2 && s.p[0].cy+s.p[0].b<96*16);
    }
    adaptive_caption(&f,&s);
    f.mascot_overlay.active=0;
    scene_begin(&s,0);
    mascot_status_draw(&f,&s);
    assert(!s.n);
}

static void speech_caption(void) {
    static face_t f;
    static scene_t s;
    face_init(&f);
    f.mascot_skin=true;
    const char *text="Привет";
    face_speech_card(&f,text,0,1000);
    assert(!f.card_n);
    face_speech_card(&f,text,20,1000);
    assert(f.speech_chars==6 && f.speech_shown==1 && f.speech_bytes==2);
    f.card_t=1;
    scene_begin(&s,0);
    draw_card(&f,&s);
    assert(s.text_n==1);
    face_speech_card(&f,NULL,450,1000);
    assert(f.speech_shown==4 && f.speech_bytes==8);
    card_update(&f,12);
    face_speech_card(&f,NULL,450,1000);
    assert(f.speech_shown==4 && f.card_left<0);
    face_speech_card(&f,NULL,950,1000);
    assert(f.speech_shown==6);
    face_speech_card(&f,"А\nБ\nВ\nГ\nД",10,1000);
    assert(!f.card_page);
    face_speech_card(&f,NULL,950,1000);
    assert(f.card_page==1);
    face_card(&f,"External");
    face_speech_card(&f,NULL,970,1000);
    assert(!f.speech_card && !strcmp(f.card_buf,"External"));
    face_speech_card(&f,text,20,0);
    assert(f.speech_card && !f.speech_chars);
    face_card(&f,NULL);
    card_update(&f,1);
    assert(!f.card_n && !f.speech_card);
}

static void silent_scroll(void) {
    static face_t f;
    static scene_t s;
    face_init(&f);
    f.mascot_skin=true;
    assert(face_text_tick(&f,"А\nБ\nВ\nГ\nД\nЕ",0));
    assert(f.speech_shown==1 && f.speech_bytes==2);
    assert(face_text_tick(&f,NULL,280));
    card_update(&f,.125f);
    assert(f.text_scroll==.5f);
    scene_begin(&s,0);
    draw_card(&f,&s);
    assert(s.text_n==5 && s.p[s.n-1].text_bottom>0);
    assert(face_text_tick(&f,NULL,420));
    card_update(&f,.25f);
    assert(f.text_scroll==2 && f.speech_shown==6);
    assert(!face_text_tick(&f,NULL,2420));
    face_card(&f,"Other");
    assert(!f.text_only && !face_text_tick(&f,NULL,2500));
    assert(!face_notice_tick(&f,"А",1,0,1000));
    assert(face_notice_tick(&f,"А\nБ\nВ\nГ\nД\nЕ",1,650,1000));
    assert(f.speech_shown==5 && f.notice_emotion==2);
    assert(face_notice_tick(&f,NULL,1,650,1000) && f.speech_shown==5);
    card_update(&f,.25f);
    assert(f.text_scroll==1);
    face_card(&f,"Replacement");
    assert(!face_notice_tick(&f,NULL,1,950,1000));
}

static face_t f;
static scene_t s;

static void card_layouts(void) {
    face_init(&f);
    f.mascot_skin=true;
    f.mode=MODE_IDLE;
    for(int live=0;live<2;live++) {
        f.live_active=live;
        for(int rows=1;rows<=6;rows++) {
            const char *msg="One\nTwo\nThree\nFour\nFive\nSix";
            char buf[64]; strcpy(buf,msg);
            int n=1;
            for(char *p=buf;*p;p++) if(*p=='\n' && ++n>rows) {*p=0;break;}
            face_card(&f,buf);
            assert(f.card_n==rows);
            assert(face_card_rows(&f)==(rows>4?4:rows));
            f.bub_icon=BUB_CODE;
            strcpy(f.bub_text,"WRITING CODE");
            f.bub_t=1;
            f.card_t=1;
            f.mascot_scale=0;
            mascot_layout_update(&f,0);
            assert(f.mascot_scale>0 && f.mascot_scale<=1);
            assert(f.mascot_y+175*f.mascot_scale<=mascot_card_top(&f));
            scene_begin(&s,0);
            mascot_layout_draw(&f,&s);
            assert(!s.xf_on);
            draw_card(&f,&s);
            mascot_status_draw(&f,&s);
            assert(s.n<64);
            if(rows>4) {
                assert(face_card_tap(&f));
                assert(f.card_page==1);
            }
            f.card_page=0;
        }
    }
}

static void localized_prompts(void) {
    for(int lang=0;lang<2;lang++) {
        ui_set_language((ui_language_t)lang);
        for (int step=RESET_ONE;step<=RESET_CONFIRM;step++) {
            f.reset_step=step;
            face_draw(&f,&s);
            assert(s.n==4);
            for (int i=0;i<s.n;i++) assert(s.p[i].bx0>=12 && s.p[i].bx1<=468);
        }
        f.reset_step=0;
        f.owner_code=123456;
        face_draw(&f,&s);
        assert(s.n==5);
        for (int i=0;i<s.n;i++) assert(s.p[i].bx0>=12 && s.p[i].bx1<=468);
        f.owner_code=0;
        for(int id=0;id<STR_COUNT;id++) assert(str((str_id_t)id)[0]);
        for(int id=STR_WORKING;id<=STR_STILL_WORKING;id++) {
            face_bubble(&f,BUB_CODE,str((str_id_t)id),-1);
            f.bub_t=1;
            scene_begin(&s,0);
            mascot_status_draw(&f,&s);
            assert(s.n>=2);
            assert(s.p[0].cx==240*16);
            assert(s.p[0].a<=160*16);
            assert(s.p[s.n-1].bx1*16<s.p[0].cx+s.p[0].a);
            if(id==STR_WORKING) assert(!strcmp(str(STR_WORKING),lang?"Работаю":"Working"));
        }
    }
}

static void language_switch(void) {
    f.menu.open=true; f.menu.display=true; f.menu.k=1.f;
    for(int i=0;i<4;i++) {
        int part=-1;
        assert(face_menu_hit(&f,i%2?142:338,287,&part)==MENU_DISPLAY_LANGUAGE);
        assert(part==(i%2?0:1));
        ui_set_language((ui_language_t)part);
        assert(!strcmp(str(STR_WORKING),part?"Работаю":"Working"));
    }
}

static void charging_reactions(void) {
    power_reaction_state_t p={0};
    assert(!power_reaction_step(&p,0,true,false,true,80,false));
    assert(!power_reaction_step(&p,500,true,false,true,80,false));
    assert(!power_reaction_step(&p,1000,true,true,true,80,true));
    assert(power_reaction_step(&p,1500,true,true,true,80,true)==POWER_REACT_PLUG);
    assert(!power_reaction_step(&p,2000,false,false,true,80,false));
    assert(!power_reaction_step(&p,2500,true,true,true,100,false));
    assert(!power_reaction_step(&p,3000,true,true,true,100,false));
    assert(power_reaction_step(&p,3500,true,true,true,100,false)==POWER_REACT_FULL);
    assert(!power_reaction_step(&p,4000,true,true,true,100,false));
    assert(!power_reaction_step(&p,4500,true,false,true,100,false));
    assert(power_reaction_step(&p,5000,true,false,true,100,false)==POWER_REACT_UNPLUG);
    f.menu.open=false; f.menu.k=0; f.mode=MODE_IDLE; f.emotion=EMO_NEUTRAL;
    for(int event=POWER_REACT_PLUG;event<=POWER_REACT_FULL;event++){
        f.power_reaction=event; f.power_reaction_t=1.f;
        scene_begin(&s,0);
        mascot_layout_draw(&f,&s);
        assert(s.n>5 && s.n<64);
    }
}

static void draw_actions(mascot_life_t life) {
    f.power_reaction_t=0; f.live_active=false; f.card_n=0;
    f.life=life; f.mode=MODE_IDLE; f.emotion=EMO_NEUTRAL;
    for(int action=1;action<ML_COUNT_ACTION;action++){
        f.life.action=action;f.life.duration=2;f.life.remaining=1;
        scene_begin(&s,0); mascot_layout_draw(&f,&s);
        assert(s.n>5 && s.n<64);
    }
}

static void life_actions(void) {
    assert(ml_pose(ML_SLEEPY).eyes<.5f && ml_pose(ML_SLEEPY).smile==0);
    assert(ml_pose(ML_GRUMPY).curve<0 && ml_pose(ML_FRIENDLY).curve>0);
    assert(ml_pose(ML_ROBOT).curve==0 && ml_pose(ML_ENERGETIC).eyes>1);
    mascot_life_t life;
    ml_init(&life,123);
    for(int i=0;i<20;i++) ml_event(&life,ML_TAP);
    assert(life.irritation>.8f && life.mood<.3f);
    ml_event(&life,ML_PET);
    assert(life.affection>.3f && life.irritation<.6f);
    for(int i=0;i<120;i++) ml_step(&life,.016f,true,true,440,185,0,0,false);
    assert(life.gx>20 && life.gx<=32);
    for(int i=0;i<180;i++) ml_step(&life,.016f,true,false,0,0,0,0,false);
    assert(fabsf(life.gx)<1);
    for(int personality=0;personality<ML_COUNT;personality++){
        life.personality=personality;
        life.next=0;
        ml_step(&life,.016f,true,false,0,0,0,0,false);
        assert(life.action>ML_NONE && life.action<ML_COUNT_ACTION);
        ml_step(&life,.016f,false,false,0,0,0,0,false);
        assert(life.action==ML_NONE && life.remaining==0);
    }
    draw_actions(life);
}

static void mascot_home(void) {
    face_init(&f);
    f.mascot_skin = true;
    face_set_mode(&f, MODE_IDLE);
    face_event(&f, FEV_TAP, 137, 185);
    assert(f.poke_eye_t[0] > 0 && !f.poke_eye_t[1]);
    face_update(&f, .05f);
    assert(f.poke_eye_t[0] > 0 && f.poke_eye_t[0] < .45f);
    face_draw(&f, &s);
    assert(s.n > 0 && s.n < 64);
    face_set_mode(&f, MODE_OFFLINE);
    f.offline_icon = BUB_NO_WIFI;
    face_draw(&f, &s);
    bool wifi = false;
    for (int i = 0; i < s.n; ++i)
        if (s.p[i].kind == PK_ARC) wifi = true;
    assert(wifi);
}

static void profile_selection(void) {
    const character_pack_t *pack;
    identity_profile_t profile = default_profile;
    assert(!profile.display_name[0] && profile.gender == GENDER_NEUTRAL);
    assert(character_pack_resolve(&profile, &pack));
    assert(!strcmp(pack->id, "mascot") && pack->kind == PACK_FACE);
    const character_pack_t *builtin = pack;
    strcpy(profile.display_name, "Облако");
    profile.gender = GENDER_FEMALE;
    strcpy(profile.pack_id, "missing");
    assert(!character_pack_resolve(&profile, &pack) && pack == builtin);
    assert(!strcmp(profile.pack_id, "missing") && !strcmp(profile.display_name, "Облако"));
    assert(profile.gender == GENDER_FEMALE);
    strcpy(profile.pack_id, "mascot");
    assert(character_pack_resolve(&profile, &pack) && pack == builtin);
    profile.schema++;
    assert(!character_pack_resolve(&profile, &pack) && pack == builtin);
    assert(!character_pack_resolve(&profile, NULL));
    assert(!character_pack_resolve(NULL, &pack) && pack == builtin);
}

static void character_inputs(void) {
    face_init(&f);
    f.mascot_skin = true;
    f.mode = MODE_SPEAKING;
    f.talk_open = .625f;
    f.listen_lvl = 1.2f;
    f.mascot_overlay = (mascot_overlay_t){.active=1, .action=ML_WINK, .emotion=EMO_JOY, .gaze=2, .phase=.75f};
    character_frame_t frame = character_frame(&f);
    assert(frame.external && frame.action == ML_WINK && frame.emotion == EMO_JOY);
    assert(frame.phase == .75f && frame.gaze == 2 && frame.speech == .625f && frame.microphone == 1);
    const character_pack_t limited = {.kind=PACK_FIGURE, .actions=0};
    f.pack = &limited;
    frame = character_frame(&f);
    assert(frame.action == ML_NONE && frame.emotion == EMO_JOY && frame.speech == .625f);
    f.mascot_overlay.action = -1;
    f.mascot_overlay.emotion = EMO_COUNT;
    frame = character_frame(&f);
    assert(frame.action == ML_NONE && frame.emotion == f.emotion);
    f.card_n = 1;
    assert(!character_frame(&f).external);
    f.speech_card = true;
    assert(character_frame(&f).external);
    f.rub_in.down = true;
    assert(!character_frame(&f).external);
    face_init(&f);
}

int main(void) {
    profile_selection();
    character_inputs();
    mascot_home();
    silent_scroll();
    speech_caption();
    agent_header();
    card_layouts();
    localized_prompts();
    language_switch();
    charging_reactions();
    life_actions();
    ui_set_language(UI_LANG_EN);
    puts("Mascot layout: 12 card layouts, pagination and EN/RU strings OK");
    return 0;
}
