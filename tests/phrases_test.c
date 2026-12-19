#include "phrases.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "font.h"

static void check_font(const char *text, int font) {
    const font_t *f = &g_fonts[font];
    assert(text && *text);
    while (*text) {
        uint32_t cp = font_utf8_next(&text);
        assert(f->g[font_glyph(f, cp)].cp == cp);
    }
}

static void check_catalogs(void) {
    assert(UI_LANG_EN == 0 && UI_LANG_RU == 1);
    assert(ui_language_parse("en") == UI_LANG_EN && ui_language_parse("ru") == UI_LANG_RU);
    assert(ui_language_parse(NULL) == UI_LANG_COUNT && ui_language_parse("zz") == UI_LANG_COUNT);
    for (unsigned lang = 0; lang < UI_LANG_COUNT; lang++) {
        ui_set_language(lang);
        assert(ui_language() == lang && ui_language_parse(ui_language_code(lang)) == lang);
        for (int id = 0; id < STR_COUNT; id++) {
            const char *line = str(id);
            check_font(line, FONT_STRONG);
            const char *format = strchr(line, '%');
            if (id == STR_RESET_COUNTDOWN) assert(format && !strcmp(format, "%d"));
            else assert(!format);
        }
        for (int slot = 0; slot < PH_COUNT; slot++) check_font(phrase_text(slot, lang), FONT_CARD);
    }
    ui_set_language(UI_LANG_COUNT);
    assert(ui_language() == UI_LANG_EN && !str(STR_COUNT)[0]);
    assert(!phrase_text(0, UI_LANG_COUNT));
}

int main(void) {
    check_catalogs();
    char names[PH_COUNT*2][13];
    for (unsigned i=0;i<PH_COUNT*2;i++) {
        unsigned slot=i%PH_COUNT;
        bool ru=i>=PH_COUNT;
        assert(phrase_name(slot,ru,names[i]));
        for (unsigned j=0;j<i;j++) assert(strcmp(names[i],names[j]));
        assert(strlen(phrase_text(slot,ru))<481);
        const char *e=phrase_entry(slot)->emotion;
        assert(!strcmp(e,"sad") || !strcmp(e,"happy") || !strcmp(e,"joy") ||
               !strcmp(e,"thinking") || !strcmp(e,"confused"));
        int event=slot/2;
        assert(phrase_choose(event,0,slot,0)==(int)(slot^1));
        assert(phrase_choose(event,1u<<slot,slot,1)==(int)slot);
        assert(phrase_choose(event,PH_ALL,slot,0)==(int)(slot^1));
        assert(phrase_choose(event,PH_ALL,-1,slot)==(int)slot);
    }
    assert(!strcmp(names[0],"WFLOSENA.KAC") && !strcmp(names[PH_COUNT],"WFLOSRUA.KAC"));
    assert(!phrase_name(0,UI_LANG_COUNT,names[0]));
    assert(!phrase_entry(PH_COUNT) && !phrase_text(PH_COUNT,true));
    assert(!phrase_name(PH_COUNT,false,names[0]) && phrase_choose(PH_EVENTS,0,-1,0)<0);
    puts("Phrases: 24 localized entries, unique FAT names and variant selection passed");
}
